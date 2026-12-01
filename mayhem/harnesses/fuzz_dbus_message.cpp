// Fuzz SimpleDBus message argument extraction: the code that turns every D-Bus message BlueZ (or any
// peer on the bus) sends into SimpleDBus::Holder values.
//
// The input is a marshalled D-Bus message (wire format, as read from the bus socket). libdbus
// validates and demarshals it (dbus_message_demarshal is what a connection does with bytes it reads);
// rejected messages are not SimpleDBus input and return -1. Accepted messages go through
// SimpleDBus::Message: header getters, to_string(true), and extract()/extract_next() over every
// argument (Message::_extract_generic/_array/_dict/_bytearray), each Holder is represented
// (Holder::represent/signature), and a copy of the message is extracted again.
// Re-appending peer-derived Holders (Message::append_argument with Holder::signature()) is left out on
// purpose: SimpleDBus never forwards received values that way, and Holder::signature() yields
// incomplete signatures for nested containers, which libdbus then trips over (a harness artifact).
//
// No state is kept between inputs.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <dbus/dbus.h>
#include <simpledbus/base/Holder.h>
#include <simpledbus/base/Message.h>

using SimpleDBus::Holder;
using SimpleDBus::Message;

static void walk(Message& m, std::vector<Holder>* out) {
    m.extract_reset();
    int guard = 0;
    while (m.extract_has_next() && guard++ < 256) {
        Holder h = m.extract();
        (void)h.represent();
        (void)h.signature();
        if (out) out->push_back(h);
        m.extract_next();
    }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 16) return -1;  // dbus_message_demarshal needs at least a fixed header (16 bytes)
    DBusError err;
    dbus_error_init(&err);
    DBusMessage* raw = dbus_message_demarshal(reinterpret_cast<const char*>(data), static_cast<int>(size), &err);
    if (dbus_error_is_set(&err)) dbus_error_free(&err);
    if (raw == nullptr) return -1;

    try {
        Message m = Message::from_acquired(raw);
        (void)m.is_valid();
        (void)m.get_type();
        (void)m.get_path();
        (void)m.get_interface();
        (void)m.get_member();
        (void)m.get_signature();
        (void)m.get_serial();
        (void)m.is_signal("org.freedesktop.DBus.Properties", "PropertiesChanged");
        (void)m.to_string(true);

        std::vector<Holder> args;
        walk(m, &args);

        // Re-extract from a copy (Message copy constructor + extraction cursor reset).
        Message copy(m);
        walk(copy, nullptr);
    } catch (const std::exception&) {
    }
    return 0;
}
