/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>

#include <gio/gio.h>
#include <libmm-glib.h>

#include "network_manager.h"
#include "modem_mm.h"
#include "settings.h"
#include "../common/utils.h"

#define CONNECT_TIMEOUT 60 * 1000 * 1000

struct _ModemMMPrivate {
    GDBusConnection *connection;
    MMManager *manager;

    GList *modems;
    GList *voices;
    MMModemState state;

    gint64 connected_timestamp;
};

G_DEFINE_TYPE_WITH_CODE (
    ModemMM,
    modem_mm,
    TYPE_MODEM,
    G_ADD_PRIVATE (ModemMM)
)

static void
modem_mm_set_powersave (Modem    *self,
                        gboolean  powersave)
{
    ModemMM *this = MODEM_MM (self);
    MMModem *modem;

    GFOREACH (this->priv->modems, modem) {
        MMModemModeCombination *modes = NULL;
        guint n_modes;

        if (mm_modem_get_supported_modes (modem, &modes, &n_modes)) {
            guint allowed, preferred;
            g_autoptr (GError) error = NULL;
            gint i = n_modes - 1;

            allowed = modes[n_modes - 1].allowed;
            preferred = modes[n_modes - 1].preferred;

            /* On powersave, switch to first mode after 4G */
            if (powersave) {
                 while (i >= 0 &&
                        (allowed & MM_MODEM_MODE_4G) == MM_MODEM_MODE_4G) {
                    allowed = modes[i].allowed;
                    preferred = modes[i].preferred;
                    i -= 1;
                }
            } else {
                while (i >= 0) {
                    if (modes[i].preferred > preferred) {
                        allowed = modes[i].allowed;
                        preferred = modes[i].preferred;
                    }
                    i -= 1;
                }
            }

            g_message ("Modem mode: %u %u", allowed, preferred);

            mm_modem_set_current_modes_sync (
                modem, allowed, preferred, NULL, &error
            );
            if (error != NULL) {
                g_warning ("Can't set modem mode: %s", error->message);
            }

            g_free (modes);
        }
    }
}

static void
modem_mm_apply_powersave (Modem *self)
{
    ModemMM *this = MODEM_MM (self);

    gboolean powersave = (
        modem_get_powersave (MODEM (self)) & MODEM_POWERSAVE_ENABLED
    ) == MODEM_POWERSAVE_ENABLED;

    this->priv->connected_timestamp = g_get_real_time ();

    modem_mm_set_powersave (self, powersave);
}

static void
modem_mm_reset_powersave (Modem *self)
{
    modem_mm_set_powersave (self, FALSE);
}

static void
on_phone_call(MMModemVoice *voice,
              MMCall       *call,
              gpointer      user_data)
{
    Modem *self = MODEM(user_data);

    g_signal_emit_by_name(self, "phone-call");
}

static void
on_state_changed (MMModem *modem,
                  MMModemState old_state,
                  MMModemState new_state,
                  MMModemStateChangeReason reason,
                  gpointer user_data)
{
    ModemMM *self = MODEM_MM (user_data);
    gint64 timestamp = g_get_real_time ();

    if (new_state == MM_MODEM_STATE_SEARCHING) {
        if (timestamp - self->priv->connected_timestamp > CONNECT_TIMEOUT) {
            g_warning ("Modem connection broken, disabling powersaving");
            self->priv->connected_timestamp = timestamp;
            modem_mm_reset_powersave (MODEM (self));
        }
    } else {
        self->priv->connected_timestamp = timestamp;
    }
}

static void
on_modem_added (MMManager *modem_manager,
                MMObject  *modem_object,
                gpointer   user_data)
{
    ModemMM *self = MODEM_MM (user_data);
    MMModem *modem;
    MMModemVoice *voice;

    modem = mm_object_get_modem(modem_object);
    if (modem == NULL)
        return;

    self->priv->modems = g_list_append (self->priv->modems, modem);

    voice = mm_object_get_modem_voice(modem_object);
    if (voice != NULL) {
        self->priv->voices = g_list_append (self->priv->voices, voice);
        g_signal_connect(
            voice,
            "call-added",
            G_CALLBACK(on_phone_call),
            self
        );
    }

    g_signal_connect (
        modem,
        "state-changed",
        G_CALLBACK (on_state_changed),
        self
    );

    /* Resetting MM_MODEM_POWER_STATE_LOW does not work on PMOS 25.12 */
    if (settings_get_radio_powersaving (settings_get_default())) {
        if (mm_modem_set_power_state_sync (
                modem,
                MM_MODEM_POWER_STATE_LOW,
                NULL, NULL)) {
                g_message ("Modem in low power mode");
            }
    }
}

