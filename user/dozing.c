/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>
#include <signal.h>

#include <gio/gio.h>

#include "clocks.h"
#include "config.h"
#include "dozing.h"
#include "modem.h"
#ifdef MM_ENABLED
#include "modem_mm.h"
#endif
#include "network_manager.h"
#include "settings.h"
#include "../common/define.h"
#include "../common/services.h"
#include "../common/utils.h"

/*
Inactivity	Sleep	Maintenance
0 min    	2 min    	20 sec
15 min	    6.5 min     	23 sec
30 min	    11 min      	26 sec
45 min	    15.5 min	    30 sec
1 hour	    20 min      	33 sec
1.5 hours   	22.5 min	    40 sec
2 hours     	25 min      	46 sec
2.5 hours   	27.5 min	    53 sec
3 hours     	30 min      	60 sec
*/
#define DOZING_PRE_SLEEP               10
#define DOZING_MIN_SLEEP               120
#define DOZING_INITIAL_SLEEP           1200
#define DOZING_MAX_SLEEP               1800
#define DOZING_MIN_MAINTENANCE         20
#define DOZING_MAX_MAINTENANCE         60
#define DOZING_INITIAL_RAMPUP_TIME     3600   // 1 hour
#define DOZING_FINAL_RAMPUP_TIME       10800  // 3 hours

struct _DozingPrivate {
    GList *apps;
    Bus *bus;
    Clocks *clocks;
    Mpris *mpris;
    Modem  *modem;
    NetworkManager *network_manager;
    Services *services;

    DozingMode mode;

    GList *suspend_services;

    gint64 last_active;
    guint timeout_id;

    gboolean radio_power_saving;
    gboolean wifi_connected;
    gboolean modem_power_saved;
};

G_DEFINE_TYPE_WITH_CODE (
    Dozing,
    dozing,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (Dozing)
)

enum {
    PROP_0,
    PROP_BUS,
    N_PROPERTIES
};

static GParamSpec *properties[N_PROPERTIES];

static gboolean suspend_system (Dozing *self);
static gboolean freeze (Dozing *self);
static gboolean unfreeze (Dozing *self);
static void _dozing_start (Dozing  *self);
static void _dozing_stop (Dozing  *self);

static guint
get_inactivity_seconds (Dozing *self)
{
    gint64 now;
    gint64 elapsed;

    if (self->priv->last_active == 0)
        return 0;

    now = get_boottime ();
    elapsed = now - self->priv->last_active;

    if (elapsed <= 0)
        return 0;

    return (guint)(elapsed / G_TIME_SPAN_SECOND);
}

static guint
get_maintenance (Dozing *self)
{
    guint inactivity = get_inactivity_seconds (self);

    if (inactivity >= DOZING_FINAL_RAMPUP_TIME)
        return DOZING_MAX_MAINTENANCE;

    return DOZING_MIN_MAINTENANCE +
        (DOZING_MAX_MAINTENANCE - DOZING_MIN_MAINTENANCE) *
        inactivity / DOZING_FINAL_RAMPUP_TIME;
}

static guint
get_sleep (Dozing *self)
{
    guint inactivity = get_inactivity_seconds (self);

    if (inactivity <= DOZING_INITIAL_RAMPUP_TIME) {
        return DOZING_MIN_SLEEP +
            (DOZING_INITIAL_SLEEP - DOZING_MIN_SLEEP) *
            inactivity / DOZING_INITIAL_RAMPUP_TIME;
    }

    if (inactivity < DOZING_FINAL_RAMPUP_TIME) {
        return DOZING_INITIAL_SLEEP +
            (DOZING_MAX_SLEEP - DOZING_INITIAL_SLEEP) *
            (inactivity - DOZING_INITIAL_RAMPUP_TIME) /
            (DOZING_FINAL_RAMPUP_TIME - DOZING_INITIAL_RAMPUP_TIME);
    }

    return DOZING_MAX_SLEEP;
}

