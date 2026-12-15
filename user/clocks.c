/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <gio/gio.h>

#include "clocks.h"
#include "../common/utils.h"

#define CLOCKS_ID "org.gnome.clocks"
#define CLOCKS_PATH "org/gnome/clocks"
#define CLOCKS_KEY "alarms"
#define KEY_FILE ".var/app/org.gnome.clocks/config/glib-2.0/settings/keyfile"

/* signals */
enum
{
    ALARMS_CHANGED,
    LAST_SIGNAL
};

static guint signals[LAST_SIGNAL];

struct _ClocksPrivate {
    GSettings *g_settings;
    GFile *k_settings;
    GFileMonitor *file_monitor;
    gint64 timestamp;
};

G_DEFINE_TYPE_WITH_CODE (
    Clocks,
    clocks,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (Clocks)
)

static gboolean
g_settings_schema_exist (const char * id)
{
    gboolean exist = FALSE;
    GSettingsSchema *res = g_settings_schema_source_lookup (
        g_settings_schema_source_get_default(), id, FALSE
    );

    if (res != NULL) {
        g_free (res);
        exist = TRUE;
    }

    return exist;
}

static void
add_alarm (Clocks   *self,
           GVariant *alarm)
{
    GVariantIter alarm_iter;
    gchar *alarm_key;
    GVariant *alarm_value;
    g_autofree gchar *ring_time = NULL;

    g_variant_iter_init (&alarm_iter, alarm);
    while (g_variant_iter_next (&alarm_iter, "{sv}", &alarm_key, &alarm_value)) {
        if (g_strcmp0 (alarm_key, "ring_time") == 0)
            g_variant_get (alarm_value, "s", &ring_time);
        g_variant_unref (alarm_value);
        g_free (alarm_key);
    }

    if (ring_time != NULL) {
        g_autoptr(GDateTime) datetime;
        gint64 timestamp;

        datetime = g_date_time_new_from_iso8601 (ring_time, NULL);
        timestamp = g_date_time_to_unix (datetime);
        if (self->priv->timestamp == 0 || timestamp < self->priv->timestamp)
            self->priv->timestamp = timestamp;
    }
}

static void
update_alarms (Clocks   *self,
               GVariant *alarms)
{
    GVariantIter alarms_iter;
    GVariant *alarm;

    if (alarms == NULL)
        return;

    g_variant_iter_init (&alarms_iter, alarms);
    while ((alarm = g_variant_iter_next_value (&alarms_iter))) {
        add_alarm (self, alarm);
        g_variant_unref (alarm);
    }
}

static void
update_gsettings_alarms (Clocks *self)
{
    GVariant *alarms = g_settings_get_value (
        self->priv->g_settings, CLOCKS_KEY
    );

    update_alarms (self, alarms);
    g_variant_unref (alarms);
}

static void update_keyfile_alarms (Clocks *self)
{
    GVariant *alarms;
    g_autoptr(GVariantType) type;
    g_autoptr(GKeyFile) key_file;
    g_autoptr(GError) error = NULL;
    g_autofree gchar *data;
    g_autofree gchar *filepath;

    key_file = g_key_file_new ();
    filepath = g_file_get_path (self->priv->k_settings);

    if (!g_key_file_load_from_file (key_file,
                                    filepath,
                                    G_KEY_FILE_NONE,
                                    &error)) {
        g_warning ("Error loading Clocks settings: %s", error->message);
        return;
    }

    data = g_key_file_get_value (
        key_file,
        CLOCKS_PATH,
        CLOCKS_KEY,
        &error
    );

    if (data == NULL) {
        g_warning ("Can't find group: %s", error->message);
        return;
    }

    type = g_variant_type_new ("aa{sv}");
    alarms = g_variant_parse (
        type,
        data,
        NULL,
        NULL,
        &error
    );

    self->priv->timestamp = 0;

    update_alarms (self, alarms);

    g_variant_unref (alarms);
}

