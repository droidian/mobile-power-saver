#ifndef WAKEUP_H
#define WAKEUP_H

#include <glib.h>
#include <glib-object.h>
#include "../common/define.h"

#define TYPE_WAKEUP \
    (wakeup_get_type ())
#define WAKEUP(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST \
    ((obj), TYPE_WAKEUP, Wakeup))
#define WAKEUP_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_CAST \
    ((cls), TYPE_WAKEUP, WakeupClass))
#define IS_WAKEUP(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE \
    ((obj), TYPE_WAKEUP))
#define IS_WAKEUP_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_TYPE \
    ((cls), TYPE_WAKEUP))
#define WAKEUP_GET_CLASS(obj) \
    (G_TYPE_INSTANCE_GET_CLASS \
    ((obj), TYPE_WAKEUP, WakeupClass))

G_BEGIN_DECLS

typedef struct _Wakeup Wakeup;
typedef struct _WakeupClass WakeupClass;

struct _Wakeup {
    GObject parent;
};

struct _WakeupClass {
    GObjectClass parent_class;
};

GType           wakeup_get_type                  (void) G_GNUC_CONST;

GObject*        wakeup_new                       (void);
void            wakeup_set_powersave             (Wakeup   *self,
                                                  gboolean  powersave);

G_END_DECLS

#endif
