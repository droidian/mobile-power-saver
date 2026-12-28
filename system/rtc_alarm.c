/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */
#include "rtc_alarm.h"

#define RTC_DEVICE "/dev/rtc0"

G_DEFINE_TYPE_WITH_CODE (
    RtcAlarm,
    rtc_alarm,
    G_TYPE_OBJECT,
    NULL
)

static gint64
get_timestamp (RtcAlarm *self)
{
    struct rtc_time rtc_tm;
    int fd, retval;
    g_autoptr (GDateTime) datetime = NULL;
    guint64 timestamp = 0;

    fd = open (RTC_DEVICE, O_RDONLY);

    if (fd ==  -1) {
        g_warning ("Could not open %s", RTC_DEVICE);
        goto out;
    }

    retval = ioctl (fd, RTC_RD_TIME, &rtc_tm);
    if (retval == -1) {
        g_warning ("Could not read RTC time");
        goto close;
    }

    datetime = g_date_time_new_utc (
        rtc_tm.tm_year + 1900,
        rtc_tm.tm_mon + 1,
        rtc_tm.tm_mday,
        rtc_tm.tm_hour,
        rtc_tm.tm_min,
        rtc_tm.tm_sec
    );

    timestamp = g_date_time_to_unix (datetime);

close:
    close (fd);
out:
    return timestamp;
}

static gboolean
set_rtc (RtcAlarm *self, const gint64 timestamp)
{
    int fd, retval;
    time_t alarm_time = (time_t) timestamp;
    struct tm tm;
    struct rtc_wkalrm wake = { 0 };

    g_message ("Set RTC alarm at: %" G_GINT64_FORMAT, timestamp);

    if (gmtime_r (&alarm_time, &tm) == NULL) {
        g_warning ("Could not convert RTC alarm timestamp");
        return FALSE;
    }

    wake.time.tm_sec = tm.tm_sec;
    wake.time.tm_min = tm.tm_min;
    wake.time.tm_hour = tm.tm_hour;
    wake.time.tm_mday = tm.tm_mday;
    wake.time.tm_mon = tm.tm_mon;
    wake.time.tm_year = tm.tm_year;
    wake.time.tm_wday = -1;
    wake.time.tm_yday = -1;
    wake.time.tm_isdst = -1;
    wake.enabled = 1;

    fd = open (RTC_DEVICE, O_RDWR);

    if (fd ==  -1) {
        g_warning ("Could not open: %s", RTC_DEVICE);
        return FALSE;
    }

    retval = ioctl (fd, RTC_WKALM_SET, &wake);
    if (retval < 0) {
        g_warning ("Could not set an alarm");
    }

    close(fd);

    return retval >= 0;
}

static void
rtc_alarm_dispose (GObject *rct_alarm)
{
    G_OBJECT_CLASS (rtc_alarm_parent_class)->dispose (rct_alarm);
}

static void
rtc_alarm_finalize (GObject *rct_alarm)
{
    RtcAlarm *self = RTC_ALARM (rct_alarm);

    g_free (self->priv);

    G_OBJECT_CLASS (rtc_alarm_parent_class)->finalize (rct_alarm);
}

static void
rtc_alarm_class_init (RtcAlarmClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = rtc_alarm_dispose;
    object_class->finalize = rtc_alarm_finalize;
}

static void
rtc_alarm_init (RtcAlarm *self)
{
}

/**
 * rtc_alarm_new:
 *
 * Creates a new #RtcAlarm
 *
 * Returns: (transfer full): a new #RtcAlarm
 *
 **/
GObject *
rtc_alarm_new (void)
{
    GObject *rtc_alarm;

    rtc_alarm = g_object_new (TYPE_RTC_ALARM, NULL);

    return rtc_alarm;
}

/**
 * rtc_alarm_add:
 * @self: a #RtcAlarm
 * @timeout: Run alarm in `timeout` seconds
 *
 * Add a new alarm running in when timeout expires
 **/
void
rtc_alarm_add (RtcAlarm     *self,
               const gint    timeout)
{
    gint64 timestamp = get_timestamp (self);

    if (timestamp > 0)
        set_rtc (self, timestamp + timeout);
}

/**
 * rtc_alarm_clear:
 * @self: a #RtcAlarm
 *
 * Clear current alarm
 **/
void
rtc_alarm_clear (RtcAlarm *self)
{
    int fd = open (RTC_DEVICE, O_RDONLY);

    if (fd == -1) {
        g_warning ("Could not open %s: %s", RTC_DEVICE, g_strerror (errno));
        return;
    }
    if (ioctl (fd, RTC_AIE_OFF, 0) == -1)
        g_warning ("Could not clear alarm: %s", g_strerror (errno));
    close (fd);
}
