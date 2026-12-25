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
#else
#include "modem_ofono.h"
#endif
#include "network_manager.h"
#include "network_manager_modem.h"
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

#define MODEM_APPLY_DELAY 500
#define ALARM_DELAY 60

struct _DozingPrivate {
    GList *apps;
    Bus *bus;
    Clocks *clocks;
    Mpris *mpris;
    Modem  *modem;
    NetworkManager *network_manager;
    NetworkManagerModem *network_manager_modem;
    Services *services;

    DozingMode mode;

    GList *suspend_services;

    gint64 last_active;
    guint timeout_id;

    gboolean radio_power_saving;

    guint modem_timeout_id;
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

    now = g_get_monotonic_time ();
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
powersave_modem (Dozing   *self,
                 gboolean  enabled)
{
    ModemClass *klass;
    gboolean updated;

    if (!self->priv->radio_power_saving ||
            /* Here we assume AP set with screen on/dozing off */
            network_manager_has_ap (self->priv->network_manager))
        return;

    klass = MODEM_GET_CLASS (self->priv->modem);

    updated = modem_set_powersave (
        self->priv->modem, enabled, MODEM_POWERSAVE_DOZING
    );
    if (updated && self->priv->radio_power_saving)
        klass->apply_powersave (self->priv->modem);
}

static void
queue_next_freeze (Dozing *self)
{
    gboolean should_suspend = !network_manager_has_ap (
        self->priv->network_manager
    ) && settings_should_suspend_system (settings_get_default ());


    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    if (should_suspend) {
        /* We disable modem powersaving on suspend <-> resume transitions.
         * Otherwise, this will wakeup device if we move to powersave
         * just before suspending
         */
        if (self->priv->mode != DOZING_SUSPEND) {
            powersave_modem (self, FALSE);
        }
        self->priv->mode = DOZING_SUSPEND;

        self->priv->timeout_id = g_timeout_add_seconds (
            get_maintenance (self),
            (GSourceFunc) suspend_system,
            self
        );
    } else {
        self->priv->mode = DOZING_IDLE;
        self->priv->timeout_id = g_timeout_add_seconds (
            get_maintenance (self),
            (GSourceFunc) freeze,
            self
        );
    }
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

static void
freeze_apps (Dozing *self)
{
    const char *app;

    if (self->priv->apps != NULL) {
        g_message("Freezing apps");
        GFOREACH (self->priv->apps, app) {
            if (!mpris_can_freeze (self->priv->mpris, app)) {
                continue;
            }
            if (settings_can_freeze_app (settings_get_default (), app))
                write_to_file (app, "1");
        }
    }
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
    g_autoptr(GDateTime) now_datetime = g_date_time_new_now_utc ();
    gint64 now_timestamp = g_date_time_to_unix (now_datetime);
    gint64 next_alarm = clocks_get_next_alarm (self->priv->clocks);
    guint sleep_timeout = get_sleep (self);
    gboolean data_used;

    self->priv->timeout_id = 0;

    network_manager_modem_stop_monitoring (
        self->priv->network_manager_modem
    );
    data_used = network_manager_modem_data_used (
        self->priv->network_manager_modem
    );

    if (!mpris_can_freeze (self->priv->mpris, NULL)) {
        g_message ("Ignore suspend: active playback");
        self->priv->mode = DOZING_IDLE;
        freeze (self);
        return FALSE;
    }

    if (next_alarm != 0 &&
            now_timestamp + sleep_timeout >  next_alarm - ALARM_DELAY) {
        g_message ("Ignore suspend: alarm coming");
        self->priv->mode = DOZING_IDLE;
        freeze (self);
        return FALSE;
    }

    if (data_used) {
        g_message ("Active modem: do not suspend");
        self->priv->mode = DOZING_IDLE;
        freeze (self);
        return FALSE;
    }

    bus_suspend_system (self->priv->bus, sleep_timeout);

    return FALSE;
}

static gboolean
freeze (Dozing *self)
{
    gboolean data_used;
    gboolean apps_active = FALSE;

    network_manager_modem_stop_monitoring (
        self->priv->network_manager_modem
    );
    data_used = network_manager_modem_data_used (
        self->priv->network_manager_modem
    );

    freeze_apps (self);

    if (apps_active) {
        g_message ("Active apps: Keep little cluster active");
    } else {
        bus_powersave_system (
            self->priv->bus,
            POWERSAVE_ALL
        );
    }

    if (data_used) {
        g_message ("Active modem: keep data alive");
    } else {
        powersave_modem (self, TRUE);
    }

    freeze_services (self);

    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);
    self->priv->timeout_id = g_timeout_add_seconds (
        get_sleep (self),
        (GSourceFunc) unfreeze,
        self
    );

    return FALSE;
}

static gboolean
unfreeze (Dozing *self)
{
    powersave_modem (self, FALSE);

    unfreeze_services (self);

    network_manager_modem_start_monitoring (
        self->priv->network_manager_modem
    );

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

    if (self->priv->mode == DOZING_NONE)
        return;

    switch (mode) {
        case SYSTEM_SUSPEND_LEAVE:
            g_message("Suspend finish");
            bus_powersave_system (
                self->priv->bus,
                POWERSAVE_UFS | POWERSAVE_WIFI | POWERSAVE_KERNEL |
                POWERSAVE_CPU_BIG
            );
            queue_next_freeze (self);
            bus_boost_system (
                self->priv->bus,
                FALSE
            );
            break;
        default:
            g_message("Suspend start");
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

static gboolean
on_modem_timeout (gpointer user_data)
{
    Dozing *self = DOZING (user_data);
    ModemClass *klass;

    klass = MODEM_GET_CLASS (self->priv->modem);

    self->priv->modem_timeout_id = 0;

    if (self->priv->radio_power_saving)
        klass->apply_powersave (self->priv->modem);
    else
        klass->reset_powersave (self->priv->modem);

    return FALSE;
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
        g_clear_handle_id (&self->priv->modem_timeout_id, g_source_remove);
        self->priv->modem_timeout_id = g_timeout_add (
            MODEM_APPLY_DELAY, (GSourceFunc) on_modem_timeout, self
        );
    }
}

static void
on_phone_call (Modem    *modem,
               gpointer  user_data)
{
    Dozing *self = DOZING (user_data);

    g_message ("New phone call");

    if (self->priv->mode == DOZING_NONE)
        return;

    /* Above code is here only to cancel any suspend
     * GNOME Shell (when resuming from suspend for a call does not
     * turn screen on
     */
    _dozing_stop (self);
    _dozing_start (self);
}

static void
on_connection_type_wifi (NetworkManager *network_manager,
                         gboolean        enabled,
                         gpointer        user_data)
{
    Dozing *self = DOZING (user_data);
    ModemClass *klass;
    gboolean updated;

    if (self->priv->mode == DOZING_SUSPEND)
        return;

    klass = MODEM_GET_CLASS (self->priv->modem);

    updated = modem_set_powersave (
        self->priv->modem, enabled, MODEM_POWERSAVE_WIFI
    );

    if (updated && self->priv->radio_power_saving)
        klass->apply_powersave (self->priv->modem);
}

static void
_dozing_start (Dozing  *self)
{
    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    g_message ("Start dozing");

    self->priv->last_active = g_get_monotonic_time ();

    self->priv->apps = get_applications();

    self->priv->timeout_id = g_timeout_add_seconds (
        DOZING_PRE_SLEEP,
        (GSourceFunc) freeze,
        self
    );

    network_manager_modem_start_monitoring (self->priv->network_manager_modem);

    /* All but little cluster */
    bus_powersave_system (
        self->priv->bus,
        POWERSAVE_CPU_BIG | POWERSAVE_DEVICES | POWERSAVE_WIFI |
        POWERSAVE_KERNEL | POWERSAVE_UFS
    );
}

static void
_dozing_stop (Dozing  *self)
{
    g_clear_handle_id (&self->priv->timeout_id, g_source_remove);

    g_message ("Stop dozing");

    self->priv->last_active = 0;

    powersave_modem (self, FALSE);

    unfreeze_services (self);

    network_manager_modem_stop_monitoring (
        self->priv->network_manager_modem
    );

    unfreeze_apps (self);

    bus_powersave_system (
        self->priv->bus,
        POWERSAVE_NONE
    );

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
    g_clear_handle_id (&self->priv->modem_timeout_id, g_source_remove);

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

    self->priv->last_active = g_get_monotonic_time ();

    self->priv->clocks = CLOCKS (clocks_new ());
    self->priv->network_manager = NETWORK_MANAGER (network_manager_new ());
    self->priv->network_manager_modem = NETWORK_MANAGER_MODEM (
        network_manager_modem_new ()
    );
#ifdef MM_ENABLED
    self->priv->modem = MODEM (modem_mm_new ());
#else
    self->priv->modem = MODEM (modem_ofono_new ());
#endif
    self->priv->mpris = MPRIS (mpris_new ());
    self->priv->services = SERVICES (services_new (G_BUS_TYPE_SESSION));
    self->priv->suspend_services = settings_get_suspend_services (settings_get_default ());

    self->priv->apps = NULL;
    self->priv->bus = NULL;

    self->priv->radio_power_saving = settings_get_radio_powersaving (
        settings_get_default()
    );
    self->priv->mode = DOZING_NONE;

    self->priv->timeout_id = 0;
    self->priv->modem_timeout_id = 0;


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

    g_signal_connect (
        self->priv->modem,
        "phone-call",
        G_CALLBACK (on_phone_call),
        self
    );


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
    self->priv->mode = DOZING_NONE;
   _dozing_stop (self);
}
