#include "girisys/girisys.h"
#include "giri_bounded_copy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef GIRI_HAVE_SDBUS
#  include <arpa/inet.h>
#  include <errno.h>
#  include <ifaddrs.h>
#  include <net/if.h>
#  include <systemd/sd-bus.h>

static void dbus_safe_copy(char *dst, size_t dst_sz, const char *src) {
    giri_bounded_copy(dst, dst_sz, src);
}

static void set_err_msg(char *err_buf, size_t err_sz, const char *msg) {
    if (err_buf && err_sz > 0) {
        dbus_safe_copy(err_buf, err_sz, msg ? msg : "Unknown NetworkManager error");
    }
}

static bool query_ip4_from_config(sd_bus *bus, const char *ip4_path, char *out, size_t out_sz) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *msg = NULL;
    bool found = false;
    if (!bus || !ip4_path || ip4_path[0] == '\0' || strcmp(ip4_path, "/") == 0 || !out || out_sz == 0) {
        return false;
    }
    if (sd_bus_get_property(
            bus,
            "org.freedesktop.NetworkManager",
            ip4_path,
            "org.freedesktop.NetworkManager.IP4Config",
            "AddressData",
            &err,
            &msg,
            "aa{sv}"
        ) >= 0 && msg) {
        if (sd_bus_message_enter_container(msg, SD_BUS_TYPE_ARRAY, "a{sv}") >= 0) {
            while (!found && sd_bus_message_enter_container(msg, SD_BUS_TYPE_ARRAY, "{sv}") > 0) {
                while (sd_bus_message_enter_container(msg, SD_BUS_TYPE_DICT_ENTRY, "sv") > 0) {
                    const char *k = NULL;
                    if (sd_bus_message_read(msg, "s", &k) >= 0 && k && strcmp(k, "address") == 0) {
                        const char *v = NULL;
                        if (sd_bus_message_enter_container(msg, SD_BUS_TYPE_VARIANT, "s") >= 0) {
                            if (sd_bus_message_read(msg, "s", &v) >= 0 && v && v[0] != '\0') {
                                dbus_safe_copy(out, out_sz, v);
                                found = true;
                            }
                            sd_bus_message_exit_container(msg);
                        }
                    } else {
                        sd_bus_message_skip(msg, "v");
                    }
                    sd_bus_message_exit_container(msg);
                }
                sd_bus_message_exit_container(msg);
            }
            sd_bus_message_exit_container(msg);
        }
        sd_bus_message_unref(msg);
    }
    sd_bus_error_free(&err);
    return found;
}

static bool query_bool_prop(sd_bus *bus, const char *path, const char *iface, const char *prop, bool fallback) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int bval = fallback ? 1 : 0;
    int rc = sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", path, iface, prop, &err, 'b', &bval);
    sd_bus_error_free(&err);
    return (rc >= 0) ? (bval != 0) : fallback;
}

static bool read_ssid_prop(sd_bus *bus, const char *ap_path, char *out, size_t out_sz) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *msg = NULL;
    bool ok = false;
    if (!out || out_sz == 0) {
        return false;
    }
    out[0] = '\0';
    if (sd_bus_get_property(
            bus,
            "org.freedesktop.NetworkManager",
            ap_path,
            "org.freedesktop.NetworkManager.AccessPoint",
            "Ssid",
            &err,
            &msg,
            "ay"
        ) >= 0 && msg) {
        const void *bytes = NULL;
        size_t len = 0;
        if (sd_bus_message_read_array(msg, 'y', &bytes, &len) >= 0 && bytes && len > 0) {
            size_t copy_len = (len >= out_sz) ? (out_sz - 1U) : len;
            memcpy(out, bytes, copy_len);
            out[copy_len] = '\0';
            ok = true;
        }
        sd_bus_message_unref(msg);
    }
    sd_bus_error_free(&err);
    return ok;
}

static bool find_first_wifi_device(sd_bus *bus, char *dev_path_out, size_t dev_path_sz) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    bool found = false;
    if (!dev_path_out || dev_path_sz == 0) {
        return false;
    }
    dev_path_out[0] = '\0';
    if (sd_bus_call_method(
            bus,
            "org.freedesktop.NetworkManager",
            "/org/freedesktop/NetworkManager",
            "org.freedesktop.NetworkManager",
            "GetDevices",
            &err,
            &reply,
            ""
        ) >= 0 && reply) {
        if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "o") >= 0) {
            const char *dp = NULL;
            while (!found && sd_bus_message_read(reply, "o", &dp) > 0) {
                sd_bus_error err2 = SD_BUS_ERROR_NULL;
                uint32_t dtype = 0;
                if (sd_bus_get_property_trivial(
                        bus,
                        "org.freedesktop.NetworkManager",
                        dp,
                        "org.freedesktop.NetworkManager.Device",
                        "DeviceType",
                        &err2,
                        'u',
                        &dtype
                    ) >= 0 && dtype == 2U) {
                    dbus_safe_copy(dev_path_out, dev_path_sz, dp);
                    found = true;
                }
                sd_bus_error_free(&err2);
            }
            sd_bus_message_exit_container(reply);
        }
        sd_bus_message_unref(reply);
    }
    sd_bus_error_free(&err);
    return found;
}

static void find_primary_ipv4(char *out, size_t out_sz) {
    struct ifaddrs *ifaddr = NULL;
    struct ifaddrs *ifa;
    if (!out || out_sz == 0) {
        return;
    }
    out[0] = '\0';
    if (getifaddrs(&ifaddr) != 0) {
        return;
    }
    for (ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
        struct sockaddr_in sin;
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if ((ifa->ifa_flags & IFF_UP) == 0U || (ifa->ifa_flags & IFF_LOOPBACK) != 0U) {
            continue;
        }
        memcpy(&sin, ifa->ifa_addr, sizeof(sin));
        if (inet_ntop(AF_INET, &sin.sin_addr, out, (socklen_t)out_sz) != NULL) {
            break;
        }
    }
    freeifaddrs(ifaddr);
}
#endif