static void
on_gsettings_changed (GSettings *g_settings,
                      gchar     *key,
                      gpointer   user_data)
{
    Clocks *self = CLOCKS (user_data);



    if (g_strcmp0 (key, "alarms") == 0) {
        self->priv->timestamp = 0;
        update_gsettings_alarms (self);
    }
}

static void
on_keyfile_changed (GFileMonitor      *file_monitor,
                    GFile             *file,
                    GFile             *other_file,
                    GFileMonitorEvent  event,
                    gpointer           user_data)
{
    Clocks *self = CLOCKS (user_data);

    if (event & G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT)
        update_keyfile_alarms (self);
}

static void
clocks_dispose (GObject *clocks)
{
    Clocks *self = CLOCKS (clocks);

    if (self->priv->g_settings != NULL)
        g_clear_object (&self->priv->g_settings);
    if (self->priv->k_settings != NULL)
        g_clear_object (&self->priv->k_settings);
    if (self->priv->file_monitor != NULL)
        g_clear_object (&self->priv->file_monitor);

    G_OBJECT_CLASS (clocks_parent_class)->dispose (clocks);
}

static void
clocks_finalize (GObject *clocks)
{
    G_OBJECT_CLASS (clocks_parent_class)->finalize (clocks);
}

static void
clocks_class_init (ClocksClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = clocks_dispose;
    object_class->finalize = clocks_finalize;

    signals[ALARMS_CHANGED] = g_signal_new (
        "alarms-changed",
        G_OBJECT_CLASS_TYPE (object_class),
        G_SIGNAL_RUN_LAST,
        0,
        NULL, NULL, NULL,
        G_TYPE_NONE,
        0
    );
}

static void
clocks_init (Clocks *self)
{
    self->priv = clocks_get_instance_private (self);
    self->priv->g_settings = NULL;
    self->priv->k_settings = NULL;
    self->priv->file_monitor = NULL;
    self->priv->timestamp = 0;

    if (g_settings_schema_exist (CLOCKS_ID)) {
        self->priv->g_settings = g_settings_new (CLOCKS_ID);
        g_signal_connect (
            self->priv->g_settings,
            "changed",
            G_CALLBACK (on_gsettings_changed),
            self
        );
    } else {
        g_autoptr(GStrvBuilder) builder = g_strv_builder_new ();
        g_autoptr(GError) error = NULL;
        g_autofree gchar *filepath;
        const g_autofree gchar *homedir;
        GStrv strv;

        homedir = g_get_home_dir ();
        g_strv_builder_add (builder, homedir);
        g_strv_builder_add (builder, KEY_FILE);
        strv = g_strv_builder_end (builder);
        filepath = g_strjoinv ("/", strv);
        g_strfreev (strv);

        if (g_file_test (filepath, G_FILE_TEST_EXISTS)) {
            self->priv->k_settings = g_file_new_for_path (filepath);
            self->priv->file_monitor = g_file_monitor_file (
                self->priv->k_settings,
                G_FILE_MONITOR_NONE,
                NULL,
                &error
            );
            if (self->priv->file_monitor != NULL) {
                g_signal_connect (
                    self->priv->file_monitor,
                    "changed",
                    G_CALLBACK (on_keyfile_changed),
                    self
                );
            } else {
                g_warning ("Can't monitor %s: %s", filepath, error->message);
            }
        }
    }
}

/**
 * clocks_new:
 *
 * Creates a new #Clocks
 *
 * Returns: (transfer full): a new #Clocks
 *
 **/
GObject *
clocks_new (void)
{
    GObject *clocks;

    clocks = g_object_new (TYPE_CLOCKS, NULL);

    return clocks;
}

/**
 * clocks_get_next_alarm:
 *
 * Get next alarm
 *
 * @self: #Clocks
 *
 * Returns: timestamp
 **/
gint64
clocks_get_next_alarm (Clocks *self)
{
    if (self->priv->g_settings != NULL) {
        update_gsettings_alarms (self);
    } else {
        update_keyfile_alarms (self);
    }
    return self->priv->timestamp;
}
