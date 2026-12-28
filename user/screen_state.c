/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>

#include <gio/gio.h>

#include "bus.h"
#include "screen_state.h"
#include "../common/define.h"

#define LOGIND_DBUS_NAME               "org.freedesktop.login1"
#define LOGIND_DBUS_SEAT_PATH          "/org/freedesktop/login1/seat/seat0"
#define LOGIND_DBUS_SEAT_INTERFACE     "org.freedesktop.login1.Seat"
#define LOGIND_DBUS_SESSION_INTERFACE  "org.freedesktop.login1.Session"

#define MUTTER_DBUS_NAME               "org.gnome.Mutter.DisplayConfig"
#define MUTTER_DBUS_PATH               "/org/gnome/Mutter/DisplayConfig"
#define MUTTER_DBUS_INTERFACE          "org.gnome.Mutter.DisplayConfig"

/* signals */
enum
{
    SCREEN_STATE_CHANGED,
    LAST_SIGNAL
};

static guint signals[LAST_SIGNAL];

struct _ScreenStatePrivate {
    GDBusProxy *session_proxy;
    GDBusProxy *mutter_proxy;
};

G_DEFINE_TYPE_WITH_CODE (
    ScreenState,
    screen_state,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (ScreenState)
)

static void
on_proxy_properties (GDBusProxy  *proxy,
                     GVariant    *changed_properties,
                     char       **invalidated_properties,
                     gpointer     user_data)
{
    ScreenState *self = SCREEN_STATE (user_data);
    GVariant *value;
    char *property;
    GVariantIter i;

    g_variant_iter_init (&i, changed_properties);
    while (g_variant_iter_next (&i, "{&sv}", &property, &value)) {
        if (g_strcmp0 (property, "IdleHint") == 0) {
            gboolean idle_hint = g_variant_get_boolean (value);
            g_signal_emit(
                self,
                signals[SCREEN_STATE_CHANGED],
                0,
                !idle_hint
            );
        } else if (g_strcmp0 (property, "PowerSaveMode") == 0) {
            gint powersave_mode = g_variant_get_int32 (value);
            g_signal_emit(
                self,
                signals[SCREEN_STATE_CHANGED],
                0,
                powersave_mode == 0
            );
        }
        g_variant_unref (value);
    }
}

static gboolean
connect_mutter (ScreenState *self)
{
    g_autoptr (GError) error = NULL;
    g_autofree char *owner = NULL;

    self->priv->mutter_proxy = g_dbus_proxy_new_for_bus_sync (
        G_BUS_TYPE_SESSION,
        0,
        NULL,
        MUTTER_DBUS_NAME,
        MUTTER_DBUS_PATH,
        MUTTER_DBUS_INTERFACE,
        NULL,
        &error
    );

    if (error != NULL)
        g_error ("D-Bus: %s", error->message);

    owner = g_dbus_proxy_get_name_owner(self->priv->mutter_proxy);
    if (owner == NULL)
        return FALSE;

    g_signal_connect (
        self->priv->mutter_proxy,
        "g-properties-changed",
        G_CALLBACK (on_proxy_properties),
        self
    );

    return TRUE;
}

static void
connect_logind (ScreenState *self)
{
    g_autoptr (GDBusProxy) properties = NULL;
    g_autoptr (GError) error = NULL;
    g_autoptr(GVariant) value = NULL;
    g_autoptr(GVariant) inner_value = NULL;
    const char *session_id;
    const char *session_path;

    properties = g_dbus_proxy_new_for_bus_sync (
        G_BUS_TYPE_SYSTEM,
        0,
        NULL,
        LOGIND_DBUS_NAME,
        LOGIND_DBUS_SEAT_PATH,
        DBUS_PROPERTIES_INTERFACE,
        NULL,
        &error
    );

    if (error != NULL)
        g_error ("D-Bus: %s", error->message);

    value = g_dbus_proxy_call_sync(
        properties,
        "Get",
        g_variant_new (
            "(ss)",
            LOGIND_DBUS_SEAT_INTERFACE,
            "ActiveSession"
        ),
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        &error
    );

    if (error != NULL)
        g_error ("Can't contact Logind: %s", error->message);

    g_variant_get (value, "(v)", &inner_value);
    g_variant_get(inner_value, "(&s&o)", &session_id, &session_path);

    g_message("Logind session path: %s", session_path);

    self->priv->session_proxy = g_dbus_proxy_new_for_bus_sync (
        G_BUS_TYPE_SYSTEM,
        0,
        NULL,
        LOGIND_DBUS_NAME,
        session_path,
        LOGIND_DBUS_SESSION_INTERFACE,
        NULL,
        &error
    );

    if (error != NULL)
        g_error ("Can't contact Logind: %s", error->message);

    g_signal_connect (
        self->priv->session_proxy,
        "g-properties-changed",
        G_CALLBACK (on_proxy_properties),
        self
    );
}

static void
screen_state_dispose (GObject *screen_state)
{
    ScreenState *self = SCREEN_STATE (screen_state);

    if (self->priv->mutter_proxy != NULL)
        g_clear_object (&self->priv->mutter_proxy);
    if (self->priv->session_proxy != NULL)
        g_clear_object (&self->priv->session_proxy);

    G_OBJECT_CLASS (screen_state_parent_class)->dispose (screen_state);
}

static void
screen_state_finalize (GObject *screen_state)
{
    G_OBJECT_CLASS (screen_state_parent_class)->finalize (screen_state);
}

static void
screen_state_class_init (ScreenStateClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = screen_state_dispose;
    object_class->finalize = screen_state_finalize;

    signals[SCREEN_STATE_CHANGED] = g_signal_new (
        "screen-state-changed",
        G_OBJECT_CLASS_TYPE (object_class),
        G_SIGNAL_RUN_LAST,
        0,
        NULL, NULL, NULL,
        G_TYPE_NONE,
        1,
        G_TYPE_BOOLEAN
    );
}

static void
screen_state_init (ScreenState *self)
{
    g_autoptr (GError) error = NULL;

    self->priv = screen_state_get_instance_private (self);

    self->priv->session_proxy = NULL;
    self->priv->mutter_proxy = NULL;

    if (!connect_mutter (self)) {
        connect_logind (self);
    }
}

/**
 * screen_state_new:
 *
 * Creates a new #ScreenState
 *
 * Returns: (transfer full): a new #ScreenState
 *
 **/
GObject *
screen_state_new (void)
{
    GObject *screen_state;

    screen_state = g_object_new (TYPE_SCREEN_STATE, NULL);

    return screen_state;
}