giri_sys_status_t giri_sys_query_network(giri_sys_network_t *out) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *msg = NULL;
    uint32_t nm_state = 0;
    const char *primary_conn = NULL;
    char *conn_type = NULL;
    const char *ap_path = NULL;
    int rc;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->signal_pct = -1;

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 300000ULL);

    rc = sd_bus_get_property_trivial(
        bus,
        "org.freedesktop.NetworkManager",
        "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager",
        "State",
        &err,
        'u',
        &nm_state
    );
    if (rc < 0) {
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    out->available = true;
    out->wifi_enabled = query_bool_prop(
        bus, "/org/freedesktop/NetworkManager", "org.freedesktop.NetworkManager", "WirelessEnabled", false);
    {
        bool rfkill_hw = query_bool_prop(
            bus, "/org/freedesktop/NetworkManager", "org.freedesktop.NetworkManager", "WirelessHardwareEnabled", false);
        char wifi_dev[256] = {0};
        out->wifi_hw_enabled = rfkill_hw && find_first_wifi_device(bus, wifi_dev, sizeof(wifi_dev));
    }
    {
        bool net_enabled = query_bool_prop(
            bus, "/org/freedesktop/NetworkManager", "org.freedesktop.NetworkManager", "NetworkingEnabled", true);
        out->airplane_mode = (!net_enabled && !out->wifi_enabled);
    }
    /* NM_STATE_CONNECTING(40), CONNECTED_LOCAL(50), SITE(60), GLOBAL(70) */
    if (nm_state == 40U) {
        out->connecting = true;
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_OK;
    }
    if (nm_state < 50U) {
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_OK;
    }

    out->connected = true;
    out->type = GIRI_NET_OTHER;

    rc = sd_bus_get_property(
        bus,
        "org.freedesktop.NetworkManager",
        "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager",
        "PrimaryConnection",
        &err,
        &msg,
        "o"
    );
    if (rc >= 0 && msg && sd_bus_message_read(msg, "o", &primary_conn) >= 0 &&
        primary_conn && strcmp(primary_conn, "/") != 0) {
        sd_bus_error err2 = SD_BUS_ERROR_NULL;
        sd_bus_message *ap_msg = NULL;
        sd_bus_message *ip4_msg = NULL;
        const char *ip4_path = NULL;

        if (sd_bus_get_property(
                bus,
                "org.freedesktop.NetworkManager",
                primary_conn,
                "org.freedesktop.NetworkManager.Connection.Active",
                "Ip4Config",
                &err2,
                &ip4_msg,
                "o"
            ) >= 0 && ip4_msg &&
            sd_bus_message_read(ip4_msg, "o", &ip4_path) >= 0) {
            (void)query_ip4_from_config(bus, ip4_path, out->ip_addr, sizeof(out->ip_addr));
        }
        if (ip4_msg) {
            sd_bus_message_unref(ip4_msg);
        }
        sd_bus_error_free(&err2);

        if (sd_bus_get_property_string(
                bus,
                "org.freedesktop.NetworkManager",
                primary_conn,
                "org.freedesktop.NetworkManager.Connection.Active",
                "Type",
                &err2,
                &conn_type
            ) >= 0 && conn_type) {
            if (strstr(conn_type, "wireless") != NULL || strstr(conn_type, "wifi") != NULL) {
                out->type = GIRI_NET_WIFI;
            } else if (strstr(conn_type, "ethernet") != NULL) {
                out->type = GIRI_NET_ETHERNET;
            }
            free(conn_type);
            conn_type = NULL;
        }
        sd_bus_error_free(&err2);

        if (out->type == GIRI_NET_WIFI &&
            sd_bus_get_property(
                bus,
                "org.freedesktop.NetworkManager",
                primary_conn,
                "org.freedesktop.NetworkManager.Connection.Active",
                "SpecificObject",
                &err2,
                &ap_msg,
                "o"
            ) >= 0 && ap_msg &&
            sd_bus_message_read(ap_msg, "o", &ap_path) >= 0 &&
            ap_path && strcmp(ap_path, "/") != 0) {
            sd_bus_message *ssid_msg = NULL;
            sd_bus_error err3 = SD_BUS_ERROR_NULL;
            uint8_t strength = 0;

            if (sd_bus_get_property(
                    bus,
                    "org.freedesktop.NetworkManager",
                    ap_path,
                    "org.freedesktop.NetworkManager.AccessPoint",
                    "Ssid",
                    &err3,
                    &ssid_msg,
                    "ay"
                ) >= 0 && ssid_msg) {
                const void *ssid_bytes = NULL;
                size_t ssid_len = 0;
                if (sd_bus_message_read_array(ssid_msg, 'y', &ssid_bytes, &ssid_len) >= 0 &&
                    ssid_bytes && ssid_len > 0) {
                    size_t copy_len = (ssid_len >= sizeof(out->ssid)) ? (sizeof(out->ssid) - 1U) : ssid_len;
                    memcpy(out->ssid, ssid_bytes, copy_len);
                    out->ssid[copy_len] = '\0';
                }
                sd_bus_message_unref(ssid_msg);
            }
            sd_bus_error_free(&err3);

            if (sd_bus_get_property_trivial(
                    bus,
                    "org.freedesktop.NetworkManager",
                    ap_path,
                    "org.freedesktop.NetworkManager.AccessPoint",
                    "Strength",
                    &err3,
                    'y',
                    &strength
                ) >= 0) {
                out->signal_pct = (int32_t)strength;
            }
            sd_bus_error_free(&err3);
        }
        if (ap_msg) {
            sd_bus_message_unref(ap_msg);
        }
        sd_bus_error_free(&err2);
    }

    if (out->ip_addr[0] == '\0') {
        find_primary_ipv4(out->ip_addr, sizeof(out->ip_addr));
    }
    if (msg) {
        sd_bus_message_unref(msg);
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->signal_pct = -1;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_query_bluetooth(giri_sys_bluetooth_t *out) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    int rc;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 300000ULL);

    {
        sd_bus_message *call_msg = NULL;
        rc = sd_bus_message_new_method_call(
            bus,
            &call_msg,
            "org.bluez",
            "/",
            "org.freedesktop.DBus.ObjectManager",
            "GetManagedObjects"
        );
        if (rc >= 0 && call_msg) {
            /* Never trigger a 25s systemd D-Bus activation stall when Bluetooth is absent. */
            (void)sd_bus_message_set_auto_start(call_msg, 0);
            rc = sd_bus_call(bus, call_msg, 300000ULL, &err, &reply);
            sd_bus_message_unref(call_msg);
        } else {
            rc = -1;
        }
    }
    if (rc < 0 || !reply) {
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{oa{sa{sv}}}") >= 0) {
        while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "oa{sa{sv}}") > 0) {
            const char *obj_path = NULL;
            if (sd_bus_message_read(reply, "o", &obj_path) >= 0 &&
                sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{sa{sv}}") >= 0) {
                while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}") > 0) {
                    const char *iface = NULL;
                    if (sd_bus_message_read(reply, "s", &iface) >= 0 && iface &&
                        sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{sv}") >= 0) {
                        bool is_adapter = (strcmp(iface, "org.bluez.Adapter1") == 0);
                        bool is_device = (strcmp(iface, "org.bluez.Device1") == 0);
                        bool dev_connected = false;
                        char dev_name[64] = {0};

                        if (is_adapter) {
                            out->available = true;
                        }

                        while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sv") > 0) {
                            const char *prop = NULL;
                            const char *contents = NULL;
                            char type = 0;

                            if (sd_bus_message_read(reply, "s", &prop) < 0 || !prop) {
                                sd_bus_message_skip(reply, NULL);
                                sd_bus_message_exit_container(reply);
                                continue;
                            }
                            if (sd_bus_message_peek_type(reply, &type, &contents) >= 0 && type == SD_BUS_TYPE_VARIANT) {
                                if (is_adapter && strcmp(prop, "Powered") == 0 && strcmp(contents, "b") == 0) {
                                    int bval = 0;
                                    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_VARIANT, "b") >= 0) {
                                        if (sd_bus_message_read(reply, "b", &bval) >= 0 && bval) {
                                            out->powered = true;
                                        }
                                        sd_bus_message_exit_container(reply);
                                    }
                                } else if (is_device && strcmp(prop, "Connected") == 0 && strcmp(contents, "b") == 0) {
                                    int bval = 0;
                                    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_VARIANT, "b") >= 0) {
                                        if (sd_bus_message_read(reply, "b", &bval) >= 0 && bval) {
                                            dev_connected = true;
                                        }
                                        sd_bus_message_exit_container(reply);
                                    }
                                } else if (is_device && (strcmp(prop, "Alias") == 0 || strcmp(prop, "Name") == 0) &&
                                           strcmp(contents, "s") == 0) {
                                    const char *sval = NULL;
                                    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_VARIANT, "s") >= 0) {
                                        if (sd_bus_message_read(reply, "s", &sval) >= 0 && sval && dev_name[0] == '\0') {
                                            dbus_safe_copy(dev_name, sizeof(dev_name), sval);
                                        }
                                        sd_bus_message_exit_container(reply);
                                    }
                                } else {
                                    sd_bus_message_skip(reply, "v");
                                }
                            } else {
                                sd_bus_message_skip(reply, NULL);
                            }
                            sd_bus_message_exit_container(reply);
                        }

                        if (is_device && dev_connected && out->connected_count < 8U) {
                            dbus_safe_copy(out->connected_names[out->connected_count],
                                           sizeof(out->connected_names[out->connected_count]),
                                           (dev_name[0] != '\0') ? dev_name : "Bluetooth Device");
                            ++out->connected_count;
                        }
                        sd_bus_message_exit_container(reply);
                    }
                    sd_bus_message_exit_container(reply);
                }
                sd_bus_message_exit_container(reply);
            }
            sd_bus_message_exit_container(reply);
        }
        sd_bus_message_exit_container(reply);
    }

    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return out->available ? GIRI_SYS_OK : GIRI_SYS_ERR_UNAVAILABLE;
