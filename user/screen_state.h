/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#ifndef SCREEN_STATE_H
#define SCREEN_STATE_H

#include <glib.h>
#include <glib-object.h>

#define TYPE_SCREEN_STATE \
    (screen_state_get_type ())
#define SCREEN_STATE(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST \
    ((obj), TYPE_SCREEN_STATE, ScreenState))
#define SCREEN_STATE_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_CAST \
    ((cls), TYPE_SCREEN_STATE, ScreenStateClass))
#define IS_SCREEN_STATE(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE \
    ((obj), TYPE_SCREEN_STATE))
#define IS_SCREEN_STATE_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_TYPE \
    ((cls), TYPE_SCREEN_STATE))
#define SCREEN_STATE_GET_CLASS(obj) \
    (G_TYPE_INSTANCE_GET_CLASS \
    ((obj), TYPE_SCREEN_STATE, ScreenStateClass))

G_BEGIN_DECLS

typedef struct _ScreenState ScreenState;
typedef struct _ScreenStateClass ScreenStateClass;
typedef struct _ScreenStatePrivate ScreenStatePrivate;

struct _ScreenState {
    GObject parent;
    ScreenStatePrivate *priv;
};

struct _ScreenStateClass {
    GObjectClass parent_class;
};

GType           screen_state_get_type            (void) G_GNUC_CONST;

GObject*        screen_state_new                 (void);

G_END_DECLS

#endif


