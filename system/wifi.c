/*
 * Copyright Cedric Bellegarde <cedric.bellegarde@adishatz.org>
 */

#include <stdio.h>
#include <stdarg.h>
#include <net/if.h>
#include <stdint.h>
#include <netlink/errno.h>
#include <netlink/netlink.h>
#include <netlink/genl/genl.h>
#include <netlink/genl/ctrl.h>
#include <linux/nl80211.h>

#include <gio/gio.h>

#include "wifi.h"
#include "../common/define.h"
#include "../common/utils.h"

#define WPA_DBUS_NAME       "fi.w1.wpa_supplicant1"
#define WPA_DBUS_PATH       "/fi/w1/wpa_supplicant1"
#define WPA_DBUS_INTERFACE  "fi.w1.wpa_supplicant1"
#define WPA_DBUS_IFACE_INTERFACE  "fi.w1.wpa_supplicant1.Interface"

#define WPA_DEFAULT_SCAN_INTERVAL 5
#define WPA_POWERSAVE_SCAN_INTERVAL 120


struct _WiFiPrivate {
    GDBusProxy *wpa_proxy;

    struct nl_sock *socket;

    gint ifindex;
    gint genl_family_id;
};

G_DEFINE_TYPE_WITH_CODE (
    WiFi,
    wifi,
    G_TYPE_OBJECT,
    G_ADD_PRIVATE (WiFi)
)

static int finish_handler (struct nl_msg *msg,
                           void          *arg)
{
    int *ret = arg;
    *ret = 0;
    return NL_SKIP;
}

/* Yes, we only handle one WiFi interface */
static int get_wifi_interface (struct nl_msg *msg,
                               void          *arg)
{
    WiFi *self = WIFI (arg);
    struct nlattr *tb_msg[NL80211_ATTR_MAX + 1];
    struct genlmsghdr *gnlh = nlmsg_data (nlmsg_hdr (msg));

    g_return_val_if_fail (self->priv->ifindex == -1, NL_SKIP);

    nla_parse(
        tb_msg,
        NL80211_ATTR_MAX,
        genlmsg_attrdata (gnlh, 0),
        genlmsg_attrlen(gnlh, 0),
        NULL
    );

    if (tb_msg[NL80211_ATTR_IFNAME]) {
        const char *ifname = nla_get_string(tb_msg[NL80211_ATTR_IFNAME]);
        if (g_str_has_prefix (ifname, "wl"))
            self->priv->ifindex = if_nametoindex (ifname);
    }

    return NL_SKIP;
}

static struct nl_msg *
nl80211_alloc_msg(WiFi    *self,
                  uint8_t  cmd)
{
    struct nl_msg *msg = NULL;

    msg = nlmsg_alloc();

    g_return_val_if_fail (msg != NULL, NULL);

    genlmsg_put(msg, NL_AUTO_PORT, NL_AUTO_SEQ, self->priv->genl_family_id, 0, 0, cmd, 0);
    NLA_PUT_U32(msg, NL80211_ATTR_IFINDEX, self->priv->ifindex);
    return msg;

nla_put_failure:
    g_return_val_if_reached(NULL);
}

static void
wifi_set_wowlan (WiFi     *self,
                 gboolean  enable)
{
    struct nl_msg *msg;
    struct nlattr *triggers;
    int ret;

    msg = nl80211_alloc_msg (self, NL80211_CMD_SET_WOWLAN);
    g_return_if_fail (msg != NULL);

    if (enable) {
        triggers = nla_nest_start (msg, NL80211_ATTR_WOWLAN_TRIGGERS);
        if (triggers == NULL)
            goto nla_put_failure;

        /* Let the firmware keep running during suspend instead of
         * mac80211 tearing down the interface and reloading firmware on resume.
         * Wake triggers: AP disconnect and magic packet only (no pattern/any,
         * otherwise broadcast traffic would wake the phone constantly).
         */
        NLA_PUT_FLAG (msg, NL80211_WOWLAN_TRIG_DISCONNECT);
        NLA_PUT_FLAG (msg, NL80211_WOWLAN_TRIG_MAGIC_PKT);

        nla_nest_end (msg, triggers);
    }

    ret = nl_send_sync (self->priv->socket, msg);
    if (ret < 0)
        g_warning ("Can't %s WoWLAN: %s",
                   enable ? "enable" : "disable",
                   nl_geterror (ret)
        );
    return;

nla_put_failure:
    nlmsg_free (msg);
    g_warning ("Can't build WoWLAN message");
}

static void
init_wifi_interfaces(WiFi *self)
{
    struct nl_msg *msg;
    struct nl_cb *cb;
    gint err = 1;

    msg = nlmsg_alloc();
    g_return_if_fail (msg != NULL);

    cb = nl_cb_alloc (NL_CB_DEFAULT);
    if (cb == NULL) {
        nlmsg_free (msg);
        return;
    }

    nl_cb_set (cb, NL_CB_VALID, NL_CB_CUSTOM, get_wifi_interface, self);
    genlmsg_put (msg, 0, 0, self->priv->genl_family_id , 0,
                NLM_F_DUMP, NL80211_CMD_GET_INTERFACE, 0);
    nl_send_auto_complete(self->priv->socket, msg);

    nl_cb_set(cb, NL_CB_FINISH, NL_CB_CUSTOM, finish_handler, &err);

    while (err > 0)
        nl_recvmsgs(self->priv->socket, cb);

    nlmsg_free (msg);
    nl_cb_put (cb);
}