#else
    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

#ifdef GIRI_HAVE_SDBUS
static bool query_logind_can(sd_bus *bus, const char *method, bool *any_succeeded) {
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    const char *ans = NULL;
    bool allowed = false;

    if (sd_bus_call_method(
            bus,
            "org.freedesktop.login1",
            "/org/freedesktop/login1",
            "org.freedesktop.login1.Manager",
            method,
            &err,
            &reply,
            ""
        ) >= 0 && reply) {
        if (sd_bus_message_read(reply, "s", &ans) >= 0 && ans) {
            if (any_succeeded) {
                *any_succeeded = true;
            }
            allowed = (strcmp(ans, "yes") == 0 || strcmp(ans, "challenge") == 0);
        }
        sd_bus_message_unref(reply);
    }
    sd_bus_error_free(&err);
    return allowed;
}
#endif

giri_sys_status_t giri_sys_query_power_caps(giri_sys_power_caps_t *out) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    bool ok = false;

    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 300000ULL);

    out->can_poweroff = query_logind_can(bus, "CanPowerOff", &ok);
    out->can_reboot = query_logind_can(bus, "CanReboot", &ok);
    out->can_suspend = query_logind_can(bus, "CanSuspend", &ok);
    out->can_hibernate = query_logind_can(bus, "CanHibernate", &ok);
    out->available = ok;

    sd_bus_unref(bus);
    return ok ? GIRI_SYS_OK : GIRI_SYS_ERR_UNAVAILABLE;
