/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#ifndef REMOTEPROC_H
#define REMOTEPROC_H

#include <glib.h>
#include <glib-object.h>
#include "../common/define.h"

#define TYPE_REMOTEPROC \
    (remote_proc_get_type ())
#define REMOTEPROC(obj) \
    (G_TYPE_CHECK_INSTANCE_CAST \
    ((obj), TYPE_REMOTEPROC, RemoteProc))
#define REMOTEPROC_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_CAST \
    ((cls), TYPE_REMOTEPROC, RemoteProcClass))
#define IS_REMOTEPROC(obj) \
    (G_TYPE_CHECK_INSTANCE_TYPE \
    ((obj), TYPE_REMOTEPROC))
#define IS_REMOTEPROC_CLASS(cls) \
    (G_TYPE_CHECK_CLASS_TYPE \
    ((cls), TYPE_REMOTEPROC))
#define REMOTEPROC_GET_CLASS(obj) \
    (G_TYPE_INSTANCE_GET_CLASS \
    ((obj), TYPE_REMOTEPROC, RemoteProcClass))

G_BEGIN_DECLS

typedef struct _RemoteProc RemoteProc;
typedef struct _RemoteProcClass RemoteProcClass;
typedef struct _RemoteProcPrivate RemoteProcPrivate;

struct _RemoteProc {
    GObject parent;
    RemoteProcPrivate *priv;
};

struct _RemoteProcClass {
    GObjectClass parent_class;
};

GType           remote_proc_get_type                     (void) G_GNUC_CONST;

GObject*        remote_proc_new                          (void);
void            remote_proc_set_powersave                (RemoteProc      *self,
                                                  gboolean  powersave);

G_END_DECLS

#endif

