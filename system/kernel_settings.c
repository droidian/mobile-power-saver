/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>

#include <gio/gio.h>

#include "kernel_settings.h"
#include "../common/utils.h"

struct _KernelSettingsPrivate {
    GList *affinities;
    gchar *little_cpu_mask;
    gchar *all_cpu_mask;

    gboolean enabled;
};

G_DEFINE_TYPE_WITH_CODE (
    KernelSettings,
    kernel_settings,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (KernelSettings)
)

static void
kernel_settings_dispose (GObject *kernel_settings)
{
    KernelSettings *self = KERNEL_SETTINGS (kernel_settings);

    kernel_settings_set_powersave (self, FALSE);

    G_OBJECT_CLASS (kernel_settings_parent_class)->dispose (kernel_settings);
}

static void
kernel_settings_finalize (GObject *kernel_settings)
{
    KernelSettings *self = KERNEL_SETTINGS (kernel_settings);

    g_list_free_full (self->priv->affinities, g_free);
    g_free (self->priv->little_cpu_mask);
    g_free (self->priv->all_cpu_mask);

    G_OBJECT_CLASS (kernel_settings_parent_class)->finalize (kernel_settings);
}

static void
kernel_settings_class_init (KernelSettingsClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = kernel_settings_dispose;
    object_class->finalize = kernel_settings_finalize;
}

static void
kernel_settings_init (KernelSettings *self)
{
    self->priv = kernel_settings_get_instance_private (self);


    self->priv->affinities = get_affinities ();
    self->priv->little_cpu_mask = g_strdup_printf ("%x", get_little_cpu_mask ());
    self->priv->all_cpu_mask = g_strdup_printf ("%x", get_all_cpu_mask ());
    self->priv->enabled = FALSE;

    /* Waking up from suspend for incoming data from the modem
     * TODO: SDM845 only, how can I detect this?
     */
    write_to_file(
        "/sys/devices/platform/soc@0/4080000.remoteproc/remoteproc/remoteproc3/4080000.remoteproc:glink-edge/4080000.remoteproc:glink-edge.IPCRTR.-1.-1/power/wakeup",
        "enabled"
    );

    /* Update /proc/stat less often to reduce jitter */
    write_to_file (
        "/proc/sys/vm/stat_interval", "120"
    );

    /* Tweak SDM845 */
    write_to_file (
        "/sys/bus/platform/devices/88e2000.phy/power/control", "auto"
    );
    write_to_file (
        "/sys/bus/platform/devices/a600000.usb/power/control", "auto"
    );
    write_to_file (
        "/sys/bus/platform/devices/a6f8800.usb/power/control", "auto"
    );
}

/**
 * kernel_settings_new:
 *
 * Creates a new #KernelSettings
 *
 * Returns: (transfer full): a new #KernelSettings
 *
 **/
GObject *
kernel_settings_new (void)
{
    GObject *kernel_settings;

    kernel_settings = g_object_new (TYPE_KERNEL_SETTINGS, NULL);

    return kernel_settings;
}

/**
 * kernel_settings_set_powersave:
 *
 * Set kernel_settings devices to powersave
 *
 * @param #KernelSettings
 * @param enabled: True to enable powersave
 */
void
kernel_settings_set_powersave (KernelSettings *self,
                               gboolean        enabled)
{
    const char *affinity;
    const char *affinity_value = enabled ? self->priv->little_cpu_mask :
                                             self->priv->all_cpu_mask;

    if (enabled == self->priv->enabled)
        return;

    self->priv->enabled = enabled;
    g_message("Kernel powersaving: %d", enabled);

    if (affinity_value != NULL) {
        GFOREACH (self->priv->affinities, affinity) {
            write_to_file (affinity, affinity_value);
        }

        /* Force unbound workqueues on little cluster */
        if (self->priv->little_cpu_mask != NULL) {
            write_to_file (
                "/sys/devices/virtual/workqueue/cpumask",
                affinity_value
            );
            write_to_file (
                "/sys/devices/virtual/workqueue/writeback/cpumask",
                affinity_value
            );
            write_to_file (
                "/proc/irq/default_smp_affinity",
                affinity_value
            );
        }
    }

    if (enabled) {
        write_to_file (
            "/proc/sys/vm/compaction_proactiveness", "0"
        );
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/khugepaged/defrag", "0"
        );
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/enabled", "never"
        );
    } else {
        write_to_file (
            "/proc/sys/vm/compaction_proactiveness", "20"
        );
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/khugepaged/defrag", "1"
        );
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/enabled", "madvise"
        );
    }
}