#else
    if (!out) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_wifi_enabled(bool enabled, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int rc;
    int bval = enabled ? 1 : 0;

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 3000000ULL);
    rc = sd_bus_set_property(
        bus,
        "org.freedesktop.NetworkManager",
        "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager",
        "WirelessEnabled",
        &err,
        "b",
        bval
    );
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to toggle Wi-Fi radio.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)enabled;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_bluetooth_powered(bool powered, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    sd_bus_message *call_msg = NULL;
    char adapter_path[256] = {0};
    int rc;

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "System D-Bus is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 1500000ULL);
    rc = sd_bus_message_new_method_call(
        bus, &call_msg, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects");
    if (rc >= 0 && call_msg) {
        (void)sd_bus_message_set_auto_start(call_msg, 0);
        rc = sd_bus_call(bus, call_msg, 1500000ULL, &err, &reply);
        sd_bus_message_unref(call_msg);
    } else {
        rc = -1;
    }
    if (rc >= 0 && reply && sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{oa{sa{sv}}}") >= 0) {
        while (adapter_path[0] == '\0' && sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "oa{sa{sv}}") > 0) {
            const char *obj_path = NULL;
            if (sd_bus_message_read(reply, "o", &obj_path) >= 0 &&
                sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{sa{sv}}") >= 0) {
                while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}") > 0) {
                    const char *iface = NULL;
                    if (sd_bus_message_read(reply, "s", &iface) >= 0 && iface &&
                        strcmp(iface, "org.bluez.Adapter1") == 0 && obj_path && obj_path[0] != '\0') {
                        dbus_safe_copy(adapter_path, sizeof(adapter_path), obj_path);
                    }
                    (void)sd_bus_message_skip(reply, "a{sv}");
                    (void)sd_bus_message_exit_container(reply);
                }
                (void)sd_bus_message_exit_container(reply);
            }
            (void)sd_bus_message_exit_container(reply);
        }
        (void)sd_bus_message_exit_container(reply);
    }
    if (reply) sd_bus_message_unref(reply);
    sd_bus_error_free(&err);

    if (adapter_path[0] == '\0') {
        sd_bus_unref(bus);
        set_err_msg(err_buf, err_sz, "No Bluetooth adapter found.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    rc = sd_bus_set_property(
        bus, "org.bluez", adapter_path, "org.bluez.Adapter1", "Powered", &err, "b", powered ? 1 : 0);
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to toggle Bluetooth adapter.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)powered;
    set_err_msg(err_buf, err_sz, "Bluetooth D-Bus support is not built in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_set_airplane_mode(bool enabled, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int rc;
    int net_on = enabled ? 0 : 1;

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 3000000ULL);
    (void)sd_bus_set_property(
        bus,
        "org.freedesktop.NetworkManager",
        "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager",
        "WirelessEnabled",
        &err,
        "b",
        net_on
    );
    sd_bus_error_free(&err);
    rc = sd_bus_call_method(
        bus,
        "org.freedesktop.NetworkManager",
        "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager",
        "Enable",
        &err,
        NULL,
        "b",
        net_on
    );
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to switch Airplane Mode.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)enabled;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_wifi_scan(char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *call = NULL;
    char dev_path[256] = {0};
    int rc;

    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 2000000ULL);
    if (!find_first_wifi_device(bus, dev_path, sizeof(dev_path))) {
        set_err_msg(err_buf, err_sz, "No Wi-Fi hardware adapter detected on this system.");
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    rc = sd_bus_message_new_method_call(
        bus, &call, "org.freedesktop.NetworkManager", dev_path,
        "org.freedesktop.NetworkManager.Device.Wireless", "RequestScan");
    if (rc < 0 || !call) {
        set_err_msg(err_buf, err_sz, "Unable to construct Wi-Fi scan request.");
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_IO;
    }
    rc = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{sv}");
    if (rc >= 0) {
        rc = sd_bus_message_close_container(call);
    }
    if (rc >= 0) {
        rc = sd_bus_call(bus, call, 2000000ULL, &err, NULL);
    }
    sd_bus_message_unref(call);
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Wi-Fi scan request failed.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_list_net_devices(
    giri_sys_net_device_t *out_devs,
    size_t max_devs,
    size_t *out_count
) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    size_t count = 0;

    if (!out_devs || !out_count || max_devs == 0) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    *out_count = 0;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 1000000ULL);
    if (sd_bus_call_method(
            bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
            "org.freedesktop.NetworkManager", "GetDevices", &err, &reply, "") < 0 || !reply) {
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "o") >= 0) {
        const char *dp = NULL;
        while (count < max_devs && sd_bus_message_read(reply, "o", &dp) > 0) {
            sd_bus_error e2 = SD_BUS_ERROR_NULL;
            uint32_t dtype = 0;
            uint32_t dstate = 0;
            char *ifname = NULL;
            sd_bus_message *ac_msg = NULL;
            sd_bus_message *ip_msg = NULL;
            const char *ac_path = NULL;
            const char *ip_path = NULL;
            giri_sys_net_device_t dev;

            memset(&dev, 0, sizeof(dev));
            (void)sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", dp,
                "org.freedesktop.NetworkManager.Device", "DeviceType", &e2, 'u', &dtype);
            sd_bus_error_free(&e2);
            if (dtype != 1U && dtype != 2U) {
                continue;
            }
            dev.type = (dtype == 2U) ? GIRI_NET_WIFI : GIRI_NET_ETHERNET;
            dev.available = true;
            dbus_safe_copy(dev.device_path, sizeof(dev.device_path), dp);

            if (sd_bus_get_property_string(bus, "org.freedesktop.NetworkManager", dp,
                    "org.freedesktop.NetworkManager.Device", "Interface", &e2, &ifname) >= 0 && ifname) {
                dbus_safe_copy(dev.iface, sizeof(dev.iface), ifname);
                free(ifname);
            }
            sd_bus_error_free(&e2);

            (void)sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", dp,
                "org.freedesktop.NetworkManager.Device", "State", &e2, 'u', &dstate);
            sd_bus_error_free(&e2);
            dev.connected = (dstate == 100U);

            if (sd_bus_get_property(bus, "org.freedesktop.NetworkManager", dp,
                    "org.freedesktop.NetworkManager.Device", "ActiveConnection", &e2, &ac_msg, "o") >= 0 && ac_msg) {
                if (sd_bus_message_read(ac_msg, "o", &ac_path) >= 0 && ac_path && strcmp(ac_path, "/") != 0) {
                    char *ac_id = NULL;
                    dbus_safe_copy(dev.active_conn_path, sizeof(dev.active_conn_path), ac_path);
                    sd_bus_error_free(&e2);
                    if (sd_bus_get_property_string(bus, "org.freedesktop.NetworkManager", ac_path,
                            "org.freedesktop.NetworkManager.Connection.Active", "Id", &e2, &ac_id) >= 0 && ac_id) {
                        dbus_safe_copy(dev.active_name, sizeof(dev.active_name), ac_id);
                        free(ac_id);
                    }
                }
                sd_bus_message_unref(ac_msg);
            }
            sd_bus_error_free(&e2);

            if (dev.connected && sd_bus_get_property(bus, "org.freedesktop.NetworkManager", dp,
                    "org.freedesktop.NetworkManager.Device", "Ip4Config", &e2, &ip_msg, "o") >= 0 && ip_msg) {
                if (sd_bus_message_read(ip_msg, "o", &ip_path) >= 0 && ip_path) {
                    (void)query_ip4_from_config(bus, ip_path, dev.ip_addr, sizeof(dev.ip_addr));
                }
                sd_bus_message_unref(ip_msg);
            }
            sd_bus_error_free(&e2);

            out_devs[count++] = dev;
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    *out_count = count;
    return GIRI_SYS_OK;
