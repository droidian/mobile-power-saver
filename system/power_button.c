/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 * Based on https://gitlab.freedesktop.org/libevdev/evtest
 * Copyright (c) 1999-2000 Vojtech Pavlik
 * Copyright (c) 2009-2011 Red Hat, Inc
 */

#include <stdio.h>
#include <stdarg.h>
#include <linux/input.h>
#include <sys/types.h>
#include <sys/eventfd.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>

#include <gio/gio.h>

#include "power_button.h"
#include "../common/utils.h"

#define DEV_INPUT_EVENT "/dev/input"
#define EVENT_DEV_NAME "event"

#define POLL_MAX 10

#define BITS_PER_LONG (sizeof(long) * 8)
#define NBITS(x) ((((x) - 1) / BITS_PER_LONG) + 1)
#define OFF(x)  ((x) % BITS_PER_LONG)
#define LONG(x) ((x) / BITS_PER_LONG)
#define test_bit(bit, array)	((array[LONG(bit)] >> OFF(bit)) & 1)

/* signals */
enum
{
    POWER_BUTTON_PRESSED,
    LAST_SIGNAL
};

static guint signals[LAST_SIGNAL];

struct poll_data {
    struct pollfd fds[POLL_MAX+1];
    char *device[POLL_MAX+1];
};

struct _PowerButtonPrivate {
    struct poll_data *pd;
    guint watched_fds;
    GThread *thread;
    GMutex mutex;
    gboolean closing;
};

G_DEFINE_TYPE_WITH_CODE (
    PowerButton,
    power_button,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (PowerButton)
)

static gboolean
on_key_pressed (gpointer user_data)
{
    PowerButton *self = POWER_BUTTON (user_data);

    g_signal_emit(
        self,
        signals[POWER_BUTTON_PRESSED],
        0
    );

    return FALSE;
}

static gboolean
is_event_device (const struct dirent *dir) {
    return strncmp(EVENT_DEV_NAME, dir->d_name, 5) == 0;
}

static void
events_remove_device_by_id (PowerButton *self,
                            guint        id,
                            gboolean     update)
{
    struct poll_data *new_pd;
    int old_counter;

    g_debug ("Removing fd for device %d", id);
    close (self->priv->pd->fds[id].fd);
    g_free (self->priv->pd->device[id]);

    if (update) {
        /* Refresh the poll_data without the device we removed */
        new_pd = g_new0 (struct poll_data, 1);
        old_counter = 0;
        for (int i=0; i < self->priv->watched_fds; i++) {
            if (i == id) {
                old_counter++;
                continue;
            }

            new_pd->fds[i] = self->priv->pd->fds[old_counter];
            new_pd->device[i] = self->priv->pd->device[old_counter];
            old_counter++;
        }
        g_free (self->priv->pd);
        self->priv->pd = new_pd;
    }
    self->priv->watched_fds--;
}

static void
events_cleanup (PowerButton *self)
{
    guint64 refresh = 1;

    g_mutex_lock (&self->priv->mutex);
    for (int i=1; i < self->priv->watched_fds; i++) {
        events_remove_device_by_id (self, i, FALSE);
    }
    self->priv->closing = TRUE;
    g_mutex_unlock (&self->priv->mutex);

    write(self->priv->pd->fds[0].fd, &refresh, sizeof(refresh));
}

static void
add_device (PowerButton *self,
            const char *device)
{
    guint64 refresh = 1;
    guint next_device;

    g_mutex_lock (&self->priv->mutex);
    next_device = self->priv->watched_fds;

    if (next_device <= POLL_MAX) {
        g_debug ("Adding %s as device %d", device, next_device);
        self->priv->pd->fds[next_device].fd = open (device, O_RDONLY | O_NONBLOCK);

        if (self->priv->pd->fds[next_device].fd < 0) {
            g_warning ("Unable to open %s. Device will not be watched.", device);
        } else {
            self->priv->pd->fds[next_device].events = POLLIN;
            self->priv->pd->device[next_device] = g_strdup (device);
            self->priv->watched_fds++;
        }
    } else {
        g_warning ("Reached maximum polled device number: %d", POLL_MAX);
    }

    g_mutex_unlock (&self->priv->mutex);

    /* Signal a change to the thread */
    write(self->priv->pd->fds[0].fd, &refresh, sizeof(refresh));
}

