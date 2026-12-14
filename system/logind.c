/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>

#include <gio/gio.h>

#include "bus.h"
#include "logind.h"
#include "rtc-alarm.h"
#include "../common/define.h"

#define LOGIND_DBUS_NAME               "org.freedesktop.login1"
#define LOGIND_DBUS_PATH               "/org/freedesktop/login1"
#define LOGIND_DBUS_SEAT_PATH          "/org/freedesktop/login1/seat/seat0"
#define LOGIND_DBUS_MANAGER_INTERFACE  "org.freedesktop.login1.Manager"
#define LOGIND_DBUS_SEAT_INTERFACE     "org.freedesktop.login1.Seat"
#define LOGIND_DBUS_SESSION_INTERFACE  "org.freedesktop.login1.Session"

/* signals */
enum
{
    SCREEN_STATE_CHANGED,
    LAST_SIGNAL
};

static guint signals[LAST_SIGNAL];

struct _LogindPrivate {
    GDBusProxy *manager_proxy;
    GDBusProxy *session_proxy;
    RtcAlarm *rtc_alarm;
    gboolean can_suspend;
    gboolean is_resuming;
};

G_DEFINE_TYPE_WITH_CODE (
    Logind,
    logind,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (Logind)
)

static void
on_logind_proxy_signal (GDBusProxy  *proxy,
                        const gchar *sender_name,
                        const gchar *signal_name,
                        GVariant    *parameters,
                        gpointer     user_data)
{
        gboolean is_about_to_suspend;

        if (g_strcmp0 (signal_name, "PrepareForSleep") != 0)
                return;

        g_variant_get (parameters, "(b)", &is_about_to_suspend);
        self->priv->is_resuming = !is_about_to_suspend;
        bus_system_about_to_suspend (bus_get_default (), is_about_to_suspend);
}

static void
on_bus_suspend_system (Bus      *bus,
                       gint      duration,
                       gpointer  user_data)
{
    Logind *self = LOGIND (user_data);

    g_dbus_proxy_call_sync(
        self->priv->manager_proxy,
        "Suspend",
        g_variant_new("(b)", FALSE),
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        NULL
    );

    rtc_alarm_add (self->priv->rtc_alarm, duration);
}

static void
on_session_proxy_properties (GDBusProxy  *proxy,
                             GVariant    *changed_properties,
                             char       **invalidated_properties,
                             gpointer     user_data)
{
    Logind *self = LOGIND (user_data);
    GVariant *value;
    char *property;
    GVariantIter i;

    g_variant_iter_init (&i, changed_properties);
    while (g_variant_iter_next (&i, "{&sv}", &property, &value)) {
        if (g_strcmp0 (property, "IdleHint") == 0) {
            gboolean idle_hint = g_variant_get_boolean (value);
            if (self->priv->is_resuming) {
                self->priv->is_resuming = FALSE;
            } else {
                g_signal_emit(
                    self,
                    signals[SCREEN_STATE_CHANGED],
                    0,
                    !idle_hint
                );
            }
        }

        g_variant_unref (value);
    }
}

static void
connect_logind (Logind *self)
{
    g_autoptr (GDBusProxy) properties = NULL;
    g_autoptr (GError) error = NULL;
    g_autoptr(GVariant) value = NULL;
    g_autoptr(GVariant) inner_value = NULL;
    const char *session_id;
    const char *session_path;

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
        g_error ("Can't contact Logind: %s", error->message);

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
        G_CALLBACK (on_session_proxy_properties),
        self
    );
}

static void
check_can_suspend (Logind *self)
{
    g_autoptr (GError) error = NULL;
    g_autoptr(GVariant) value = NULL;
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
logind_dispose (GObject *logind)
{
    Logind *self = LOGIND (logind);

    g_clear_object (&self->priv->session_proxy);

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
logind_init (Logind *self)
{
    self->priv = logind_get_instance_private (self);

    self->priv->rtc_alarm = RTC_ALARM (rtc_alarm_new ());
    self->priv->can_suspend = FALSE;
    self->priv->is_resuming = FALSE;

    connect_logind (self);
    check_can_suspend (self);

    g_signal_connect (
        bus_get_default (),
        "bus-suspend-system",
        G_CALLBACK (on_bus_suspend_system),
        self
    );
}

/**
 * logind_new:
 *
 * Creates a new #Logind
 *
 * Returns: (transfer full): a new #Logind
 *
 **/
GObject *
logind_new (void)
{
    GObject *logind;

    logind = g_object_new (TYPE_LOGIND, NULL);

    return logind;
}

static Logind *default_logind = NULL;
/**
 * logind_get_default:
 *
 * Gets the default #Logind.
 *
 * Return value: (transfer full): the default #Logind.
 */
Logind *
logind_get_default (void)
{
    if (default_logind == NULL) {
        default_logind = LOGIND (logind_new ());
    }
    return default_logind;
}

/**
 * logind_free_default:
 *
 * Free the default #Logind.
 *
 */
void
logind_free_default (void)
{
    if (default_logind != NULL) {
        g_clear_object (&default_logind);
        default_logind = NULL;
    }
}