#else
    (void)out_devs;
    (void)max_devs;
    if (out_count) {
        *out_count = 0;
    }
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_list_saved_connections(
    giri_sys_saved_conn_t *out_conns,
    size_t max_conns,
    size_t *out_count
) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    size_t count = 0;

    if (!out_conns || !out_count || max_conns == 0) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    *out_count = 0;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 1000000ULL);
    if (sd_bus_call_method(
            bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager/Settings",
            "org.freedesktop.NetworkManager.Settings", "ListConnections", &err, &reply, "") < 0 || !reply) {
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "o") >= 0) {
        const char *cp = NULL;
        while (count < max_conns && sd_bus_message_read(reply, "o", &cp) > 0) {
            sd_bus_error e2 = SD_BUS_ERROR_NULL;
            sd_bus_message *smsg = NULL;
            giri_sys_saved_conn_t sc;
            memset(&sc, 0, sizeof(sc));
            dbus_safe_copy(sc.conn_path, sizeof(sc.conn_path), cp);

            if (sd_bus_call_method(bus, "org.freedesktop.NetworkManager", cp,
                    "org.freedesktop.NetworkManager.Settings.Connection", "GetSettings",
                    &e2, &smsg, "") >= 0 && smsg) {
                if (sd_bus_message_enter_container(smsg, SD_BUS_TYPE_ARRAY, "{sa{sv}}") >= 0) {
                    while (sd_bus_message_enter_container(smsg, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}") > 0) {
                        const char *sec = NULL;
                        if (sd_bus_message_read(smsg, "s", &sec) >= 0 && sec && strcmp(sec, "connection") == 0) {
                            if (sd_bus_message_enter_container(smsg, SD_BUS_TYPE_ARRAY, "{sv}") >= 0) {
                                while (sd_bus_message_enter_container(smsg, SD_BUS_TYPE_DICT_ENTRY, "sv") > 0) {
                                    const char *k = NULL;
                                    if (sd_bus_message_read(smsg, "s", &k) >= 0 && k) {
                                        if (strcmp(k, "id") == 0 || strcmp(k, "uuid") == 0 || strcmp(k, "type") == 0) {
                                            const char *val = NULL;
                                            if (sd_bus_message_enter_container(smsg, SD_BUS_TYPE_VARIANT, "s") >= 0) {
                                                if (sd_bus_message_read(smsg, "s", &val) >= 0 && val) {
                                                    if (strcmp(k, "id") == 0) {
                                                        dbus_safe_copy(sc.name, sizeof(sc.name), val);
                                                    } else if (strcmp(k, "uuid") == 0) {
                                                        dbus_safe_copy(sc.uuid, sizeof(sc.uuid), val);
                                                    } else {
                                                        dbus_safe_copy(sc.type, sizeof(sc.type), val);
                                                    }
                                                }
                                                sd_bus_message_exit_container(smsg);
                                            }
                                        } else {
                                            sd_bus_message_skip(smsg, "v");
                                        }
                                    } else {
                                        sd_bus_message_skip(smsg, "v");
                                    }
                                    sd_bus_message_exit_container(smsg);
                                }
                                sd_bus_message_exit_container(smsg);
                            }
                        } else {
                            sd_bus_message_skip(smsg, "a{sv}");
                        }
                        sd_bus_message_exit_container(smsg);
                    }
                    sd_bus_message_exit_container(smsg);
                }
                sd_bus_message_unref(smsg);
            }
            sd_bus_error_free(&e2);
            if (sc.name[0] != '\0' && strcmp(sc.type, "loopback") != 0) {
                out_conns[count++] = sc;
            }
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    *out_count = count;
    return GIRI_SYS_OK;
#else
    (void)out_conns;
    (void)max_conns;
    if (out_count) {
        *out_count = 0;
    }
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_list_wifi_aps(
    giri_sys_wifi_ap_t *out_aps,
    size_t max_aps,
    size_t *out_count
) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *ap_reply = NULL;
    sd_bus_message *act_msg = NULL;
    char dev_path[256] = {0};
    char active_ap[256] = {0};
    giri_sys_saved_conn_t saved[32];
    size_t saved_count = 0;
    size_t count = 0;

    if (!out_aps || !out_count || max_aps == 0) {
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    *out_count = 0;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 1000000ULL);
    if (!find_first_wifi_device(bus, dev_path, sizeof(dev_path))) {
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)giri_sys_list_saved_connections(saved, 32U, &saved_count);

    if (sd_bus_get_property(bus, "org.freedesktop.NetworkManager", dev_path,
            "org.freedesktop.NetworkManager.Device.Wireless", "ActiveAccessPoint",
            &err, &act_msg, "o") >= 0 && act_msg) {
        const char *ap = NULL;
        if (sd_bus_message_read(act_msg, "o", &ap) >= 0 && ap) {
            dbus_safe_copy(active_ap, sizeof(active_ap), ap);
        }
        sd_bus_message_unref(act_msg);
    }
    sd_bus_error_free(&err);

    if (sd_bus_call_method(bus, "org.freedesktop.NetworkManager", dev_path,
            "org.freedesktop.NetworkManager.Device.Wireless", "GetAccessPoints",
            &err, &ap_reply, "") < 0 || !ap_reply) {
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_IO;
    }
    if (sd_bus_message_enter_container(ap_reply, SD_BUS_TYPE_ARRAY, "o") >= 0) {
        const char *ap_path = NULL;
        while (sd_bus_message_read(ap_reply, "o", &ap_path) > 0) {
            char ssid[128] = {0};
            uint8_t strength = 0;
            uint32_t flags = 0;
            uint32_t wpa_flags = 0;
            uint32_t rsn_flags = 0;
            sd_bus_error e2 = SD_BUS_ERROR_NULL;
            size_t dup_idx = max_aps;
            size_t j;

            if (!read_ssid_prop(bus, ap_path, ssid, sizeof(ssid)) || ssid[0] == '\0') {
                continue;
            }
            (void)sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", ap_path,
                "org.freedesktop.NetworkManager.AccessPoint", "Strength", &e2, 'y', &strength);
            sd_bus_error_free(&e2);
            (void)sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", ap_path,
                "org.freedesktop.NetworkManager.AccessPoint", "Flags", &e2, 'u', &flags);
            sd_bus_error_free(&e2);
            (void)sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", ap_path,
                "org.freedesktop.NetworkManager.AccessPoint", "WpaFlags", &e2, 'u', &wpa_flags);
            sd_bus_error_free(&e2);
            (void)sd_bus_get_property_trivial(bus, "org.freedesktop.NetworkManager", ap_path,
                "org.freedesktop.NetworkManager.AccessPoint", "RsnFlags", &e2, 'u', &rsn_flags);
            sd_bus_error_free(&e2);

            for (j = 0; j < count; ++j) {
                if (strcmp(out_aps[j].ssid, ssid) == 0) {
                    dup_idx = j;
                    break;
                }
            }
            if (dup_idx < max_aps) {
                if ((int32_t)strength > out_aps[dup_idx].signal_pct ||
                    (active_ap[0] != '\0' && strcmp(ap_path, active_ap) == 0)) {
                    out_aps[dup_idx].signal_pct = (int32_t)strength;
                    dbus_safe_copy(out_aps[dup_idx].ap_path, sizeof(out_aps[dup_idx].ap_path), ap_path);
                    if (active_ap[0] != '\0' && strcmp(ap_path, active_ap) == 0) {
                        out_aps[dup_idx].active = true;
                    }
                }
                continue;
            }
            if (count >= max_aps) {
                continue;
            }
            memset(&out_aps[count], 0, sizeof(out_aps[count]));
            dbus_safe_copy(out_aps[count].ssid, sizeof(out_aps[count].ssid), ssid);
            dbus_safe_copy(out_aps[count].ap_path, sizeof(out_aps[count].ap_path), ap_path);
            dbus_safe_copy(out_aps[count].device_path, sizeof(out_aps[count].device_path), dev_path);
            out_aps[count].signal_pct = (int32_t)strength;
            out_aps[count].secured = ((flags & 1U) != 0U) || (wpa_flags != 0U) || (rsn_flags != 0U);
            out_aps[count].active = (active_ap[0] != '\0' && strcmp(ap_path, active_ap) == 0);
            for (j = 0; j < saved_count; ++j) {
                if (strcmp(saved[j].name, ssid) == 0 &&
                    (strstr(saved[j].type, "wireless") != NULL || strstr(saved[j].type, "wifi") != NULL)) {
                    out_aps[count].saved = true;
                    dbus_safe_copy(out_aps[count].saved_conn_path,
                                   sizeof(out_aps[count].saved_conn_path), saved[j].conn_path);
                    break;
                }
            }
            ++count;
        }
        sd_bus_message_exit_container(ap_reply);
    }
    sd_bus_message_unref(ap_reply);
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    *out_count = count;
    return GIRI_SYS_OK;