static GList*
scan_devices(PowerButton *self)
{
    struct dirent **namelist;
    int i, ndev;
    GList *devices = NULL;

    ndev = scandir (DEV_INPUT_EVENT, &namelist, is_event_device, alphasort);
    if (ndev <= 0)
        return NULL;

    for (i = 0; i < ndev; i++) {
        char fname[4096];
        int fd = -1;
        unsigned long bit[EV_MAX][NBITS(KEY_MAX)];

        snprintf (fname, sizeof(fname),
             "%s/%s", DEV_INPUT_EVENT, namelist[i]->d_name);

        fd = open (fname, O_RDONLY);
        if (fd < 0) {
            g_warning ("Can't open %s", fname);
            continue;
        }

        memset (bit, 0, sizeof(bit));
        ioctl (fd, EVIOCGBIT(0, EV_MAX), bit[0]);

        if (test_bit (EV_KEY, bit[0])) {
            ioctl(fd, EVIOCGBIT(EV_KEY, KEY_MAX), bit[EV_KEY]);
            if (test_bit (KEY_POWER, bit[EV_KEY]) || test_bit (KEY_PLAYPAUSE, bit[EV_KEY])) {
                devices = g_list_append (
                    devices, g_strdup (fname)
                );
            }
        }

        free(namelist[i]);
        close(fd);
    }
    return devices;
}

static gpointer
handle_events (gpointer user_data)
{
    PowerButton *self = POWER_BUTTON (user_data);
    const int input_size = sizeof(struct input_event);
    struct input_event input_data;

    while (poll(self->priv->pd->fds, self->priv->watched_fds, -1) > 0) {
        if (self->priv->pd->fds[0].revents & POLLIN) {
            /* Signal eventfd */
            guint64 refresh;
            eventfd_read (self->priv->pd->fds[0].fd, &refresh);

            if (self->priv->closing) {
                close (self->priv->pd->fds[0].fd);
                return NULL;
            } else {
                continue;
            }
        }

        for (int i=1; i < self->priv->watched_fds; i++) {
            if (self->priv->pd->fds[i].revents & POLLIN) {
                if (read (self->priv->pd->fds[i].fd, &input_data, input_size) < 0) {
                    continue;
                }

                if (input_data.code == KEY_POWER) {
                    if (input_data.value == 0) { // Release
                        g_debug ("Power button pressed");
                        g_idle_add ((GSourceFunc) on_key_pressed, self);
                    }
                }
            }
        }
    }
    return NULL;
}


static void
power_button_dispose (GObject *power_button)
{
    G_OBJECT_CLASS (power_button_parent_class)->dispose (power_button);
}

static void
power_button_finalize (GObject *power_button)
{
    PowerButton *self = POWER_BUTTON (power_button);

    events_cleanup (self);

    g_thread_join (self->priv->thread);
    g_thread_unref (self->priv->thread);

    g_mutex_clear (&self->priv->mutex);

    for (guint i = 0; i < self->priv->watched_fds; i++) {
        g_free(self->priv->pd->device[i]);
    }

    g_free (self->priv->pd);
    g_free (self->priv->thread);

    G_OBJECT_CLASS (power_button_parent_class)->finalize (power_button);
}

static void
power_button_class_init (PowerButtonClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = power_button_dispose;
    object_class->finalize = power_button_finalize;

    signals[POWER_BUTTON_PRESSED] = g_signal_new (
        "power-button-pressed",
        G_OBJECT_CLASS_TYPE (object_class),
        G_SIGNAL_RUN_LAST,
        0,
        NULL, NULL, NULL,
        G_TYPE_NONE,
        0
    );
}

static void
power_button_init (PowerButton *self)
{
    GList *devices = scan_devices (self);
    const char *device;

    self->priv = power_button_get_instance_private (self);
    g_mutex_init (&self->priv->mutex);
    self->priv->pd = g_new0 (struct poll_data, 1);
    self->priv->pd->fds[0].fd = eventfd (0, EFD_NONBLOCK);
    self->priv->pd->fds[0].events = POLLIN;
    self->priv->watched_fds = 1;
    self->priv->closing = FALSE;
    self->priv->thread = g_thread_new (NULL, (GThreadFunc) handle_events, self);

    GFOREACH (devices, device) {
        add_device (self, device);
    }

    g_list_free_full (devices, g_free);
}

/**
 * power_button_new:
 *
 * Creates a new #PowerButton
 *
 * Returns: (transfer full): a new #PowerButton
 *
 **/
GObject *
power_button_new (void)
{
    GObject *power_button;

    power_button = g_object_new (TYPE_POWER_BUTTON, NULL);

    return power_button;
}