static void
modem_update_powersave (Dozing *self)
{
    ModemClass *klass;
    /* Only enable powersaving if idle or connected to wifi */
    gboolean enabled = self->priv->mode == DOZING_IDLE ||
                       self->priv->wifi_connected;

    if (!self->priv->radio_power_saving)
        return;

    if (self->priv->modem_power_saved == enabled)
        return;

    if (self->priv->mode == DOZING_DISALLOWED)
        return;

    if (self->priv->modem == NULL)
        return;

    klass = MODEM_GET_CLASS (self->priv->modem);

    self->priv->modem_power_saved = enabled;
    klass->set_powersave (self->priv->modem, enabled);
}

static void
queue_next_freeze (Dozing *self)
{
    g_autoptr(GDateTime) now_datetime = g_date_time_new_now_utc ();
    gint64 now_timestamp = g_date_time_to_unix (now_datetime);
    gint64 next_alarm = clocks_get_next_alarm (self->priv->clocks);
    gboolean has_alarm = next_alarm != 0 &&
            now_timestamp + DOZING_MAX_SLEEP >  next_alarm - 60;
    gboolean should_suspend = !network_manager_has_ap (
        self->priv->network_manager
    ) && mpris_can_freeze (self->priv->mpris, NULL)
      && !has_alarm
      && settings_should_suspend_system (settings_get_default ());
    guint mainteance_timeout = get_maintenance (self);

    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    g_message ("Next freeze in %d seconds", mainteance_timeout);

    if (should_suspend) {
        self->priv->mode = DOZING_SUSPEND;
        self->priv->timeout_id = g_timeout_add_seconds (
            mainteance_timeout,
            (GSourceFunc) suspend_system,
            self
        );
    } else {
        self->priv->mode = DOZING_IDLE;
        self->priv->timeout_id = g_timeout_add_seconds (
            mainteance_timeout,
            (GSourceFunc) freeze,
            self
        );
    }
    modem_update_powersave (self);
}

static void
freeze_services (Dozing *self)
{
    Bus *bus = self->priv->bus;

    g_message("Freezing services");

    bus_set_value (bus,
                   "dozing",
                   g_variant_new ("b", TRUE));

    services_freeze (self->priv->services, self->priv->suspend_services);
}

static gboolean
freeze_apps (Dozing *self)
{
    const char *app;
    gboolean apps_active = FALSE;

    if (self->priv->apps != NULL) {
        g_message("Freezing apps");
        GFOREACH (self->priv->apps, app) {
            if (!mpris_can_freeze (self->priv->mpris, app)) {
                apps_active = TRUE;
                continue;
            }
            if (settings_can_freeze_app (settings_get_default (), app))
                write_to_file (app, "1");
        }
    }
    return apps_active;
}

static void
unfreeze_apps (Dozing *self)
{
    const char *app;

    g_message("Unfreezing apps");
    GFOREACH (self->priv->apps, app)
        write_to_file (app, "0");
}

static void
unfreeze_services (Dozing *self)
{
    Bus *bus = self->priv->bus;

    g_message("Unfreezing services");

    bus_set_value (bus,
                   "dozing",
                   g_variant_new ("b", FALSE));

    services_unfreeze (self->priv->services, self->priv->suspend_services);
}

static gboolean
suspend_system (Dozing *self)
{
    guint sleep_timeout = get_sleep (self);

    self->priv->timeout_id = 0;

    g_message ("Sleeping for %d seconds", sleep_timeout);
    bus_suspend_system (self->priv->bus, sleep_timeout);

    return FALSE;
}

static gboolean
freeze (Dozing *self)
{
    gboolean apps_active;
    guint sleep_timeout = get_sleep (self);

    apps_active = freeze_apps (self);

    if (apps_active) {
        g_message ("Active apps: Keep little cluster active");
    } else {
        bus_powersave_system (
            self->priv->bus,
            POWERSAVE_ALL
        );
    }

    freeze_services (self);

    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    g_message ("Freezing for %d seconds", sleep_timeout);
    self->priv->timeout_id = g_timeout_add_seconds (
        sleep_timeout,
        (GSourceFunc) unfreeze,
        self
    );

    return FALSE;
}

