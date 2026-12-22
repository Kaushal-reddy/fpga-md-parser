// Golden model: what the parser must output for each 24-byte message.
//
// One message in, one Record out. The Record has the same fields as the
// parser's output ports, so the testbench can compare the two directly.

#pragma once

#include <cstdint>
#include <type_traits>
#include <variant>

#include "msg.hpp"

namespace md {

// Fields a message does not have are zero (price, side and symbol on a Cancel
// or Execute). On a rejected message everything except status is zero.
struct Record {
    DecodeStatus  status   = DecodeStatus::Ok;
    std::uint8_t  type     = 0;   // 'A', 'X' or 'E'
    std::uint32_t order_id = 0;
    std::uint8_t  side     = 0;   // 'B' or 'S'
    std::uint32_t price    = 0;
    std::uint32_t qty      = 0;
    std::uint64_t symbol   = 0;   // first character in the top byte
    bool operator==(const Record&) const = default;
};

// Packs 8 characters into 64 bits, first character in bits [63:56]. This is
// how the symbol looks on a 64-bit port.
inline std::uint64_t pack_symbol(const Symbol& s) {
    std::uint64_t v = 0;
    for (const char c : s) v = (v << 8) | static_cast<std::uint8_t>(c);
    return v;
}

inline Record golden(const Bytes& b) {
    const Decoded d = decode(b);

    Record r;
    r.status = d.status;
    if (d.status != DecodeStatus::Ok) return r;

    r.type = b[off::type];
    std::visit([&r](const auto& m) {
        r.order_id = m.order_id;
        r.qty      = m.qty;
        if constexpr (std::is_same_v<std::decay_t<decltype(m)>, AddMsg>) {
            r.side   = static_cast<std::uint8_t>(m.side);
            r.price  = m.price;
            r.symbol = pack_symbol(m.symbol);
        }
    }, d.msg);
    return r;
}

}  // namespace md
