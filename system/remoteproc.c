/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>
#include <signal.h>

#include <gio/gio.h>

#include "remoteproc.h"
#include "../common/utils.h"

struct _RemoteProcPrivate {
    char *cdsp_path;
    char *slpi_path;
};

G_DEFINE_TYPE_WITH_CODE (
    RemoteProc,
    remote_proc,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (RemoteProc)
)

static void
remote_proc_dispose (GObject *remote_proc)
{
    G_OBJECT_CLASS (remote_proc_parent_class)->dispose (remote_proc);
}

static void
remote_proc_finalize (GObject *remote_proc)
{
    RemoteProc *self = REMOTEPROC (remote_proc);

    g_free (self->priv->cdsp_path);
    g_free (self->priv->slpi_path);

    G_OBJECT_CLASS (remote_proc_parent_class)->finalize (remote_proc);
}

static void
remote_proc_class_init (RemoteProcClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = remote_proc_dispose;
    object_class->finalize = remote_proc_finalize;
}

static void
remote_proc_init (RemoteProc *self)
{
    self->priv = remote_proc_get_instance_private (self);
    self->priv->cdsp_path = get_remote_proc_path ("cdsp");
    self->priv->slpi_path = get_remote_proc_path ("slpi");
}

/**
 * remote_proc_new:
 *
 * Creates a new #RemoteProc
 *
 * Returns: (transfer full): a new #RemoteProc
 *
 **/
GObject *
remote_proc_new (void)
{
    GObject *remote_proc;

    remote_proc = g_object_new (TYPE_REMOTEPROC, NULL);

    return remote_proc;
}

/**
 * remote_proc_set_powersave:
 *
 * Enable powersave on REMOTEPROC
 *
 * @param #RemoteProc
 * @param powersave: True if we want to powersave
 *
 */
void
remote_proc_set_powersave (RemoteProc   *self,
                           gboolean  powersave)
{
    const char *state = powersave ? "stop" : "start";

    if (self->priv->cdsp_path != NULL) {
        write_to_file (self->priv->cdsp_path, state);
    }
    if (self->priv->slpi_path != NULL) {
        write_to_file (self->priv->slpi_path, state);
    }
}