#else
    (void)out_aps;
    (void)max_aps;
    if (out_count) {
        *out_count = 0;
    }
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_wifi_connect(
    const char *ssid,
    const char *psk_or_null,
    char *err_buf,
    size_t err_sz
) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *call = NULL;
    sd_bus_message *reply = NULL;
    char dev_path[256] = {0};
    int rc;

    if (!ssid || ssid[0] == '\0') {
        set_err_msg(err_buf, err_sz, "Network name (SSID) cannot be empty.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 12000000ULL);
    if (!find_first_wifi_device(bus, dev_path, sizeof(dev_path))) {
        set_err_msg(err_buf, err_sz, "No Wi-Fi hardware adapter detected on this system.");
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_UNAVAILABLE;
    }

    rc = sd_bus_message_new_method_call(
        bus, &call, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager", "AddAndActivateConnection");
    if (rc < 0 || !call) {
        set_err_msg(err_buf, err_sz, "Failed to prepare Wi-Fi connection request.");
        sd_bus_unref(bus);
        return GIRI_SYS_ERR_IO;
    }

    rc = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{sa{sv}}");
    /* connection section */
    if (rc >= 0) {
        rc = sd_bus_message_open_container(call, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}");
        if (rc >= 0) rc = sd_bus_message_append(call, "s", "connection");
        if (rc >= 0) rc = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{sv}");
        if (rc >= 0) rc = sd_bus_message_append(call, "{sv}", "id", "s", ssid);
        if (rc >= 0) rc = sd_bus_message_append(call, "{sv}", "type", "s", "802-11-wireless");
        if (rc >= 0) rc = sd_bus_message_close_container(call);
        if (rc >= 0) rc = sd_bus_message_close_container(call);
    }
    /* 802-11-wireless section */
    if (rc >= 0) {
        rc = sd_bus_message_open_container(call, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}");
        if (rc >= 0) rc = sd_bus_message_append(call, "s", "802-11-wireless");
        if (rc >= 0) rc = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{sv}");
        if (rc >= 0) {
            rc = sd_bus_message_open_container(call, SD_BUS_TYPE_DICT_ENTRY, "sv");
            if (rc >= 0) rc = sd_bus_message_append(call, "s", "ssid");
            if (rc >= 0) rc = sd_bus_message_open_container(call, SD_BUS_TYPE_VARIANT, "ay");
            if (rc >= 0) rc = sd_bus_message_append_array(call, 'y', ssid, strlen(ssid));
            if (rc >= 0) rc = sd_bus_message_close_container(call);
            if (rc >= 0) rc = sd_bus_message_close_container(call);
        }
        if (rc >= 0) rc = sd_bus_message_append(call, "{sv}", "mode", "s", "infrastructure");
        if (rc >= 0) rc = sd_bus_message_close_container(call);
        if (rc >= 0) rc = sd_bus_message_close_container(call);
    }
    /* optional 802-11-wireless-security section (PSK passed strictly over system D-Bus, never argv/logs) */
    if (rc >= 0 && psk_or_null && psk_or_null[0] != '\0') {
        rc = sd_bus_message_open_container(call, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}");
        if (rc >= 0) rc = sd_bus_message_append(call, "s", "802-11-wireless-security");
        if (rc >= 0) rc = sd_bus_message_open_container(call, SD_BUS_TYPE_ARRAY, "{sv}");
        if (rc >= 0) rc = sd_bus_message_append(call, "{sv}", "key-mgmt", "s", "wpa-psk");
        if (rc >= 0) rc = sd_bus_message_append(call, "{sv}", "psk", "s", psk_or_null);
        if (rc >= 0) rc = sd_bus_message_close_container(call);
        if (rc >= 0) rc = sd_bus_message_close_container(call);
    }
    if (rc >= 0) rc = sd_bus_message_close_container(call);
    if (rc >= 0) rc = sd_bus_message_append(call, "oo", dev_path, "/");

    if (rc >= 0) {
        rc = sd_bus_call(bus, call, 12000000ULL, &err, &reply);
    }
    sd_bus_message_unref(call);
    if (reply) {
        sd_bus_message_unref(reply);
    }
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to connect to Wi-Fi network.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)ssid;
    (void)psk_or_null;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_net_disconnect(const char *device_or_conn_path, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int rc;

    if (!device_or_conn_path || device_or_conn_path[0] == '\0') {
        set_err_msg(err_buf, err_sz, "Missing network device or connection path.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 5000000ULL);
    if (strstr(device_or_conn_path, "/ActiveConnection/") != NULL) {
        rc = sd_bus_call_method(bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
            "org.freedesktop.NetworkManager", "DeactivateConnection", &err, NULL, "o", device_or_conn_path);
    } else {
        rc = sd_bus_call_method(bus, "org.freedesktop.NetworkManager", device_or_conn_path,
            "org.freedesktop.NetworkManager.Device", "Disconnect", &err, NULL, "");
    }
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Disconnect failed.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)device_or_conn_path;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_net_activate_connection(
    const char *conn_path,
    const char *device_path,
    char *err_buf,
    size_t err_sz
) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    const char *dev = (device_path && device_path[0] != '\0') ? device_path : "/";
    int rc;

    if (!conn_path || conn_path[0] == '\0') {
        set_err_msg(err_buf, err_sz, "Missing saved connection path.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 10000000ULL);
    rc = sd_bus_call_method(bus, "org.freedesktop.NetworkManager", "/org/freedesktop/NetworkManager",
        "org.freedesktop.NetworkManager", "ActivateConnection", &err, &reply, "ooo", conn_path, dev, "/");
    if (reply) {
        sd_bus_message_unref(reply);
    }
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to activate connection.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)conn_path;
    (void)device_path;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_delete_connection(const char *conn_path, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int rc;

    if (!conn_path || conn_path[0] == '\0') {
        set_err_msg(err_buf, err_sz, "Missing connection path.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "NetworkManager D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 5000000ULL);
    rc = sd_bus_call_method(bus, "org.freedesktop.NetworkManager", conn_path,
        "org.freedesktop.NetworkManager.Settings.Connection", "Delete", &err, NULL, "");
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to forget saved network.");
        sd_bus_error_free(&err);
        sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)conn_path;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_list_bt_devices(
    giri_sys_bt_device_t *out_devs, size_t max_devs, size_t *out_count) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    if (!out_devs || !out_count || max_devs == 0U) return GIRI_SYS_ERR_INVALID_ARG;
    *out_count = 0U;
    if (sd_bus_open_system(&bus) < 0 || !bus) return GIRI_SYS_ERR_UNAVAILABLE;
    (void)sd_bus_set_method_call_timeout(bus, 1500000ULL);
    if (sd_bus_call_method(bus, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager",
            "GetManagedObjects", &err, &reply, "") < 0 || !reply) {
        sd_bus_error_free(&err); sd_bus_unref(bus); return GIRI_SYS_ERR_UNAVAILABLE;
    }
    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{oa{sa{sv}}}") >= 0) {
        while (*out_count < max_devs && sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "oa{sa{sv}}") > 0) {
            const char *obj = NULL;
            (void)sd_bus_message_read(reply, "o", &obj);
            bool is_dev = false;
            giri_sys_bt_device_t dev;
            memset(&dev, 0, sizeof(dev));
            if (obj) dbus_safe_copy(dev.obj_path, sizeof(dev.obj_path), obj);
            if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{sa{sv}}") >= 0) {
                while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}") > 0) {
                    const char *iface = NULL;
                    (void)sd_bus_message_read(reply, "s", &iface);
                    if (iface && strcmp(iface, "org.bluez.Device1") == 0) {
                        is_dev = true;
                        if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{sv}") >= 0) {
                            while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sv") > 0) {
                                const char *key = NULL;
                                (void)sd_bus_message_read(reply, "s", &key);
                                if (key && strcmp(key, "Address") == 0) {
                                    const char *v = NULL;
                                    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_VARIANT, "s") >= 0) {
                                        if (sd_bus_message_read(reply, "s", &v) > 0 && v) dbus_safe_copy(dev.address, sizeof(dev.address), v);
                                        sd_bus_message_exit_container(reply);
                                    } else (void)sd_bus_message_skip(reply, "v");
                                } else if (key && strcmp(key, "Name") == 0) {
                                    const char *v = NULL;
                                    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_VARIANT, "s") >= 0) {
                                        if (sd_bus_message_read(reply, "s", &v) > 0 && v) dbus_safe_copy(dev.name, sizeof(dev.name), v);
                                        sd_bus_message_exit_container(reply);
                                    } else (void)sd_bus_message_skip(reply, "v");
                                } else if (key && (strcmp(key, "Paired") == 0 || strcmp(key, "Trusted") == 0 || strcmp(key, "Connected") == 0)) {
                                    int b = 0;
                                    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_VARIANT, "b") >= 0) {
                                        if (sd_bus_message_read(reply, "b", &b) > 0) {
                                            if (strcmp(key, "Paired") == 0) dev.paired = (b != 0);
                                            else if (strcmp(key, "Trusted") == 0) dev.trusted = (b != 0);
                                            else dev.connected = (b != 0);
                                        }
                                        sd_bus_message_exit_container(reply);
                                    } else (void)sd_bus_message_skip(reply, "v");
                                } else {
                                    (void)sd_bus_message_skip(reply, "v");
                                }
                                sd_bus_message_exit_container(reply);
                            }
                            sd_bus_message_exit_container(reply);
                        }
                    } else {
                        (void)sd_bus_message_skip(reply, "a{sv}");
                    }
                    sd_bus_message_exit_container(reply);
                }
                sd_bus_message_exit_container(reply);
            }
            if (is_dev && dev.address[0] != '\0') {
                if (dev.name[0] == '\0') dbus_safe_copy(dev.name, sizeof(dev.name), dev.address);
                out_devs[(*out_count)++] = dev;
            }
            sd_bus_message_exit_container(reply);
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)out_devs; (void)max_devs;
    if (out_count) *out_count = 0U;
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

