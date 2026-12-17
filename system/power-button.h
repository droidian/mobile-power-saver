/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#ifndef POWER_BUTTON_H
#define POWER_BUTTON_H

#include <glib.h>
#include <glib-object.h>
#include "../common/define.h"

#define TYPE_POWER_BUTTON \
    (power_button_get_type ())
#define POWER_BUTTON(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST \
    ((obj), TYPE_POWER_BUTTON, PowerButton))
#define POWER_BUTTON_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_CAST \
    ((cls), TYPE_POWER_BUTTON, PowerButtonClass))
#define IS_POWER_BUTTON(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE \
    ((obj), TYPE_POWER_BUTTON))
#define IS_POWER_BUTTON_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_TYPE \
    ((cls), TYPE_POWER_BUTTON))
#define POWER_BUTTON_GET_CLASS(obj) \
    (G_TYPE_INSTANCE_GET_CLASS \
    ((obj), TYPE_POWER_BUTTON, PowerButtonClass))

G_BEGIN_DECLS

typedef struct _PowerButton PowerButton;
typedef struct _PowerButtonClass PowerButtonClass;
typedef struct _PowerButtonPrivate PowerButtonPrivate;

struct _PowerButton {
    GObject parent;
    PowerButtonPrivate *priv;
};

struct _PowerButtonClass {
    GObjectClass parent_class;
};

GType           power_button_get_type                     (void) G_GNUC_CONST;

GObject*        power_button_new                          (void);

G_END_DECLS

#endif