static gboolean
unfreeze (Dozing *self)
{
    unfreeze_services (self);

    unfreeze_apps (self);

    queue_next_freeze (self);

    return FALSE;
}

static void
on_bus_prepare_for_sleep (Bus      *bus,
                          gint      mode,
                          gpointer  user_data)
{
    Dozing *self = DOZING (user_data);

    if (self->priv->mode != DOZING_SUSPEND)
        return;

    switch (mode) {
        case SYSTEM_SUSPEND_LEAVE:
            g_message("Resuming");
            queue_next_freeze (self);
            bus_powersave_system (
                self->priv->bus,
                POWERSAVE_ALL
            );
            bus_boost_system (
                self->priv->bus,
                FALSE
            );
            break;
        default:
            g_message("Suspending");
            bus_powersave_system (
                self->priv->bus,
                POWERSAVE_NONE
            );
            bus_boost_system (
                self->priv->bus,
                TRUE
            );
            break;
    }
}

static void
on_setting_changed (Settings   *settings,
                    const char *key,
                    GVariant   *value,
                    gpointer    user_data)
{
    Dozing *self = DOZING (user_data);

    if (g_strcmp0 (key, "radio-power-saving") == 0) {
        self->priv->radio_power_saving = g_variant_get_boolean (value);
        modem_update_powersave (self);
    }
}

static void
on_phone_call_added (Modem    *modem,
                     gpointer  user_data)
{
    Dozing *self = DOZING (user_data);

    g_message ("Phone call started");

    self->priv->mode = DOZING_DISALLOWED;
    _dozing_stop (self);
}

static void
on_phone_call_deleted (Modem    *modem,
                       gpointer  user_data)
{
    Dozing *self = DOZING (user_data);

    g_message ("Phone call finished");

    self->priv->mode = DOZING_NONE;
}

static void
on_connection_type_wifi (NetworkManager *network_manager,
                         gboolean        enabled,
                         gpointer        user_data)
{
    Dozing *self = DOZING (user_data);

    self->priv->wifi_connected = enabled;

    modem_update_powersave (self);
}

static void
_dozing_start (Dozing  *self)
{
    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    self->priv->last_active = get_boottime ();

    self->priv->apps = get_applications();

    self->priv->timeout_id = g_timeout_add_seconds (
        DOZING_PRE_SLEEP,
        (GSourceFunc) freeze,
        self
    );

    /* All but little cluster */
    bus_powersave_system (
        self->priv->bus,
        POWERSAVE_CPU_BIG | POWERSAVE_DEVICES | POWERSAVE_WIFI |
        POWERSAVE_KERNEL | POWERSAVE_UFS
    );

    modem_update_powersave (self);
}

static void
_dozing_stop (Dozing  *self)
{
    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    self->priv->last_active = 0;

    unfreeze_services (self);

    unfreeze_apps (self);

    bus_powersave_system (
        self->priv->bus,
        POWERSAVE_NONE
    );

    modem_update_powersave (self);

    g_list_free_full (self->priv->apps, g_free);
    self->priv->apps = NULL;
}

static void
dozing_set_property (GObject      *object,
                     guint         property_id,
                     const GValue *value,
                     GParamSpec   *pspec)
{
    Dozing *self = (Dozing *) object;

    switch (property_id) {
        case PROP_BUS:
            g_return_if_fail (self->priv->bus == NULL);
            g_set_object (&self->priv->bus, g_value_get_object (value));
            g_signal_connect (
                self->priv->bus,
                "prepare-for-sleep",
                G_CALLBACK (on_bus_prepare_for_sleep),
                self
            );
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
            break;
    }
}

static void
dozing_get_property (GObject    *object,
                     guint       property_id,
                     GValue     *value,
                     GParamSpec *pspec)
{
    Dozing *self = (Dozing *) object;

    switch (property_id) {
        case PROP_BUS:
            g_value_set_object (value, self->priv->bus);
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
            break;
    }
}

