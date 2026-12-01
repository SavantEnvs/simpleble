// Fuzz SimpleBluez's object tree as BlueZ signals drive it: the D-Bus signals bluetoothd broadcasts
// (ObjectManager InterfacesAdded/InterfacesRemoved, Properties PropertiesChanged) are parsed into
// the SimpleBluez proxy hierarchy (BluezRoot -> BluezOrg -> Adapter -> Device -> Service ->
// Characteristic -> Descriptor) and their Adapter1/Device1/GattService1/GattCharacteristic1/...
// property handlers.
//
// Input: a sequence of records [u16 little-endian length][marshalled D-Bus message]. Each message
// is demarshalled by libdbus (what the connection does with bytes read from the bus) and delivered
// the way SimpleDBus::Connection delivers it: to the proxy registered at the message's object path.
// Only SIGNAL messages are delivered. Method calls would be answered through the bus connection,
// and this harness has none (Proxy is built with a null Connection, as upstream's tests do).
//
// State: a fresh proxy tree is built for every input.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>

#include <dbus/dbus.h>
#include <simpledbus/advanced/Proxy.h>
#include <simpledbus/base/Message.h>
#include <simpledbus/base/Path.h>
#include <simplebluez/standard/BluezRoot.h>

using SimpleDBus::Message;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    auto root = SimpleDBus::Proxy::create<SimpleBluez::BluezRoot>(nullptr, "org.bluez", "/");

    size_t off = 0;
    while (off + 2 <= size) {
        size_t len = data[off] | (data[off + 1] << 8);
        off += 2;
        if (len > size - off) len = size - off;
        DBusError err;
        dbus_error_init(&err);
        DBusMessage* raw = dbus_message_demarshal(reinterpret_cast<const char*>(data + off), static_cast<int>(len), &err);
        if (dbus_error_is_set(&err)) dbus_error_free(&err);
        off += len;
        if (raw == nullptr) continue;

        try {
            Message msg = Message::from_acquired(raw);
            if (msg.get_type() != Message::Type::SIGNAL) continue;
            std::string path = msg.get_path();
            // Each proxy registers its own object path with the connection; find the one at `path`.
            std::shared_ptr<SimpleDBus::Proxy> target = root;
            while (target && target->path() != path) {
                std::shared_ptr<SimpleDBus::Proxy> next;
                for (auto& [child_path, child] : target->children()) {
                    if (child_path == path || SimpleDBus::PathUtils::is_descendant(child_path, path)) {
                        next = child;
                        break;
                    }
                }
                target = next;
            }
            if (target) target->message_handle(msg);
        } catch (const std::exception&) {
        }
    }

    try {
        (void)root->path_collect().represent();
        root->path_prune();
    } catch (const std::exception&) {
    }
    return 0;
}
