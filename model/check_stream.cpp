// Checks a generated stream: whole messages only, every message decodes,
// Add ids are new, and Cancels/Executes refer to live orders for no more
// than their remaining quantity. With --allow-bad, malformed messages are
// counted and skipped instead. Used by `make gen-test`.
//
// Usage: check_stream FILE [--allow-bad]

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <unordered_map>

#include "msg.hpp"

using namespace md;

int main(int argc, char** argv) {
    const bool allow_bad = argc == 3 && !std::strcmp(argv[2], "--allow-bad");
    if (argc != 2 && !allow_bad) {
        std::fprintf(stderr, "usage: check_stream FILE [--allow-bad]\n");
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary | std::ios::ate);
    if (!f) {
        std::fprintf(stderr, "check_stream: cannot open %s\n", argv[1]);
        return 2;
    }
    const auto size = static_cast<std::size_t>(f.tellg());
    f.seekg(0);
    if (size % kMsgBytes != 0) {
        std::printf("FAIL: %zu bytes is not a whole number of %zu-byte messages\n", size, kMsgBytes);
        return 1;
    }

    std::unordered_map<std::uint32_t, std::uint32_t> live;   // order id -> remaining qty
    const std::size_t count = size / kMsgBytes;
    std::size_t bad = 0;
    for (std::size_t n = 0; n < count; ++n) {
        Bytes b;
        f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
        const Decoded d = decode(b);
        if (d.status != DecodeStatus::Ok) {
            if (allow_bad) {
                ++bad;
                continue;
            }
            std::printf("FAIL: message %zu does not decode (status %d)\n", n, static_cast<int>(d.status));
            return 1;
        }
        if (const auto* a = std::get_if<AddMsg>(&d.msg)) {
            if (a->qty == 0 || !live.emplace(a->order_id, a->qty).second) {
                std::printf("FAIL: message %zu: Add id %u reused or zero quantity\n", n, a->order_id);
                return 1;
            }
            continue;
        }
        const std::uint32_t id  = std::visit([](const auto& m) { return m.order_id; }, d.msg);
        const std::uint32_t qty = std::visit([](const auto& m) { return m.qty; }, d.msg);
        const auto it = live.find(id);
        if (it == live.end() || qty == 0 || qty > it->second) {
            std::printf("FAIL: message %zu: id %u not live, or quantity %u too large\n", n, id, qty);
            return 1;
        }
        if ((it->second -= qty) == 0) live.erase(it);
    }
    std::printf("check_stream: %zu valid, %zu malformed, %zu orders live at end\n", count - bad, bad,
                live.size());
    return 0;
}
