// Seed generator for fuzz_dongl_serial (not part of the build; its output is committed under
// mayhem/fuzz_dongl_serial/testsuite). Writes Wire-framed dongl_D2H event streams.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "backends/dongl/protocol/d2h.pb.h"
#include "nanopb/pb_encode.h"

static uint16_t crc16(const uint8_t* d, size_t n) {
    uint16_t c = 0xFFFF;
    for (size_t i = 0; i < n; ++i) { c ^= d[i] << 8; for (int b = 0; b < 8; ++b) c = (c & 0x8000) ? (c << 1) ^ 0x8005 : (c << 1); }
    return c;
}
static void add(std::vector<uint8_t>& out, const simpleble_Event& e) {
    dongl_D2H d = dongl_D2H_init_zero;
    d.which_type = dongl_D2H_evt_tag;
    d.type.evt.which_evt = dongl_Event_simpleble_tag;
    d.type.evt.evt.simpleble = e;
    std::vector<uint8_t> buf(dongl_D2H_size + 16);
    pb_ostream_t os = pb_ostream_from_buffer(buf.data(), buf.size());
    if (!pb_encode(&os, dongl_D2H_fields, &d)) { fprintf(stderr, "encode failed\n"); return; }
    size_t n = os.bytes_written;
    out.push_back(0xAA); out.push_back(n & 0xFF); out.push_back(n >> 8);
    out.insert(out.end(), buf.begin(), buf.begin() + n);
    uint16_t c = crc16(buf.data(), n); out.push_back(c & 0xFF); out.push_back(c >> 8);
}
static void save(const char* dir, const char* name, const std::vector<uint8_t>& v) {
    std::string p = std::string(dir) + "/" + name;
    FILE* f = fopen(p.c_str(), "wb"); fwrite(v.data(), 1, v.size(), f); fclose(f);
}
static simpleble_Event adv(const char* addr, const char* name) {
    simpleble_Event e = simpleble_Event_init_zero;
    e.which_evt = simpleble_Event_adv_evt_tag;
    auto& a = e.evt.adv_evt;
    strcpy(a.address, addr); strcpy(a.identifier, name);
    a.connectable = true; a.rssi = -40; a.tx_power = 4; a.identifier_complete = true;
    a.manufacturer_data_count = 1; a.manufacturer_data[0].company_id = 0x004C;
    a.manufacturer_data[0].data.size = 4; memcpy(a.manufacturer_data[0].data.bytes, "\x02\x15\xaa\xbb", 4);
    a.service_data_count = 2;
    a.service_data[0].has_uuid = true; a.service_data[0].uuid.which_uuid = simpleble_UUID_uuid16_tag;
    a.service_data[0].uuid.uuid.uuid16.uuid = 0x180F; a.service_data[0].data.size = 1; a.service_data[0].data.bytes[0] = 99;
    a.service_data[1].has_uuid = true; a.service_data[1].uuid.which_uuid = simpleble_UUID_uuid128_tag;
    for (int i = 0; i < 16; ++i) a.service_data[1].uuid.uuid.uuid128.uuid[i] = i;
    a.service_uuids_count = 1; a.service_uuids[0].which_uuid = simpleble_UUID_uuid32_tag; a.service_uuids[0].uuid.uuid32.uuid = 0x12345678;
    return e;
}
int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : ".";
    std::vector<uint8_t> s1; add(s1, adv("11:22:33:44:55:66", "Sensor")); save(dir, "adv_single", s1);

    std::vector<uint8_t> s2 = s1;
    simpleble_Event e = simpleble_Event_init_zero;
    e.which_evt = simpleble_Event_connection_evt_tag; strcpy(e.evt.connection_evt.address, "11:22:33:44:55:66"); e.evt.connection_evt.conn_handle = 7; add(s2, e);
    e = simpleble_Event_init_zero; e.which_evt = simpleble_Event_service_discovered_evt_tag;
    e.evt.service_discovered_evt = {7, 1, 9, true, {}}; e.evt.service_discovered_evt.uuid.which_uuid = simpleble_UUID_uuid16_tag; e.evt.service_discovered_evt.uuid.uuid.uuid16.uuid = 0x180D; add(s2, e);
    e = simpleble_Event_init_zero; e.which_evt = simpleble_Event_characteristic_discovered_evt_tag;
    auto& c = e.evt.characteristic_discovered_evt; c.conn_handle = 7; c.handle_decl = 2; c.handle_value = 3; c.has_uuid = true;
    c.uuid.which_uuid = simpleble_UUID_uuid16_tag; c.uuid.uuid.uuid16.uuid = 0x2A37; c.has_props = true; c.props.read = true; c.props.notify = true; add(s2, e);
    e = simpleble_Event_init_zero; e.which_evt = simpleble_Event_descriptor_discovered_evt_tag;
    e.evt.descriptor_discovered_evt.conn_handle = 7; e.evt.descriptor_discovered_evt.handle = 4; e.evt.descriptor_discovered_evt.has_uuid = true;
    e.evt.descriptor_discovered_evt.uuid.which_uuid = simpleble_UUID_uuid16_tag; e.evt.descriptor_discovered_evt.uuid.uuid.uuid16.uuid = 0x2902; add(s2, e);
    e = simpleble_Event_init_zero; e.which_evt = simpleble_Event_connect_complete_evt_tag;
    strcpy(e.evt.connect_complete_evt.address, "11:22:33:44:55:66"); e.evt.connect_complete_evt.conn_handle = 7; e.evt.connect_complete_evt.mtu = 247; add(s2, e);
    e = simpleble_Event_init_zero; e.which_evt = simpleble_Event_value_changed_evt_tag;
    e.evt.value_changed_evt.conn_handle = 7; e.evt.value_changed_evt.handle = 3; e.evt.value_changed_evt.data.size = 2; add(s2, e);
    save(dir, "connect_discover", s2);

    std::vector<uint8_t> s3 = s2;
    e = simpleble_Event_init_zero; e.which_evt = simpleble_Event_disconnection_evt_tag; e.evt.disconnection_evt.conn_handle = 7; add(s3, e);
    save(dir, "connect_disconnect", s3);

    std::vector<uint8_t> s4; add(s4, adv("AA:BB:CC:DD:EE:01", "A")); add(s4, adv("AA:BB:CC:DD:EE:02", "B")); add(s4, adv("AA:BB:CC:DD:EE:01", "A2"));
    save(dir, "adv_multi", s4);
    return 0;
}
