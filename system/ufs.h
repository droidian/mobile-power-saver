/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#ifndef UFS_H
#define UFS_H

#include <glib.h>
#include <glib-object.h>
#include "../common/define.h"

#define TYPE_UFS \
    (ufs_get_type ())
#define UFS(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST \
    ((obj), TYPE_UFS, Ufs))
#define UFS_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_CAST \
    ((cls), TYPE_UFS, UfsClass))
#define IS_UFS(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE \
    ((obj), TYPE_UFS))
#define IS_UFS_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_TYPE \
    ((cls), TYPE_UFS))
#define UFS_GET_CLASS(obj) \
    (G_TYPE_INSTANCE_GET_CLASS \
    ((obj), TYPE_UFS, UfsClass))

G_BEGIN_DECLS

typedef struct _Ufs Ufs;
typedef struct _UfsClass UfsClass;
typedef struct _UfsPrivate UfsPrivate;

struct _Ufs {
    GObject parent;
    UfsPrivate *priv;
};

struct _UfsClass {
    GObjectClass parent_class;
};

GType           ufs_get_type                     (void) G_GNUC_CONST;

GObject*        ufs_new                          (void);
void            ufs_set_powersave                (Ufs      *self,
                                                  gboolean  powersave);

G_END_DECLS

#endif

