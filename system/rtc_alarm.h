/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#ifndef RTC_H
#define RTC_H

#include <glib.h>
#include <glib-object.h>
#include <gio/gio.h>
#include <gio/gunixinputstream.h>

#include <linux/rtc.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#define TYPE_RTC_ALARM \
    (rtc_alarm_get_type ())
#define RTC_ALARM(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST \
    ((obj), TYPE_RTC_ALARM, RtcAlarm))
#define RTC_ALARM_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_CAST \
    ((cls), TYPE_RTC_ALARM, RtcAlarmClass))
#define IS_RTC_ALARM(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE \
    ((obj), TYPE_RTC_ALARM))
#define IS_RTC_ALARM_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_TYPE \
    ((cls), TYPE_RTC_ALARM))
#define RTC_ALARM_GET_CLASS(obj) \
    (G_TYPE_INSTANCE_GET_CLASS \
    ((obj), TYPE_RTC_ALARM, RtcAlarmClass))

G_BEGIN_DECLS

typedef struct _RtcAlarm RtcAlarm;
typedef struct _RtcAlarmClass RtcAlarmClass;
typedef struct _RtcAlarmPrivate RtcAlarmPrivate;

struct _RtcAlarm {
    GObject parent;
    RtcAlarmPrivate *priv;
};

struct _RtcAlarmClass {
    GObjectClass parent_class;
};

GType           rtc_alarm_get_type      (void) G_GNUC_CONST;

GObject*        rtc_alarm_new           (void);
void            rtc_alarm_add           (RtcAlarm *self,
                                         const gint timeout);
void            rtc_alarm_clear         (RtcAlarm *self);

G_END_DECLS

#endif

