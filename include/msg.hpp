// Message format shared by the generator, the golden model and the testbench.
//
// Every message is exactly 24 bytes, big-endian, zero-padded. On the wire
// the parser sees one 64-bit word per cycle, so a message takes 3 words.
// Fixed size means a bad type byte can never knock the stream out of
// alignment: the parser always knows where the next message starts.
//
// Fields are written at explicit byte offsets (no packed structs), so the
// numbers here are the same numbers the RTL uses.
//
//   Add (A)       off  len   Cancel (X) / Execute (E)   off  len
//   type            0    1   type                         0    1
//   order_id        1    4   order_id                     1    4
//   side            5    1   quantity                     5    4
//   price           6    4   padding                      9   15
//   quantity       10    4
//   symbol         14    8
//   padding        22    2

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <variant>

namespace md {

// ---- Sizes ----------------------------------------------------------------

inline constexpr std::size_t kMsgBytes    = 24;
inline constexpr std::size_t kWordBytes   = 8;   // 64-bit input bus
inline constexpr std::size_t kWordsPerMsg = kMsgBytes / kWordBytes;
inline constexpr std::size_t kSymbolBytes = 8;

static_assert(kMsgBytes % kWordBytes == 0, "message must be a whole number of words");

// ---- Type and side codes (ASCII, as in ITCH) -------------------------------

enum class MsgType : std::uint8_t { Add = 'A', Cancel = 'X', Execute = 'E' };
enum class Side    : std::uint8_t { Buy = 'B', Sell = 'S' };

// ---- Byte offsets -------------------------------------------------------------

namespace off {
inline constexpr std::size_t type     = 0;
inline constexpr std::size_t order_id = 1;

// Add
inline constexpr std::size_t add_side   = 5;
inline constexpr std::size_t add_price  = 6;
inline constexpr std::size_t add_qty    = 10;
inline constexpr std::size_t add_symbol = 14;
inline constexpr std::size_t add_end    = 22;   // first padding byte

// Cancel and Execute share one layout
inline constexpr std::size_t cx_qty = 5;
inline constexpr std::size_t cx_end = 9;        // first padding byte
}  // namespace off

static_assert(off::add_end == off::add_symbol + kSymbolBytes);
static_assert(off::add_end <= kMsgBytes && off::cx_end <= kMsgBytes);

// ---- Decoded messages -----------------------------------------------------------

// Symbol: 8 ASCII characters, left-aligned, padded with spaces (ITCH style).
using Symbol = std::array<char, kSymbolBytes>;

// Price is an unsigned integer number of ticks (fixed point, like ITCH's
// 4-decimal prices). Nothing here does floating point.
struct AddMsg {
    std::uint32_t order_id = 0;
    Side          side     = Side::Buy;
    std::uint32_t price    = 0;
    std::uint32_t qty      = 0;
    Symbol        symbol{};
    bool operator==(const AddMsg&) const = default;
};

struct CancelMsg {
    std::uint32_t order_id = 0;
    std::uint32_t qty      = 0;   // quantity removed from the order
    bool operator==(const CancelMsg&) const = default;
};

struct ExecuteMsg {
    std::uint32_t order_id = 0;
    std::uint32_t qty      = 0;   // quantity traded
    bool operator==(const ExecuteMsg&) const = default;
};

using Msg   = std::variant<AddMsg, CancelMsg, ExecuteMsg>;
using Bytes = std::array<std::uint8_t, kMsgBytes>;

// ---- Big-endian helpers -----------------------------------------------------------

inline void put_be32(Bytes& b, std::size_t at, std::uint32_t v) {
    b[at + 0] = static_cast<std::uint8_t>(v >> 24);
    b[at + 1] = static_cast<std::uint8_t>(v >> 16);
    b[at + 2] = static_cast<std::uint8_t>(v >> 8);
    b[at + 3] = static_cast<std::uint8_t>(v);
}

inline std::uint32_t get_be32(const Bytes& b, std::size_t at) {
    return (std::uint32_t{b[at + 0]} << 24) | (std::uint32_t{b[at + 1]} << 16) |
           (std::uint32_t{b[at + 2]} << 8)  |  std::uint32_t{b[at + 3]};
}

// ---- Encode ----------------------------------------------------------------------

inline Bytes encode(const AddMsg& m) {
    Bytes b{};                                    // zero = padding
    b[off::type] = static_cast<std::uint8_t>(MsgType::Add);
    put_be32(b, off::order_id, m.order_id);
    b[off::add_side] = static_cast<std::uint8_t>(m.side);
    put_be32(b, off::add_price, m.price);
    put_be32(b, off::add_qty, m.qty);
    for (std::size_t i = 0; i < kSymbolBytes; ++i)
        b[off::add_symbol + i] = static_cast<std::uint8_t>(m.symbol[i]);
    return b;
}

namespace detail {
inline Bytes encode_cx(MsgType t, std::uint32_t order_id, std::uint32_t qty) {
    Bytes b{};
    b[off::type] = static_cast<std::uint8_t>(t);
    put_be32(b, off::order_id, order_id);
    put_be32(b, off::cx_qty, qty);
    return b;
}
}  // namespace detail

inline Bytes encode(const CancelMsg& m)  { return detail::encode_cx(MsgType::Cancel,  m.order_id, m.qty); }
inline Bytes encode(const ExecuteMsg& m) { return detail::encode_cx(MsgType::Execute, m.order_id, m.qty); }
inline Bytes encode(const Msg& m)        { return std::visit([](const auto& x) { return encode(x); }, m); }

// ---- Decode ----------------------------------------------------------------------

// Why a message was rejected. The parser must flag the same cases.
enum class DecodeStatus : std::uint8_t {
    Ok,
    BadType,      // first byte is not 'A', 'X' or 'E'
    BadSide,      // Add with a side other than 'B' or 'S'
    NonZeroPad,   // padding bytes are not all zero
};

inline const char* status_name(DecodeStatus s) {
    switch (s) {
    case DecodeStatus::Ok:         return "Ok";
    case DecodeStatus::BadType:    return "BadType";
    case DecodeStatus::BadSide:    return "BadSide";
    case DecodeStatus::NonZeroPad: return "NonZeroPad";
    }
    return "?";
}

struct Decoded {
    DecodeStatus status = DecodeStatus::BadType;
    Msg          msg{};   // valid only when status == Ok
};

namespace detail {
inline bool pad_is_zero(const Bytes& b, std::size_t from) {
    for (std::size_t i = from; i < kMsgBytes; ++i)
        if (b[i] != 0) return false;
    return true;
}
}  // namespace detail

inline Decoded decode(const Bytes& b) {
    switch (static_cast<MsgType>(b[off::type])) {
    case MsgType::Add: {
        const auto side = b[off::add_side];
        if (side != 'B' && side != 'S') return {DecodeStatus::BadSide, {}};
        if (!detail::pad_is_zero(b, off::add_end)) return {DecodeStatus::NonZeroPad, {}};
        AddMsg m;
        m.order_id = get_be32(b, off::order_id);
        m.side     = static_cast<Side>(side);
        m.price    = get_be32(b, off::add_price);
        m.qty      = get_be32(b, off::add_qty);
        for (std::size_t i = 0; i < kSymbolBytes; ++i)
            m.symbol[i] = static_cast<char>(b[off::add_symbol + i]);
        return {DecodeStatus::Ok, m};
    }
    case MsgType::Cancel:
    case MsgType::Execute: {
        if (!detail::pad_is_zero(b, off::cx_end)) return {DecodeStatus::NonZeroPad, {}};
        const auto id  = get_be32(b, off::order_id);
        const auto qty = get_be32(b, off::cx_qty);
        if (b[off::type] == static_cast<std::uint8_t>(MsgType::Cancel))
            return {DecodeStatus::Ok, CancelMsg{id, qty}};
        return {DecodeStatus::Ok, ExecuteMsg{id, qty}};
    }
    }
    return {DecodeStatus::BadType, {}};
}

// Builds a Symbol from text: truncated to 8 characters, padded with spaces.
inline Symbol make_symbol(const char* s) {
    Symbol sym;
    sym.fill(' ');
    for (std::size_t i = 0; i < kSymbolBytes && s[i] != '\0'; ++i) sym[i] = s[i];
    return sym;
}

}  // namespace md
