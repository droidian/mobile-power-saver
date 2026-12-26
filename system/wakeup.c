/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <string.h>

#include <gio/gio.h>

#include "wakeup.h"
#include "../common/utils.h"

#define RPMSG_DEVICES "/sys/bus/rpmsg/devices"
#define IPA_DRIVER "/sys/bus/platform/drivers/ipa"

G_DEFINE_TYPE (
    Wakeup,
    wakeup,
    G_TYPE_OBJECT
)

static void
set_device_wakeup (const char *device,
                   gboolean    enabled)
{
    g_autofree char *path = g_build_filename (device, "power", "wakeup", NULL);

    /* Missing if the driver or kernel does not support wakeup */
    if (g_file_test (path, G_FILE_TEST_EXISTS))
        write_to_file (path, enabled ? "enabled" : "disabled");
}

/*
 * QRTR channels also exist for audio, compute and sensor DSPs. Exclude those
 * by their device tree label. Unknown or missing labels are treated as modem,
 * so that an unlisted device does not silently lose calls.
 * If someone has a better idea, you're welcome :)
 */
static gboolean
is_modem_channel (const char *device)
{
    static const char * const not_modem[] = {
        "lpass", "adsp", "cdsp", "turing", "slpi", "dsps", "wpss", "npu", NULL
    };
    g_autofree char *path = NULL;
    g_autofree char *label = NULL;

    path = g_build_filename (device, "..", "of_node", "label", NULL);
    if (!g_file_get_contents (path, &label, NULL, NULL))
        return TRUE;

    return !g_strv_contains (not_modem, label);
}

static void
set_modem_wakeup (void)
{
    g_autoptr (GDir) dir = g_dir_open (RPMSG_DEVICES, 0, NULL);
    const char *name;

    if (dir == NULL)
        return;

    while ((name = g_dir_read_name (dir)) != NULL) {
        g_autofree char *device = NULL;

        if (strstr (name, ".IPCRTR.") == NULL)
            continue;

        device = g_build_filename (RPMSG_DEVICES, name, NULL);
        if (is_modem_channel (device))
            set_device_wakeup (device, TRUE);
    }
}

static void
set_ipa_wakeup (gboolean enabled)
{
    g_autoptr (GDir) dir = g_dir_open (IPA_DRIVER, 0, NULL);
    const char *name;

    if (dir == NULL)
        return;

    while ((name = g_dir_read_name (dir)) != NULL) {
        g_autofree char *device = g_build_filename (IPA_DRIVER, name, NULL);

        set_device_wakeup (device, enabled);
    }
}

static void
wakeup_dispose (GObject *wakeup)
{
    G_OBJECT_CLASS (wakeup_parent_class)->dispose (wakeup);
}

static void
wakeup_finalize (GObject *wakeup)
{
    G_OBJECT_CLASS (wakeup_parent_class)->finalize (wakeup);
}

static void
wakeup_class_init (WakeupClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = wakeup_dispose;
    object_class->finalize = wakeup_finalize;
}

static void
wakeup_init (Wakeup *self)
{
}

/**
 * wakeup_new:
 *
 * Creates a new #Wakeup
 *
 * Returns: (transfer full): a new #Wakeup
 *
 **/
GObject *
wakeup_new (void)
{
    return g_object_new (TYPE_WAKEUP, NULL);
}

/**
 * wakeup_set_powersave:
 *
 * Keep modem wakeup enabled for calls and SMS. Disable mobile data (IPA)
 * wakeup when powersaving.
 *
 * @param #Wakeup
 * @param powersave: True if we want to powersave
 *
 */
void
wakeup_set_powersave (Wakeup   *self,
                      gboolean  powersave)
{
    g_return_if_fail (IS_WAKEUP (self));

    /* Looked up on every call: devices are recreated if the modem restarts */
    set_modem_wakeup ();
    set_ipa_wakeup (!powersave);
}