static char*
get_dbus_path (GDBusProxy *proxy) {
    g_autoptr (GError) error = NULL;
    g_autoptr(GVariant) value = NULL;
    g_autoptr(GVariant) inner_value = NULL;
    g_autoptr (GVariantIter) iter = NULL;
    const char *path;

    value = g_dbus_proxy_call_sync(
        proxy,
        "Get",
        g_variant_new (
            "(ss)",
            WPA_DBUS_INTERFACE,
            "Interfaces"
        ),
        G_DBUS_CALL_FLAGS_NONE,
        -1,
        NULL,
        &error);

    if (error != NULL) {
        g_error ("Can't list wpa interfaces: %s", error->message);
        return NULL;
    }

    g_variant_get (value, "(v)", &inner_value);
    g_variant_get (inner_value, "ao", &iter);
    /* Only hanle first connection */
    while (g_variant_iter_loop(iter, "&o", &path, NULL)) {
        return g_strdup (path);
    }
    return NULL;
}

static void
wifi_dispose (GObject *wifi)
{
    WiFi *self = WIFI (wifi);

    g_clear_object (&self->priv->wpa_proxy);

    G_OBJECT_CLASS (wifi_parent_class)->dispose (wifi);
}

static void
wifi_finalize (GObject *wifi)
{
    WiFi *self = WIFI (wifi);

    nl_socket_free (self->priv->socket);

    G_OBJECT_CLASS (wifi_parent_class)->finalize (wifi);
}

static void
wifi_class_init (WiFiClass *klass)
{
    GObjectClass *object_class;

    object_class = G_OBJECT_CLASS (klass);
    object_class->dispose = wifi_dispose;
    object_class->finalize = wifi_finalize;
}

static void
wifi_init (WiFi *self)
{
    g_autoptr (GError) error = NULL;

    self->priv = wifi_get_instance_private (self);

    self->priv->wpa_proxy = g_dbus_proxy_new_for_bus_sync(
        G_BUS_TYPE_SYSTEM,
        0,
        NULL,
        WPA_DBUS_NAME,
        WPA_DBUS_PATH,
        DBUS_PROPERTIES_INTERFACE,
        NULL,
        &error
    );

    if (error != NULL) {
        g_error ("Can't contact wpa_supplicant: %s", error->message);
    }

    self->priv->ifindex = -1;

    self->priv->socket = nl_socket_alloc ();

    g_return_if_fail (self->priv->socket != NULL);

    nl_socket_set_buffer_size(self->priv->socket, 8192, 8192);

    if (genl_connect (self->priv->socket)) {
        nl_socket_free (self->priv->socket);
        return;
    }

    self->priv->genl_family_id = genl_ctrl_resolve(
        self->priv->socket, "nl80211"
    );
}

/**
 * wifi_new:
 *
 * Creates a new #WiFi
 *
 * Returns: (transfer full): a new #WiFi
 *
 **/
GObject *
wifi_new (void)
{
    GObject *wifi;

    wifi = g_object_new (TYPE_WIFI, NULL);

    return wifi;
}

/**
 * wifi_set_powersave:
 *
 * Set wifi devices to powersave
 *
 * @param #WiFi
 * @param powersave: True to enable powersave
 */
void
wifi_set_powersave (WiFi     *self,
                    gboolean  powersave)
{
    g_autofree char *path = get_dbus_path (self->priv->wpa_proxy);
    g_autoptr (GDBusProxy) iface_proxy = NULL;
    g_autoptr (GError) error = NULL;
    struct nl_msg *msg  = NULL;
    guint interval;

    if (path != NULL) {
        if (powersave)
            interval = WPA_POWERSAVE_SCAN_INTERVAL;
        else
            interval = WPA_DEFAULT_SCAN_INTERVAL;

        iface_proxy = g_dbus_proxy_new_for_bus_sync(
            G_BUS_TYPE_SYSTEM,
            0,
            NULL,
            WPA_DBUS_NAME,
            path,
            DBUS_PROPERTIES_INTERFACE,
            NULL,
            &error
        );

        if (error != NULL) {
            g_warning ("Can't set wpa scan interval: %s", error->message);
        } else {
            g_autoptr (GVariant) value = NULL;
            value = g_dbus_proxy_call_sync (
                iface_proxy,
                "Set",
                g_variant_new (
                    "(ssv)",
                    WPA_DBUS_IFACE_INTERFACE,
                    "ScanInterval",
                    g_variant_new ("i", interval)
                ),
                G_DBUS_CALL_FLAGS_NONE,
                -1,
                NULL,
                &error
            );

            if (error != NULL) {
                g_warning ("Can't set wpa scan interval: %s", error->message);
            }
        }
    }

    g_return_if_fail (self->priv->socket != NULL);

    if (self->priv->ifindex == -1) {
        init_wifi_interfaces (self);
    }

    g_return_if_fail (self->priv->ifindex != -1);

    msg = nl80211_alloc_msg(self, NL80211_CMD_SET_POWER_SAVE);
    nla_put_u32(msg,
                NL80211_ATTR_PS_STATE,
                powersave == 1 ? NL80211_PS_ENABLED : NL80211_PS_DISABLED);
    nl_send_auto(self->priv->socket, msg);

    nlmsg_free(msg);

    wifi_set_wowlan (self, powersave);
}


