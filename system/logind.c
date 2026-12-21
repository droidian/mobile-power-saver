/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>

#include <gio/gio.h>

#include "bus.h"
#include "logind.h"
#include "power_button.h"
#include "rtc_alarm.h"
#include "../common/define.h"

#define LOGIND_DBUS_NAME               "org.freedesktop.login1"
#define LOGIND_DBUS_PATH               "/org/freedesktop/login1"
#define LOGIND_DBUS_SEAT_PATH          "/org/freedesktop/login1/seat/seat0"
#define LOGIND_DBUS_MANAGER_INTERFACE  "org.freedesktop.login1.Manager"

struct _LogindPrivate {
    GDBusProxy *manager_proxy;
    Bus *bus;
    PowerButton *power_button;
    RtcAlarm *rtc_alarm;

    gboolean can_suspend;

    gint inhibit_fd;
};

G_DEFINE_TYPE_WITH_CODE (
    Logind,
    logind,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (Logind)
)

enum {
    PROP_0,
    PROP_BUS,
    N_PROPERTIES
};

static GParamSpec *properties[N_PROPERTIES];

static void
on_power_button_pressed (PowerButton *power_button,
                         gpointer     user_data)
{
    Logind *self = LOGIND (user_data);

    //bus_prepare_for_sleep (self->priv->bus, SYSTEM_SUSPEND_STOP);
}

static void
on_logind_proxy_signal (GDBusProxy  *proxy,
                        const gchar *sender_name,
                        const gchar *signal_name,
                        GVariant    *parameters,
                        gpointer     user_data)
{
    Logind *self = LOGIND (user_data);
    gboolean suspending;

    if (g_strcmp0 (signal_name, "PrepareForSleep") != 0)
            return;

    g_variant_get (parameters, "(b)", &suspending);

    bus_prepare_for_sleep (
        self->priv->bus,
        suspending ? SYSTEM_SUSPEND_ENTER : SYSTEM_SUSPEND_LEAVE
    );

    if (suspending)
        logind_sleep_uninhibit (self);
}

static void
on_bus_suspend_system (Bus      *bus,
                       gint      duration,
                       gpointer  user_data)
{
    Logind *self = LOGIND (user_data);
    g_autoptr (GVariant) value = NULL;

    logind_sleep_inhibit (self);

    rtc_alarm_add (self->priv->rtc_alarm, duration);

    value = g_dbus_proxy_call_sync(
        self->priv->manager_proxy,
        "Suspend",
        g_variant_new("(b)", FALSE),
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        NULL
    );
}

static void
check_can_suspend (Logind *self)
{
    g_autoptr (GError) error = NULL;
    g_autoptr (GVariant) value = NULL;
    g_autofree char *can_suspend = NULL;

    value = g_dbus_proxy_call_sync(
        self->priv->manager_proxy,
        "CanSuspend",
        NULL,
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        &error
    );

    if (error != NULL) {
        g_error ("Can't contact Logind: %s", error->message);
        return;
    }

    g_variant_get(value, "(s)", &can_suspend);
    self->priv->can_suspend = g_strcmp0 (can_suspend, "yes") == 0;
}


static void
logind_set_property (GObject      *object,
                     guint         property_id,
                     const GValue *value,
                     GParamSpec   *pspec)
{
    Logind *self = LOGIND (object);

    switch (property_id) {
        case PROP_BUS:
            g_return_if_fail (self->priv->bus == NULL);
            g_set_object (&self->priv->bus, g_value_get_object (value));
            g_signal_connect (
                self->priv->bus,
                "suspend-system",
                G_CALLBACK (on_bus_suspend_system),
                self
            );
            break;

        default:
            G_OBJECT_WARN_INVALID_PROPERTY_ID (object, property_id, pspec);
            break;
    }
}

static void
logind_get_property (GObject    *object,
                     guint       property_id,
                     GValue     *value,
                     GParamSpec *pspec)
{
    Logind *self = LOGIND (object);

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
logind_dispose (GObject *logind)
{
    Logind *self = LOGIND (logind);

    g_clear_object (&self->priv->manager_proxy);
    g_clear_object (&self->priv->power_button);
    g_clear_object (&self->priv->rtc_alarm);

    G_OBJECT_CLASS (logind_parent_class)->dispose (logind);
}

static void
logind_finalize (GObject *logind)
{
    G_OBJECT_CLASS (logind_parent_class)->finalize (logind);
}

static void
logind_class_init (LogindClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = logind_dispose;
    object_class->finalize = logind_finalize;
    object_class->set_property = logind_set_property;
    object_class->get_property = logind_get_property;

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
logind_init (Logind *self)
{
    g_autoptr (GError) error = NULL;

    self->priv = logind_get_instance_private (self);

    self->priv->rtc_alarm = RTC_ALARM (rtc_alarm_new ());
    self->priv->power_button = POWER_BUTTON (power_button_new ());

    self->priv->bus = NULL;
    self->priv->can_suspend = FALSE;
    self->priv->inhibit_fd = -1;

    self->priv->manager_proxy = g_dbus_proxy_new_for_bus_sync (
        G_BUS_TYPE_SYSTEM,
        0,
        NULL,
        LOGIND_DBUS_NAME,
        LOGIND_DBUS_PATH,
        LOGIND_DBUS_MANAGER_INTERFACE,
        NULL,
        &error
    );

    if (error != NULL)
        g_error ("Can't contact Logind: %s", error->message);

    g_signal_connect (
        self->priv->manager_proxy, "g-signal",
        G_CALLBACK (on_logind_proxy_signal),
        self
    );

    check_can_suspend (self);

    g_signal_connect (
        self->priv->power_button,
        "power-button-pressed",
        G_CALLBACK (on_power_button_pressed),
        self
    );
}

/**
 * logind_new:
 *
 * Creates a new #Logind
 *
 * @param: System #Bus
 *
 * Returns: (transfer full): a new #Logind
 *
 **/
GObject *
logind_new (Bus *bus)
{
    GObject *logind;

    logind = g_object_new (TYPE_LOGIND, "bus", bus, NULL);

    return logind;
}

/**
 * logind_sleep_inhibit:
 *
 * Lock system suspend
 *
 * @self: a #Logind
 */
void
logind_sleep_inhibit (Logind *self)
{
    g_autoptr (GError) error = NULL;
    g_autoptr (GVariant) result = NULL;
    g_autoptr (GUnixFDList) out_fds = NULL;
    gint32 idx;

    result = g_dbus_proxy_call_with_unix_fd_list_sync (
        self->priv->manager_proxy,
        "Inhibit",
        g_variant_new ("(ssss)",
                       "sleep",
                       "org.adishatz.Mps",
                       "Prepare suspend",
                       "delay"),
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        &out_fds,
        NULL,
        &error
    );

    if (result == NULL) {
        g_warning ("Inhibit failed: %s", error->message);
        return;
    }

    g_variant_get (result, "(h)", &idx);
    self->priv->inhibit_fd = g_unix_fd_list_get (out_fds, idx, &error);
    if (self->priv->inhibit_fd < 0) {
        g_warning ("Could not get fd: %s", error->message);
        return;
    }
}

/**
 * logind_sleep_inhibit:
 *
 * Unlock system suspend
 *
 * @self: a #Logind
 */
void
logind_sleep_uninhibit (Logind *self)
{
    if (self->priv->inhibit_fd >= 0) {
        close(self->priv->inhibit_fd);
        self->priv->inhibit_fd = -1;
    }
}


