// Seed generator for fuzz_dbus_message (not part of the build; output committed under
// mayhem/fuzz_dbus_message/testsuite). Writes marshalled D-Bus messages shaped like BlueZ traffic.
#include <dbus/dbus.h>
#include <cstdio>
#include <string>

static void save(const char* dir, const char* name, DBusMessage* m) {
    char* buf; int len;
    dbus_message_set_serial(m, 1);
    dbus_message_marshal(m, &buf, &len);
    std::string p = std::string(dir) + "/" + name;
    FILE* f = fopen(p.c_str(), "wb"); fwrite(buf, 1, len, f); fclose(f);
    dbus_free(buf); dbus_message_unref(m);
}
static void variant_bool(DBusMessageIter* it, dbus_bool_t v) {
    DBusMessageIter var; dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "b", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_BOOLEAN, &v); dbus_message_iter_close_container(it, &var);
}
// fuzz_bluez_proxy records: [u16 LE length][marshalled message]
static std::string g_records;
static void rec(DBusMessage* m) {
    char* buf; int len;
    dbus_message_set_serial(m, 1);
    dbus_message_marshal(m, &buf, &len);
    g_records.push_back(len & 0xFF); g_records.push_back((len >> 8) & 0xFF);
    g_records.append(buf, len);
    dbus_free(buf); dbus_message_unref(m);
}
static void prop_str(DBusMessageIter* props, const char* k, const char* v, int type = DBUS_TYPE_STRING) {
    DBusMessageIter pe, var; char sig[2] = {(char)type, 0};
    dbus_message_iter_open_container(props, DBUS_TYPE_DICT_ENTRY, nullptr, &pe);
    dbus_message_iter_append_basic(&pe, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(&pe, DBUS_TYPE_VARIANT, sig, &var);
    dbus_message_iter_append_basic(&var, type, &v);
    dbus_message_iter_close_container(&pe, &var); dbus_message_iter_close_container(props, &pe);
}
static void prop_bool(DBusMessageIter* props, const char* k, dbus_bool_t v) {
    DBusMessageIter pe;
    dbus_message_iter_open_container(props, DBUS_TYPE_DICT_ENTRY, nullptr, &pe);
    dbus_message_iter_append_basic(&pe, DBUS_TYPE_STRING, &k); variant_bool(&pe, v);
    dbus_message_iter_close_container(props, &pe);
}
static void prop_i16(DBusMessageIter* props, const char* k, dbus_int16_t v) {
    DBusMessageIter pe, var;
    dbus_message_iter_open_container(props, DBUS_TYPE_DICT_ENTRY, nullptr, &pe);
    dbus_message_iter_append_basic(&pe, DBUS_TYPE_STRING, &k);
    dbus_message_iter_open_container(&pe, DBUS_TYPE_VARIANT, "n", &var);
    dbus_message_iter_append_basic(&var, DBUS_TYPE_INT16, &v);
    dbus_message_iter_close_container(&pe, &var); dbus_message_iter_close_container(props, &pe);
}
// InterfacesAdded(path, {iface: props}) with props filled by `fill`.
template <typename F> static DBusMessage* added(const char* path, const char* iface, F fill) {
    DBusMessage* m = dbus_message_new_signal("/", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded");
    DBusMessageIter it, ifs, ife, props;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_OBJECT_PATH, &path);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifs);
    dbus_message_iter_open_container(&ifs, DBUS_TYPE_DICT_ENTRY, nullptr, &ife);
    dbus_message_iter_append_basic(&ife, DBUS_TYPE_STRING, &iface);
    dbus_message_iter_open_container(&ife, DBUS_TYPE_ARRAY, "{sv}", &props);
    fill(&props);
    dbus_message_iter_close_container(&ife, &props); dbus_message_iter_close_container(&ifs, &ife);
    dbus_message_iter_close_container(&it, &ifs);
    return m;
}
template <typename F> static DBusMessage* changed(const char* path, const char* iface, F fill) {
    DBusMessage* m = dbus_message_new_signal(path, "org.freedesktop.DBus.Properties", "PropertiesChanged");
    DBusMessageIter it, props, arr;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &iface);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &props);
    fill(&props);
    dbus_message_iter_close_container(&it, &props);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &arr);
    dbus_message_iter_close_container(&it, &arr);
    return m;
}
static void proxy_seeds(const char* dir) {
    const char* hci = "/org/bluez/hci0";
    const char* dev = "/org/bluez/hci0/dev_11_22_33_44_55_66";
    const char* svc = "/org/bluez/hci0/dev_11_22_33_44_55_66/service0001";
    const char* chr = "/org/bluez/hci0/dev_11_22_33_44_55_66/service0001/char0002";
    rec(added(hci, "org.bluez.Adapter1", [](DBusMessageIter* p) {
        prop_str(p, "Address", "C0:FF:EE:12:34:56"); prop_bool(p, "Powered", TRUE); prop_bool(p, "Discovering", FALSE); }));
    rec(added(dev, "org.bluez.Device1", [](DBusMessageIter* p) {
        prop_str(p, "Address", "11:22:33:44:55:66"); prop_str(p, "Name", "Sensor"); prop_str(p, "Alias", "Sensor");
        prop_i16(p, "RSSI", -42); prop_bool(p, "Connected", FALSE); prop_bool(p, "Paired", FALSE); }));
    rec(changed(dev, "org.bluez.Device1", [](DBusMessageIter* p) { prop_bool(p, "Connected", TRUE); prop_i16(p, "RSSI", -30); }));
    rec(added(svc, "org.bluez.GattService1", [](DBusMessageIter* p) {
        prop_str(p, "UUID", "0000180d-0000-1000-8000-00805f9b34fb"); prop_bool(p, "Primary", TRUE); }));
    rec(added(chr, "org.bluez.GattCharacteristic1", [](DBusMessageIter* p) {
        prop_str(p, "UUID", "00002a37-0000-1000-8000-00805f9b34fb"); }));
    rec(changed(dev, "org.bluez.Device1", [](DBusMessageIter* p) { prop_bool(p, "ServicesResolved", TRUE); }));
    std::string p = std::string(dir) + "/../proxy_tree";
    FILE* f = fopen(p.c_str(), "wb"); fwrite(g_records.data(), 1, g_records.size(), f); fclose(f);
}

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : ".";
    proxy_seeds(dir);
    // PropertiesChanged: s a{sv} as
    {
        DBusMessage* m = dbus_message_new_signal("/org/bluez/hci0/dev_11_22_33_44_55_66", "org.freedesktop.DBus.Properties", "PropertiesChanged");
        DBusMessageIter it, dict, entry, var, arr;
        dbus_message_iter_init_append(m, &it);
        const char* iface = "org.bluez.Device1"; dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
        const char* k1 = "Connected"; dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k1); variant_bool(&entry, TRUE); dbus_message_iter_close_container(&dict, &entry);
        const char* k2 = "RSSI"; dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k2);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "n", &var); dbus_int16_t r = -50;
        dbus_message_iter_append_basic(&var, DBUS_TYPE_INT16, &r); dbus_message_iter_close_container(&entry, &var);
        dbus_message_iter_close_container(&dict, &entry);
        const char* k3 = "ManufacturerData"; dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
        dbus_message_iter_append_basic(&entry, DBUS_TYPE_STRING, &k3);
        dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, "a{qv}", &var);
        DBusMessageIter md, mde, mdv, bytes;
        dbus_message_iter_open_container(&var, DBUS_TYPE_ARRAY, "{qv}", &md);
        dbus_message_iter_open_container(&md, DBUS_TYPE_DICT_ENTRY, nullptr, &mde);
        dbus_uint16_t cid = 0x4C; dbus_message_iter_append_basic(&mde, DBUS_TYPE_UINT16, &cid);
        dbus_message_iter_open_container(&mde, DBUS_TYPE_VARIANT, "ay", &mdv);
        dbus_message_iter_open_container(&mdv, DBUS_TYPE_ARRAY, "y", &bytes);
        unsigned char bb[4] = {1, 2, 3, 4}; const unsigned char* pb = bb;
        dbus_message_iter_append_fixed_array(&bytes, DBUS_TYPE_BYTE, &pb, 4);
        dbus_message_iter_close_container(&mdv, &bytes); dbus_message_iter_close_container(&mde, &mdv);
        dbus_message_iter_close_container(&md, &mde); dbus_message_iter_close_container(&var, &md);
        dbus_message_iter_close_container(&entry, &var); dbus_message_iter_close_container(&dict, &entry);
        dbus_message_iter_close_container(&it, &dict);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &arr);
        const char* inv = "Name"; dbus_message_iter_append_basic(&arr, DBUS_TYPE_STRING, &inv);
        dbus_message_iter_close_container(&it, &arr);
        save(dir, "properties_changed", m);
    }
    // InterfacesAdded: o a{sa{sv}}
    {
        DBusMessage* m = dbus_message_new_signal("/", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded");
        DBusMessageIter it, ifs, ife, props, pe, var;
        dbus_message_iter_init_append(m, &it);
        const char* path = "/org/bluez/hci0/dev_AA"; dbus_message_iter_append_basic(&it, DBUS_TYPE_OBJECT_PATH, &path);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sa{sv}}", &ifs);
        dbus_message_iter_open_container(&ifs, DBUS_TYPE_DICT_ENTRY, nullptr, &ife);
        const char* iface = "org.bluez.Device1"; dbus_message_iter_append_basic(&ife, DBUS_TYPE_STRING, &iface);
        dbus_message_iter_open_container(&ife, DBUS_TYPE_ARRAY, "{sv}", &props);
        dbus_message_iter_open_container(&props, DBUS_TYPE_DICT_ENTRY, nullptr, &pe);
        const char* k = "Address"; dbus_message_iter_append_basic(&pe, DBUS_TYPE_STRING, &k);
        dbus_message_iter_open_container(&pe, DBUS_TYPE_VARIANT, "s", &var);
        const char* v = "AA:BB:CC:DD:EE:FF"; dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &v);
        dbus_message_iter_close_container(&pe, &var); dbus_message_iter_close_container(&props, &pe);
        dbus_message_iter_open_container(&props, DBUS_TYPE_DICT_ENTRY, nullptr, &pe);
        const char* k2 = "Paired"; dbus_message_iter_append_basic(&pe, DBUS_TYPE_STRING, &k2); variant_bool(&pe, FALSE);
        dbus_message_iter_close_container(&props, &pe);
        dbus_message_iter_close_container(&ife, &props); dbus_message_iter_close_container(&ifs, &ife);
        dbus_message_iter_close_container(&it, &ifs);
        save(dir, "interfaces_added", m);
    }
    // Method return with basic types: b y n q i u x t d s o g
    {
        DBusMessage* call = dbus_message_new_method_call("org.bluez", "/org/bluez", "org.bluez.Fuzz", "Get");
        dbus_message_set_serial(call, 5);
        DBusMessage* m = dbus_message_new_method_return(call); dbus_message_unref(call);
        dbus_message_set_destination(m, ":1.5");
        dbus_bool_t b = TRUE; unsigned char y = 7; dbus_int16_t n = -2; dbus_uint16_t q = 3; dbus_int32_t i = -4; dbus_uint32_t u = 5;
        dbus_int64_t x = -6; dbus_uint64_t t = 7; double d = 1.5; const char* s = "hi"; const char* o = "/a/b"; const char* g = "a{sv}";
        dbus_message_append_args(m, DBUS_TYPE_BOOLEAN, &b, DBUS_TYPE_BYTE, &y, DBUS_TYPE_INT16, &n, DBUS_TYPE_UINT16, &q,
                                 DBUS_TYPE_INT32, &i, DBUS_TYPE_UINT32, &u, DBUS_TYPE_INT64, &x, DBUS_TYPE_UINT64, &t,
                                 DBUS_TYPE_DOUBLE, &d, DBUS_TYPE_STRING, &s, DBUS_TYPE_OBJECT_PATH, &o, DBUS_TYPE_SIGNATURE, &g,
                                 DBUS_TYPE_INVALID);
        save(dir, "basic_types", m);
    }
    // Method call with array of variants and struct-less arrays
    {
        DBusMessage* m = dbus_message_new_method_call("org.bluez", "/org/bluez/hci0", "org.bluez.Adapter1", "SetDiscoveryFilter");
        DBusMessageIter it, arr, var;
        dbus_message_iter_init_append(m, &it);
        dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "v", &arr);
        variant_bool(&arr, TRUE);
        dbus_message_iter_open_container(&arr, DBUS_TYPE_VARIANT, "s", &var);
        const char* s = "le"; dbus_message_iter_append_basic(&var, DBUS_TYPE_STRING, &s);
        dbus_message_iter_close_container(&arr, &var);
        dbus_message_iter_close_container(&it, &arr);
        const char* strs[] = {"a", "b"}; const char** ps = strs;
        dbus_message_append_args(m, DBUS_TYPE_ARRAY, DBUS_TYPE_STRING, &ps, 2, DBUS_TYPE_INVALID);
        save(dir, "array_variants", m);
    }
    return 0;
}