static void
on_modem_removed (MMManager *modem_manager,
                  MMObject  *modem_object,
                  gpointer   user_data)
{
    ModemMM *self = MODEM_MM (user_data);
    MMModem *modem;
    MMModemVoice *voice;
    const char *path;

    path = mm_object_get_path(modem_object);

    GFOREACH (self->priv->modems, modem) {
        if (g_strcmp0 (mm_modem_get_path (modem), path) == 0) {
            self->priv->modems = g_list_remove (self->priv->modems, modem);
            g_signal_handlers_disconnect_by_func (
                modem,
                G_CALLBACK (on_state_changed),
                self
            );
            g_clear_object (&modem);
            break;
        }
    }
    GFOREACH (self->priv->voices, voice) {
        if (g_strcmp0 (mm_call_get_path (MM_CALL (voice)), path) == 0) {
            self->priv->voices = g_list_remove (self->priv->voices, voice);
            g_signal_handlers_disconnect_by_func (
                voice,
                G_CALLBACK (on_phone_call),
                self
            );
            g_clear_object (&voice);
            break;
        }
    }
}

static void
modem_mm_dispose (GObject *modem_mm)
{
    ModemMM *self = MODEM_MM (modem_mm);

    g_clear_object (&self->priv->connection);
    g_clear_object (&self->priv->manager);

    G_OBJECT_CLASS (modem_mm_parent_class)->dispose (modem_mm);
}

static void
modem_mm_finalize (GObject *modem_mm)
{
    ModemMM *self = MODEM_MM (modem_mm);

    g_list_free_full (self->priv->modems, g_object_unref);
    g_list_free_full (self->priv->voices, g_object_unref);

    G_OBJECT_CLASS (modem_mm_parent_class)->finalize (modem_mm);
}

static void
modem_mm_class_init (ModemMMClass *klass)
{
    GObjectClass *object_class;
    ModemClass *modem_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = modem_mm_dispose;
    object_class->finalize = modem_mm_finalize;

    modem_class = MODEM_CLASS (klass);
    modem_class->apply_powersave = modem_mm_apply_powersave;
    modem_class->reset_powersave = modem_mm_reset_powersave;
}

static void
modem_mm_init (ModemMM *self)
{
    GList *modems, *l;
    g_autoptr (GError) error = NULL;

    self->priv = modem_mm_get_instance_private (self);
    self->priv->modems = NULL;
    self->priv->voices = NULL;
    self->priv->connected_timestamp = g_get_real_time ();

    self->priv->connection = g_bus_get_sync (
        G_BUS_TYPE_SYSTEM, NULL, &error
    );

    if (error != NULL) {
        g_warning ("Can't connect to DBus: %s", error->message);
        return;
    }

    self->priv->manager = mm_manager_new_sync (
        self->priv->connection,
        G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
        NULL,
        &error
    );

    if (error != NULL) {
        g_warning ("Can't connect to ModemManager: %s", error->message);
        return;
    }

    g_signal_connect(
        self->priv->manager,
        "object-added",
        G_CALLBACK(on_modem_added),
        self
    );
    g_signal_connect(
        self->priv->manager,
        "object-removed",
        G_CALLBACK(on_modem_removed),
        self
    );

    modems = g_dbus_object_manager_get_objects(
        G_DBUS_OBJECT_MANAGER(self->priv->manager)
    );

    for (l = modems; l; l = g_list_next(l))
        on_modem_added(self->priv->manager, MM_OBJECT(l->data), self);

    g_list_free_full(modems, (GDestroyNotify) g_object_unref);
}

/**
 * modem_mm_new:
 *
 * Creates a new #ModemMM
 *
 * Returns: (transfer full): a new #ModemMM
 *
 **/
GObject *
modem_mm_new (void)
{
    GObject *modem_mm;

    modem_mm = g_object_new (TYPE_MODEM_MM, NULL);

    return modem_mm;
}



