// Fuzz the Dongl USB-serial receive path: the bytes a SimpleBLE Dongl sends over its serial port.
//
// The fuzz input is the raw device-to-host byte stream. It enters exactly where real serial data
// enters (the UsbHelper rx callback) and flows through the real Dongl::Serial::Wire framer
// (SYNC/len/CRC16), ProtocolBase (nanopb dongl_D2H decode) and AdapterDongl/PeripheralDongl event
// handling (advertising, connection, GATT discovery, value-changed, security events). The results
// are then read back through the adapter's public peripheral API.
//
// Only the USB transport is mocked: this file supplies the SimpleBLE::Dongl::USB::UsbHelper class
// (in upstream builds it wraps a serial port) so the static library's UsbHelper.o is not linked.
// tx() answers each host command synchronously with an empty response carrying the command's id,
// which is what a firmware that accepts every command does; that lets the adapter open without
// waiting on ProtocolBase::exchange's timeout. Commands sent from other threads or while an rx
// chunk is being processed are not answered (answering re-entrantly would corrupt the Wire state
// machine, which a real serial port can never do), so those exchanges time out like they would
// against a silent dongle.
//
// State: a fresh AdapterDongl (and with it a fresh Protocol/Wire) is built for every input, so
// nothing carries between inputs.

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "backends/dongl/AdapterDongl.h"
#include "backends/dongl/usb/UsbHelper.h"
#include "backends/common/PeripheralBase.h"
#include "backends/common/ServiceBase.h"
#include "backends/dongl/protocol/d2h.pb.h"
#include "backends/dongl/protocol/h2d.pb.h"
#include "nanopb/pb_decode.h"
#include "nanopb/pb_encode.h"

#include <simpleble/Logging.h>

namespace {

std::mutex g_mutex;
std::function<void(const kvn::bytearray&)> g_rx;
std::thread::id g_main_thread;
bool g_in_rx = false;

uint16_t crc16(const uint8_t* data, size_t len) {
    // Same CRC as Dongl::Serial::Wire (poly 0x8005, init 0xFFFF, MSB first).
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) crc = (crc & 0x8000) ? (crc << 1) ^ 0x8005 : (crc << 1);
    }
    return crc;
}

std::vector<uint8_t> frame(const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out = {0xAA, static_cast<uint8_t>(payload.size() & 0xFF),
                                static_cast<uint8_t>((payload.size() >> 8) & 0xFF)};
    out.insert(out.end(), payload.begin(), payload.end());
    uint16_t c = crc16(payload.data(), payload.size());
    out.push_back(c & 0xFF);
    out.push_back((c >> 8) & 0xFF);
    return out;
}

void feed(const uint8_t* data, size_t size) {
    std::function<void(const kvn::bytearray&)> rx;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        rx = g_rx;
    }
    if (!rx) return;
    g_in_rx = true;
    rx(kvn::bytearray(data, size));
    g_in_rx = false;
}

}  // namespace

namespace SimpleBLE {
namespace Dongl {
namespace USB {

// Mock transport implementation (stands in for UsbHelperLinux/Null).
class UsbHelperFuzz : public UsbHelperImpl {
  public:
    explicit UsbHelperFuzz(const std::string& path) : UsbHelperImpl(path) {}
    void tx(const kvn::bytearray& data) override {
        if (std::this_thread::get_id() != g_main_thread || g_in_rx) return;
        // data = SYNC len_lo len_hi payload crc_lo crc_hi; payload = dongl_Command (h2d).
        if (data.size() < 5) return;
        size_t len = data[1] | (data[2] << 8);
        if (len + 5 != data.size()) return;
        dongl_Command cmd = dongl_Command_init_zero;
        pb_istream_t is = pb_istream_from_buffer(reinterpret_cast<const uint8_t*>(data.data()) + 3, len);
        if (!pb_decode(&is, dongl_Command_fields, &cmd)) return;

        dongl_D2H d2h = dongl_D2H_init_zero;
        d2h.which_type = dongl_D2H_rsp_tag;
        d2h.type.rsp.id = cmd.id;
        std::vector<uint8_t> buf(dongl_D2H_size + 16);
        pb_ostream_t os = pb_ostream_from_buffer(buf.data(), buf.size());
        if (!pb_encode(&os, dongl_D2H_fields, &d2h)) return;
        buf.resize(os.bytes_written);
        std::vector<uint8_t> f = frame(buf);
        feed(f.data(), f.size());
    }
    void set_rx_callback(std::function<void(const kvn::bytearray&)> callback) override {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_rx = callback;
    }
};

UsbHelper::UsbHelper(const std::string& device_path) : _impl(std::make_unique<UsbHelperFuzz>(device_path)) {}
UsbHelper::~UsbHelper() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_rx = nullptr;
}
void UsbHelper::tx(const kvn::bytearray& data) { _impl->tx(data); }
void UsbHelper::set_rx_callback(std::function<void(const kvn::bytearray&)> callback) {
    _impl->set_rx_callback(callback);
}
void UsbHelper::set_lost_callback(std::function<void()> callback) { _impl->set_lost_callback(std::move(callback)); }
std::vector<DonglDevice> UsbHelper::get_dongl_devices() { return {}; }

}  // namespace USB
}  // namespace Dongl
}  // namespace SimpleBLE

extern "C" int LLVMFuzzerInitialize(int*, char***) {
    g_main_thread = std::this_thread::get_id();
    SimpleBLE::Logging::Logger::get()->set_level(SimpleBLE::Logging::Level::None);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    SimpleBLE::Dongl::USB::DonglDevice dev{"fuzz-dongl", "C0FFEE123456", "Dongl N-Series"};
    auto adapter = std::make_shared<SimpleBLE::AdapterDongl>(dev);
    try {
        adapter->scan_start();  // opens the port: whoami + init + scan_start exchanges
    } catch (...) {
        return 0;
    }

    feed(data, size);

    try {
        for (auto& p : adapter->scan_get_results()) {
            (void)p->identifier();
            (void)p->address();
            (void)p->rssi();
            (void)p->tx_power();
            (void)p->is_connectable();
            for (auto& [id, md] : p->manufacturer_data()) (void)md.toHex();
            for (auto& s : p->advertised_services()) {
                (void)s->uuid();
                (void)s->data().toHex();
            }
            if (p->is_connected()) {
                for (auto& s : p->available_services()) (void)s->uuid();
            }
        }
    } catch (...) {
    }
    return 0;
}
