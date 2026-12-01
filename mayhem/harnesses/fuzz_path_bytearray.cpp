// Fuzz SimpleDBus::PathUtils (object-path handling for paths that arrive from BlueZ over D-Bus) and
// SimpleBLE's ByteArray (kvn::bytearray) hex parsing/slicing used on peer-supplied data.
//
// Input layout: first byte selects split point; the rest is split into two strings `a` (base path /
// hex text) and `b` (path). Strings that pass PathUtils::validate() are used as object paths with every PathUtils
// static and Path member; exceptions (the library's documented error reporting) are caught.
// No state is kept between inputs.
#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>

#include <kvn/kvn_bytearray.h>
#include <simpledbus/base/Path.h>

using SimpleDBus::Path;
using SimpleDBus::PathUtils;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    if (size < 1) return -1;
    size_t split = data[0];
    const char* p = reinterpret_cast<const char*>(data + 1);
    size_t n = size - 1;
    if (split > n) split = n;
    std::string a(p, split), b(p + split, n - split);

    // PathUtils operates on object paths; its own contract check is PathUtils::validate(), which
    // SimpleDBus applies to paths it is handed. Only paths that pass it are used as paths.
    auto valid = [](const std::string& s) {
        try { PathUtils::validate(s); return true; } catch (const std::exception&) { return false; }
    };
    const bool va = valid(a), vb = valid(b);
    if (vb) {
        try { (void)PathUtils::count_elements(b); } catch (const std::exception&) {}
        try { (void)PathUtils::fetch_elements(b, data[0] & 7); } catch (const std::exception&) {}
        try { (void)PathUtils::split_elements(b); } catch (const std::exception&) {}
    }
    if (va && vb) {
        try { (void)PathUtils::is_descendant(a, b); } catch (const std::exception&) {}
        try { (void)PathUtils::is_ascendant(a, b); } catch (const std::exception&) {}
        try { (void)PathUtils::is_child(a, b); } catch (const std::exception&) {}
        try { (void)PathUtils::is_parent(a, b); } catch (const std::exception&) {}
        try { (void)PathUtils::next_child(a, b); } catch (const std::exception&) {}
        try { (void)PathUtils::next_child_strip(a, b); } catch (const std::exception&) {}
        try {
            Path pa(a), pb(b);
            (void)pb.fetch_elements(data[0] & 3);
            (void)pb.split_elements();
            (void)pb.next_child(pa);
            (void)pb.next_child_strip(pa);
        } catch (const std::exception&) {}
    }

    try {
        kvn::bytearray ba = kvn::bytearray::fromHex(a);
        (void)ba.toHex(true);
        (void)ba.toHex(false);
        size_t start = n ? data[n] % (ba.size() + 1) : 0;
        (void)ba.slice_from(start);
        (void)ba.slice(start, ba.size());
        kvn::bytearray raw(reinterpret_cast<const uint8_t*>(b.data()), b.size());
        (void)raw.toHex();
        (void)kvn::bytearray::fromHex(raw.toHex()).size();
    } catch (const std::exception&) {}
    return 0;
}