static void
dozing_dispose (GObject *dozing)
{
    Dozing *self = DOZING (dozing);

    g_clear_object (&self->priv->clocks);
    g_clear_object (&self->priv->network_manager);
    if (self->priv->modem != NULL)
        g_clear_object (&self->priv->modem);
    g_clear_object (&self->priv->mpris);
    g_clear_object (&self->priv->services);

    G_OBJECT_CLASS (dozing_parent_class)->dispose (dozing);
}

static void
dozing_finalize (GObject *dozing)
{
    Dozing *self = DOZING (dozing);

    g_list_free_full (self->priv->apps, g_free);
    g_list_free_full (self->priv->suspend_services, g_free);
    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    G_OBJECT_CLASS (dozing_parent_class)->finalize (dozing);
}

static void
dozing_class_init (DozingClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = dozing_dispose;
    object_class->finalize = dozing_finalize;
    object_class->set_property = dozing_set_property;
    object_class->get_property = dozing_get_property;

    properties[PROP_BUS] = g_param_spec_object (
        "bus",
        "Bus",
        "User bus object",
        TYPE_BUS,
        G_PARAM_READWRITE | G_PARAM_STATIC_STRINGS
    );

    g_object_class_install_properties (
        object_class,
        N_PROPERTIES,
        properties
    );
}

static void
dozing_init (Dozing *self)
{
    self->priv = dozing_get_instance_private (self);

    self->priv->last_active = get_boottime ();

    self->priv->clocks = CLOCKS (clocks_new ());
    self->priv->network_manager = NETWORK_MANAGER (network_manager_new ());
#ifdef MM_ENABLED
    self->priv->modem = MODEM (modem_mm_new ());
#else
    self->priv->modem = NULL;
#endif
    self->priv->mpris = MPRIS (mpris_new ());
    self->priv->services = SERVICES (services_new (G_BUS_TYPE_SESSION));
    self->priv->suspend_services = settings_get_suspend_services (settings_get_default ());

    self->priv->apps = NULL;
    self->priv->bus = NULL;

    self->priv->radio_power_saving = settings_get_radio_powersaving (
        settings_get_default()
    );
    self->priv->wifi_connected = FALSE;
    self->priv->modem_power_saved = FALSE;
    self->priv->mode = DOZING_NONE;

    self->priv->timeout_id = 0;

    g_signal_connect (
        settings_get_default (),
        "setting-changed",
        G_CALLBACK (on_setting_changed),
        self
    );

    g_signal_connect (
        self->priv->network_manager,
        "connection-type-wifi",
        G_CALLBACK (on_connection_type_wifi),
        self
    );

    if (self->priv->modem != NULL) {
        g_signal_connect (
            self->priv->modem,
            "phone-call-added",
            G_CALLBACK (on_phone_call_added),
            self
        );
        g_signal_connect (
            self->priv->modem,
            "phone-call-deleted",
            G_CALLBACK (on_phone_call_deleted),
            self
        );
    }

    network_manager_check_wifi (self->priv->network_manager);
}

/**
 * dozing_new:
 *
 * Creates a new #Dozing
 *
 * @param bus: User #Bus
 *
 * Returns: (transfer full): a new #Dozing
 *
 **/
GObject *
dozing_new (Bus *bus)
{
    GObject *dozing;

    dozing = g_object_new (TYPE_DOZING, "bus", bus, NULL);

    return dozing;
}

/**
 * dozing_start:
 *
 * Start dozing (freezing/unfreezing apps)
 *
 * @param #Dozing
 */
void
dozing_start (Dozing  *self)
{
    if (self->priv->mode == DOZING_DISALLOWED)
        return;

    self->priv->mode = DOZING_IDLE;
    _dozing_start (self);
}

/**
 * dozing_stop:
 *
 * Stop dozing
 *
 * @param #Dozing
 */
void
dozing_stop (Dozing  *self)
{
    if (self->priv->mode == DOZING_DISALLOWED)
        return;

    self->priv->mode = DOZING_NONE;
   _dozing_stop (self);
}