static bool find_first_bt_adapter(sd_bus *bus, char *out_path, size_t out_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus_error err = SD_BUS_ERROR_NULL;
    sd_bus_message *reply = NULL;
    bool found = false;
    out_path[0] = '\0';
    if (sd_bus_call_method(bus, "org.bluez", "/", "org.freedesktop.DBus.ObjectManager",
            "GetManagedObjects", &err, &reply, "") < 0 || !reply) {
        sd_bus_error_free(&err);
        return false;
    }
    if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{oa{sa{sv}}}") >= 0) {
        while (!found && sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "oa{sa{sv}}") > 0) {
            const char *obj = NULL;
            (void)sd_bus_message_read(reply, "o", &obj);
            if (sd_bus_message_enter_container(reply, SD_BUS_TYPE_ARRAY, "{sa{sv}}") >= 0) {
                while (sd_bus_message_enter_container(reply, SD_BUS_TYPE_DICT_ENTRY, "sa{sv}") > 0) {
                    const char *iface = NULL;
                    (void)sd_bus_message_read(reply, "s", &iface);
                    if (iface && strcmp(iface, "org.bluez.Adapter1") == 0 && obj) {
                        dbus_safe_copy(out_path, out_sz, obj);
                        found = true;
                    }
                    (void)sd_bus_message_skip(reply, "a{sv}");
                    sd_bus_message_exit_container(reply);
                }
                sd_bus_message_exit_container(reply);
            }
            sd_bus_message_exit_container(reply);
        }
        sd_bus_message_exit_container(reply);
    }
    sd_bus_message_unref(reply);
    sd_bus_error_free(&err);
    return found;
