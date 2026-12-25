#include "girisys/girisys.h"
#include "giri_bounded_copy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef GIRI_HAVE_SDBUS
#  include <arpa/inet.h>
#  include <ifaddrs.h>
#  include <net/if.h>
#  include <systemd/sd-bus.h>

static void dbus_safe_copy(char *dst, size_t dst_sz, const char *src) {
    giri_bounded_copy(dst, dst_sz, src);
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
    find_primary_ipv4(out->ip_addr, sizeof(out->ip_addr));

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
