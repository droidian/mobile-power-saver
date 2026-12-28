/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>
#include <signal.h>

#include <gio/gio.h>

#include "ufs.h"
#include "../common/utils.h"

struct _UfsPrivate {
    char *ufs_path;
};

G_DEFINE_TYPE_WITH_CODE (
    Ufs,
    ufs,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (Ufs)
)

static void
ufs_dispose (GObject *ufs)
{
    G_OBJECT_CLASS (ufs_parent_class)->dispose (ufs);
}

static void
ufs_finalize (GObject *ufs)
{
    Ufs *self = UFS (ufs);

    g_free (self->priv->ufs_path);

    G_OBJECT_CLASS (ufs_parent_class)->finalize (ufs);
}

static void
ufs_class_init (UfsClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = ufs_dispose;
    object_class->finalize = ufs_finalize;
}

static void
ufs_init (Ufs *self)
{
    self->priv = ufs_get_instance_private (self);
    self->priv->ufs_path = get_ufs_path ();
}

/**
 * ufs_new:
 *
 * Creates a new #Ufs
 *
 * Returns: (transfer full): a new #Ufs
 *
 **/
GObject *
ufs_new (void)
{
    GObject *ufs;

    ufs = g_object_new (TYPE_UFS, NULL);

    return ufs;
}

/**
 * ufs_set_powersave:
 *
 * Enable powersave on UFS
 *
 * @param #Ufs
 * @param powersave: True if we want to powersave
 *
 */
void
ufs_set_powersave (Ufs   *self,
                   gboolean  powersave)
{
    g_autofree char *spm_level = NULL;
    g_autofree char *rpm_level = NULL;
    g_autofree char *gate_delay = NULL;
    g_autofree char *auto_hibern8 = NULL;
    const char *lvl = powersave ? "4" : "3";   /* never 5 until proven stable */
    const char *clk_delay = powersave ? "10" : "150";
    const char *hibern8_delay = powersave ? "1000" : "150000";

    g_return_if_fail (self->priv->ufs_path != NULL);

    spm_level = g_build_filename (self->priv->ufs_path, "spm_lvl", NULL);
    rpm_level = g_build_filename (self->priv->ufs_path, "rpm_lvl", NULL);
    gate_delay = g_build_filename (self->priv->ufs_path, "clkgate_delay_ms", NULL);
    auto_hibern8 = g_build_filename (self->priv->ufs_path, "auto_hibern8", NULL);

    write_to_file (rpm_level, lvl);
    write_to_file (spm_level, lvl);
    write_to_file (gate_delay, clk_delay);
    write_to_file (auto_hibern8, hibern8_delay);
}

