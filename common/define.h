/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#ifndef DEFINE_H
#define DEFINE_H

#define CPUFREQ_POLICIES_DIR "/sys/devices/system/cpu/cpufreq/"
#define DEVFREQ_DIR "/sys/class/devfreq/"
#define CGROUPS_USER_DIR "/sys/fs/cgroup/user.slice/user-%d.slice/user@%d.service"
#define CGROUPS_USER_APPS_DIR "/sys/fs/cgroup/user.slice/user-%d.slice/user@%d.service/app.slice"
#define CGROUPS_SYSTEM_SERVICES_DIR "/sys/fs/cgroup/system.slice"
#define SOC_DIR "/sys/devices/platform/soc@0"
#define DBUS_PROPERTIES_INTERFACE "org.freedesktop.DBus.Properties"

typedef enum {
    CPUSET_BACKGROUND,
    CPUSET_SYSTEM_BACKGROUND,
    CPUSET_FOREGROUND,
    CPUSET_TOPAPP
} CpuSet ;

typedef enum {
    MM_MODEM_MODE_NONE = 0,
    MM_MODEM_MODE_CS   = 1 << 0,
    MM_MODEM_MODE_2G   = 1 << 1,
    MM_MODEM_MODE_3G   = 1 << 2,
    MM_MODEM_MODE_4G   = 1 << 3,
    MM_MODEM_MODE_5G   = 1 << 4,
    MM_MODEM_MODE_ANY  = 0xFFFFFFFF
} MMModemMode;

typedef enum {
    POWERSAVE_NONE       = 0,
    POWERSAVE_CPU_BIG    = 1 << 0,
    POWERSAVE_CPU_LITTLE = 1 << 1,
    POWERSAVE_DEVICES    = 1 << 2,
    POWERSAVE_WIFI       = 1 << 3,
    POWERSAVE_KERNEL     = 1 << 4,
    POWERSAVE_UFS        = 1 << 5,
    POWERSAVE_ALL        = 0xFFFFFFFF
} PowerSaveMode;

typedef enum {
    SYSTEM_SUSPEND_ENTER,
    SYSTEM_SUSPEND_LEAVE
} SuspendMode;

typedef enum {
    DOZING_NONE,
    DOZING_IDLE,
    DOZING_SUSPEND
} DozingMode;

#endif
