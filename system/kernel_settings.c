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

    /* Waking up from suspend for incoming data from the modem
     * TODO: SDM845 only, how can I detect this?
     */
    write_to_file(
        "/sys/devices/platform/soc@0/4080000.remoteproc/remoteproc/remoteproc3/4080000.remoteproc:glink-edge/4080000.remoteproc:glink-edge.IPCRTR.-1.-1/power/wakeup",
        "enabled"
    );

    /* Splits the memory bus usage between different components to optimize power consumption */
    write_to_file (
        "/sys/class/kgsl/kgsl-3d0/bus_split", "1"
    );

    /* Do not isable Adreno NAP */
    write_to_file (
        "/sys/class/kgsl/kgsl-3d0/force_no_nap", "0"
    );

    /* Do not keep bus on when screen is off */
    write_to_file (
        "/sys/class/kgsl/kgsl-3d0/force_bus_on", "0"
    );

    /* Do not keep clock on when screen is off */
    write_to_file (
        "/sys/class/kgsl/kgsl-3d0/force_clk_on", "0"
    );

    /* Do not keep regulators on when screen is on */
    write_to_file (
        "/sys/class/kgsl/kgsl-3d0/force_rail_on", "0"
    );

    /* On fork, do not give more priority to child than parent */
    write_to_file (
        "/proc/sys/kernel/sched_child_runs_first", "0"
    );

    /* Disable IRQ debugging */
    write_to_file (
        "/sys/module/spurious/parameters/noirqdebug", "Y"
    );

    /* Hints to the kernel how much CPU time it should be allowed
     * to use to handle perf sampling events
     */
    write_to_file (
        "/proc/sys/kernel/perf_cpu_time_max_percent", "20"
    );

    /* For non conservative boost: default kernel value */
    write_to_file (
        "/proc/sys/kernel/sched_min_task_util_for_colocation", "35"
    );
    /* For conservative boost: default kernel value */
    write_to_file (
        "/proc/sys/kernel/sched_min_task_util_for_boost", "51"
    );

    /* CAF's hispeed boost and predicted load features aren't any good. */
    write_to_file (
        "/proc/sys/kernel/sched_conservative_pl", "0"
    );

    /* Disable kernel debug */
    write_to_file (
        "/sys/kernel/debug/debug_enabled", "N"
    );

    /* Disable vidc fw debug */
    write_to_file (
        "/sys/kernel/debug/msm_vidc/fw_debug_mode", "0"
    );

    /* self-tests disabled */
    write_to_file (
        "/sys/module/cryptomgr/parameters/notests", "Y"
    );

    /* Do not automatically load TTY Line Disciplines */
    write_to_file (
        "/proc/sys/dev/tty/ldisc_autoload", "0"
    );

    /* Disable expedited RCU */
    write_to_file (
        "/sys/kernel/rcu_normal", "1"
    );
    write_to_file (
        "/sys/kernel/rcu_expedited", "0"
    );

    /* Disable unnecessary printk logging */
    write_to_file (
        "/proc/sys/kernel/printk_devkmsg", "off"
    );

    /* Update /proc/stat less often to reduce jitter */
    write_to_file (
        "/proc/sys/vm/stat_interval", "120"
    );

    /* Enable LPM predictions */
    write_to_file (
        "/sys/module/lpm_levels/parameters/lpm_prediction", "Y"
    );

    /* Enable LPM IPI predictions */
    write_to_file (
        "/sys/module/lpm_levels/parameters/lpm_ipi_prediction", "Y"
    );

    /* Disable IPv6 Router Advertisements */
    write_to_file (
        "/proc/sys/net/ipv6/conf/all/accept_ra", "0"
    );

    /* Disable IPv6 Duplicate Address Detection */
    write_to_file (
        "/proc/sys/net/ipv6/conf/all/accept_dad", "0"
    );

    /* Reduce IPv6 Neighbor Discovery Frequency */
    write_to_file (
        "/proc/sys/net/ipv6/neigh/default/gc_stale_time", "120"
    );

    /* Disable IPv4 Source Address Selection */
    write_to_file (
        "/proc/sys/net/ipv4/ip_nonlocal_bind", "0"
    );

    /* Tweak Netfilter */
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_tcp_timeout_established", "600"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_tcp_timeout_time_wait", "30"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_tcp_timeout_close_wait", "30"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_tcp_timeout_fin_wait", "30"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_tcp_timeout_last_ack", "15"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_udp_timeout", "30"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_udp_timeout_stream", "60"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_icmp_timeout", "10"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_icmpv6_timeout", "10"
    );
    write_to_file (
        "/proc/sys/net/netfilter/nf_conntrack_generic_timeout", "120"
    );
    write_to_file (
        "/sys/class/net/wlan0/device/power/wakeup", "disabled"
    );
    write_to_file (
        "/sys/class/net/rmnet_ipa0/device/power/wakeup", "disabled"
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
 * @param powersave: True to enable powersave
 */
void
kernel_settings_set_powersave (KernelSettings *self,
                               gboolean        powersave)
{
    const char *affinity;
    const char *affinity_value = powersave ? self->priv->little_cpu_mask :
                                             self->priv->all_cpu_mask;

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

    if (powersave) {
        /* Throttle RT threads */
        write_to_file (
            "/proc/sys/kernel/sched_rt_runtime_us", "50000"
        );
        /* Limits packets processed per NAPI poll cycle.
         * Yields CPU sooner, allows deeper idle between bursts.
         * /proc/net/softnet_stat third columns should be zero
         * while dozing
         */
        write_to_file (
            "/proc/sys/net/core/netdev_budget", "100"
        );
        /*
         * These control how long NAPI defers processing before waking the CPU.
         * By default both are 0, meaning every incoming packet immediately
         * triggers a CPU wakeup.
         */
        write_to_file (
            "/sys/class/net/rmnet_ipa0/napi_defer_hard_irqs", "100"
        );
        write_to_file (
            "/sys/class/net/qmapmux0.0/napi_defer_hard_irqs", "100"
        );
        write_to_file (
            "/sys/class/net/wlan0/napi_defer_hard_irqs", "100"
        );
        write_to_file (
            "/sys/class/net/rmnet_ipa0/gro_flush_timeout", "50000000"
        );
        write_to_file (
            "/sys/class/net/qmapmux0.0/gro_flush_timeout", "50000000"
        );
        write_to_file (
            "/sys/class/net/wlan0/gro_flush_timeout", "50000000"
        );
        write_to_file (
            "/sys/kernel/mm/lru_gen/min_ttl_ms", "500"
        );
        /* https://www.fatalerrors.org/a/schedtune-learning-notes.html */
        write_to_file (
            "/sys/fs/cgroup/schedtune/schedtune.boost", "0"
        );
        write_to_file (
            "/sys/fs/cgroup/schedtune/schedtune.prefer_idle", "0"
        );
        write_to_file (
            "/proc/sys/kernel/sched_boost", "0"
        );

        /* Do not move big tasks from little cluster to big cluster */
        write_to_file (
            "/proc/sys/kernel/sched_walt_rotate_big_tasks", "0"
        );

        /* Reduce memory management power usage */
        write_to_file (
            "/proc/sys/vm/swappiness", "5"
        );
        write_to_file (
            "/proc/sys/vm/dirty_background_ratio", "50"
        );
        write_to_file (
            "/proc/sys/vm/dirty_ratio", "90"
        );
        write_to_file (
            "/proc/sys/vm/dirty_writeback_centisecs", "60000"
        );
        write_to_file (
            "/proc/sys/vm/dirty_expire_centisecs", "60000"
        );
        /* Avoids re-reading from UFS (less I/O wakeup) */
        write_to_file (
            "/proc/sys/vm/vfs_cache_pressure", "50"
        );
        write_to_file (
            "/proc/sys/vm/compaction_proactiveness", "0"
        );

        /* Hysteresis for Low Power Mode */
        write_to_file (
            "/sys/module/lpm_levels/parameters/bias_hyst", "15"
        );

        /* qcom service locator */
        write_to_file (
            "/sys/module/service_locator/parameters/enable", "0"
        );

        /* Jiffies Until First Frequency Quanta Sampling */
        write_to_file (
            "/sys/module/rcutree/parameters/jiffies_till_first_fqs", "1000"
        );

        /* Jiffies Till Next Frequency Quanta Sampling */
        write_to_file (
            "/sys/module/rcutree/parameters/jiffies_till_next_fqs", "1000"
        );

        /* Priority of RCPU Kernel Threads */
        write_to_file (
            "/sys/module/rcutree/parameters/kthread_prio", "1000"
        );

        /* Whether RCPU stall detection is suppressed for CPUs */
        write_to_file (
            "/sys/module/rcupdate/parameters/rcu_cpu_stall_suppress", "1"
        );

        /* Determines how frequently the kernel polls block devices  */
        write_to_file (
            "/sys/module/block/parameters/events_dfl_poll_msecs", "60000"
        );

        /* Prevents frequent kernel network wakeups */
        write_to_file (
            "/proc/sys/net/ipv4/tcp_fastopen", "0"
        );

        /* Reduce TCP Retransmission Timeouts */
        write_to_file (
            "/proc/sys/net/ipv4/tcp_retries2", "60"
        );

        /* Reduce TCP Time-Wait */
        write_to_file (
            "/proc/sys/net/ipv4/tcp_fin_timeout", "5"
        );

        /* Kernel memory compaction threads */
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/khugepaged/defrag", "0"
        );
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/enabled", "never"
        );
    } else {
        write_to_file (
            "/proc/sys/kernel/sched_rt_runtime_us", "950000"
        );
        write_to_file (
            "/proc/sys/net/core/netdev_budget", "300"
        );
        write_to_file (
            "/sys/class/net/rmnet_ipa0/napi_defer_hard_irqs", "0"
        );
        write_to_file (
            "/sys/class/net/qmapmux0.0/napi_defer_hard_irqs", "0"
        );
        write_to_file (
            "/sys/class/net/wlan0/napi_defer_hard_irqs", "0"
        );
        write_to_file (
            "/sys/class/net/rmnet_ipa0/gro_flush_timeout", "0"
        );
        write_to_file (
            "/sys/class/net/qmapmux0.0/gro_flush_timeout", "0"
        );
        write_to_file (
            "/sys/class/net/wlan0/gro_flush_timeout", "0"
        );
        write_to_file (
            "/sys/kernel/mm/lru_gen/min_ttl_ms", "0"
        );
        /* https://lwn.net/Articles/706374/ */
        write_to_file (
            "/sys/fs/cgroup/schedtune/schedtune.boost", "10"
        );
        write_to_file (
            "/sys/fs/cgroup/schedtune/schedtune.prefer_idle", "1"
        );
        write_to_file (
            "/proc/sys/kernel/sched_boost", "1"
        );

        /* Move big tasks from little cluster to big cluster */
        write_to_file (
            "/proc/sys/kernel/sched_walt_rotate_big_tasks", "1"
        );

        /* Default kernel value */
        write_to_file (
            "/proc/sys/vm/swappiness", "60"
        );
        write_to_file (
            "/proc/sys/vm/dirty_background_ratio", "10"
        );
        write_to_file (
            "/proc/sys/vm/dirty_ratio", "20"
        );
        write_to_file (
            "/proc/sys/vm/dirty_writeback_centisecs", "500"
        );
        write_to_file (
            "/proc/sys/vm/dirty_expire_centisecs", "3000"
        );
        write_to_file (
            "/proc/sys/vm/vfs_cache_pressure", "100"
        );
        write_to_file (
            "/proc/sys/vm/compaction_proactiveness", "20"
        );

        /* Hysteresis for Low Power Mode */
        write_to_file (
            "/sys/module/lpm_levels/parameters/bias_hyst", "0"
        );

        /* qcom service locator */
        write_to_file (
            "/sys/module/service_locator/parameters/enable", "1"
        );

        /* Jiffies Until First Frequency Quanta Sampling */
        write_to_file (
            "/sys/module/rcutree/parameters/jiffies_till_first_fqs", "1"
        );

        /* Jiffies Till Next Frequency Quanta Sampling */
        write_to_file (
            "/sys/module/rcutree/parameters/jiffies_till_next_fqs", "1"
        );

        /* Priority of RCPU Kernel Threads */
        write_to_file (
            "/sys/module/rcutree/parameters/kthread_prio", "1"
        );

        /* Whether RCPU stall detection is suppressed for CPUs */
        write_to_file (
            "/sys/module/rcupdate/parameters/rcu_cpu_stall_suppress", "0"
        );

        /* Determines how frequently the kernel polls block devices  */
        write_to_file (
            "/sys/module/block/parameters/events_dfl_poll_msecs", "2000"
        );

        /* Restore frequent kernel network wakeups */
        write_to_file (
            "/proc/sys/net/ipv4/tcp_fastopen", "1027"
        );

        /* Restore TCP Retransmission Timeouts */
        write_to_file (
            "/proc/sys/net/ipv4/tcp_retries2", "15"
        );

        /* Restore TCP Time-Wait */
        write_to_file (
            "/proc/sys/net/ipv4/tcp_fin_timeout", "60"
        );

        /* Kernel memory compaction threads */
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/khugepaged/defrag", "1"
        );
        write_to_file (
            "/sys/kernel/mm/transparent_hugepage/enabled", "madvise"
        );
    }
}