#else
    (void)bus; (void)out_path; (void)out_sz;
    return false;
#endif
}

giri_sys_status_t giri_sys_set_bt_powered(bool powered, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    char adapter[256] = {0};
    int rc;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "BlueZ D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 3000000ULL);
    if (!find_first_bt_adapter(bus, adapter, sizeof(adapter))) {
        sd_bus_unref(bus);
        set_err_msg(err_buf, err_sz, "No Bluetooth adapter found.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    rc = sd_bus_set_property(bus, "org.bluez", adapter, "org.bluez.Adapter1", "Powered", &err, "b", powered ? 1 : 0);
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Failed to toggle Bluetooth power.");
        sd_bus_error_free(&err); sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err); sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)powered;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_bt_start_scan(bool enable, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    char adapter[256] = {0};
    int rc;
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "BlueZ D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 3000000ULL);
    if (!find_first_bt_adapter(bus, adapter, sizeof(adapter))) {
        sd_bus_unref(bus);
        set_err_msg(err_buf, err_sz, "No Bluetooth adapter found.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    rc = sd_bus_call_method(bus, "org.bluez", adapter, "org.bluez.Adapter1",
        enable ? "StartDiscovery" : "StopDiscovery", &err, NULL, "");
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Bluetooth discovery call failed.");
        sd_bus_error_free(&err); sd_bus_unref(bus);
        return GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err); sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)enable;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_bt_device_action(
    const char *obj_path, const char *action, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    int rc = -EINVAL;
    if (!obj_path || obj_path[0] == '\0' || !action || action[0] == '\0') {
        set_err_msg(err_buf, err_sz, "Missing Bluetooth device or action.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "BlueZ D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 8000000ULL);
    if (strcmp(action, "pair") == 0 || strcmp(action, "connect") == 0 || strcmp(action, "disconnect") == 0) {
        const char *method = (strcmp(action, "pair") == 0) ? "Pair"
            : (strcmp(action, "connect") == 0 ? "Connect" : "Disconnect");
        rc = sd_bus_call_method(bus, "org.bluez", obj_path, "org.bluez.Device1", method, &err, NULL, "");
    } else if (strcmp(action, "trust") == 0) {
        rc = sd_bus_set_property(bus, "org.bluez", obj_path, "org.bluez.Device1", "Trusted", &err, "b", 1);
    } else if (strcmp(action, "remove") == 0) {
        char adapter[256] = {0};
        if (find_first_bt_adapter(bus, adapter, sizeof(adapter))) {
            rc = sd_bus_call_method(bus, "org.bluez", adapter, "org.bluez.Adapter1", "RemoveDevice", &err, NULL, "o", obj_path);
        }
    } else {
        sd_bus_unref(bus);
        set_err_msg(err_buf, err_sz, "Unsupported Bluetooth action.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Bluetooth action failed.");
        sd_bus_error_free(&err); sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err); sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)obj_path; (void)action;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}

giri_sys_status_t giri_sys_power_action(const char *action, char *err_buf, size_t err_sz) {
#ifdef GIRI_HAVE_SDBUS
    sd_bus *bus = NULL;
    sd_bus_error err = SD_BUS_ERROR_NULL;
    const char *method = NULL;
    int rc;
    if (!action) return GIRI_SYS_ERR_INVALID_ARG;
    if (strcmp(action, "suspend") == 0) method = "Suspend";
    else if (strcmp(action, "hibernate") == 0) method = "Hibernate";
    else if (strcmp(action, "reboot") == 0) method = "Reboot";
    else if (strcmp(action, "poweroff") == 0) method = "PowerOff";
    else {
        set_err_msg(err_buf, err_sz, "Unsupported power action.");
        return GIRI_SYS_ERR_INVALID_ARG;
    }
    if (sd_bus_open_system(&bus) < 0 || !bus) {
        set_err_msg(err_buf, err_sz, "systemd-logind D-Bus service is unavailable.");
        return GIRI_SYS_ERR_UNAVAILABLE;
    }
    (void)sd_bus_set_method_call_timeout(bus, 4000000ULL);
    rc = sd_bus_call_method(bus, "org.freedesktop.login1", "/org/freedesktop/login1",
        "org.freedesktop.login1.Manager", method, &err, NULL, "b", 1);
    if (rc < 0) {
        set_err_msg(err_buf, err_sz, err.message ? err.message : "Power action rejected by logind.");
        sd_bus_error_free(&err); sd_bus_unref(bus);
        return (rc == -EACCES || rc == -EPERM) ? GIRI_SYS_ERR_PERMISSION : GIRI_SYS_ERR_IO;
    }
    sd_bus_error_free(&err); sd_bus_unref(bus);
    return GIRI_SYS_OK;
#else
    (void)action;
    set_err_msg(err_buf, err_sz, "System D-Bus support is not compiled in.");
    return GIRI_SYS_ERR_UNAVAILABLE;
#endif
}
