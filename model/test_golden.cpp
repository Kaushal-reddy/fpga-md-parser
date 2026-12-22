// Golden model tests. The input bytes and expected records are written out by
// hand and do not use encode(), so a mistake shared by encode() and decode()
// would still be caught here.

#include <cstdio>

#include "golden.hpp"

using namespace md;

namespace {

int failures = 0;

void check(const char* name, const Bytes& in, const Record& want) {
    const bool ok = golden(in) == want;
    std::printf("  %-34s %s\n", name, ok ? "ok" : "FAIL");
    failures += !ok;
}

Record reject(DecodeStatus why) {
    Record r;
    r.status = why;
    return r;
}

// Each row is one 64-bit word, as the parser sees it. Every byte of a field
// is different, so swapped or shifted bytes cannot go unnoticed.
constexpr Bytes kAdd = {
    'A',  0x11, 0x22, 0x33, 0x44, 'B',  0xA1, 0xA2,   // type, id, side, price (top 2)
    0xA3, 0xA4, 0xC1, 0xC2, 0xC3, 0xC4, 'A',  'A',    // price (low 2), qty, symbol (first 2)
    'P',  'L',  ' ',  ' ',  ' ',  ' ',  0x00, 0x00,   // symbol (last 6), padding
};
constexpr Bytes kCancel = {
    'X',  0x11, 0x22, 0x33, 0x44, 0xC1, 0xC2, 0xC3,   // type, id, qty (top 3)
    0xC4, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   // qty (last), padding
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,   // padding
};

Bytes with(Bytes b, std::size_t at, std::uint8_t v) {
    b[at] = v;
    return b;
}

}  // namespace

int main() {
    const auto Ok = DecodeStatus::Ok;
    const Record add{Ok, 'A', 0x11223344, 'B', 0xA1A2A3A4, 0xC1C2C3C4, 0x4141504C20202020};
    const Record cancel{Ok, 'X', 0x11223344, 0, 0, 0xC1C2C3C4, 0};
    Record sell = add;
    sell.side = 'S';
    Record execute = cancel;
    execute.type = 'E';

    std::printf("test_golden:\n");
    check("Add, buy", kAdd, add);
    check("Add, sell", with(kAdd, 5, 'S'), sell);
    check("Cancel", kCancel, cancel);
    check("Execute", with(kCancel, 0, 'E'), execute);

    check("unknown type", with(kAdd, 0, 'Z'), reject(DecodeStatus::BadType));
    check("all zero", Bytes{}, reject(DecodeStatus::BadType));
    check("bad side", with(kAdd, 5, 'b'), reject(DecodeStatus::BadSide));
    check("Add, first padding byte", with(kAdd, 22, 1), reject(DecodeStatus::NonZeroPad));
    check("Add, last padding byte", with(kAdd, 23, 1), reject(DecodeStatus::NonZeroPad));
    check("Cancel, first padding byte", with(kCancel, 9, 1), reject(DecodeStatus::NonZeroPad));
    check("Cancel, last padding byte", with(kCancel, 23, 1), reject(DecodeStatus::NonZeroPad));

    // Two faults at once: type is reported before side, side before padding
    check("bad type + side + padding", with(with(with(kAdd, 0, 'Z'), 5, 0), 23, 1), reject(DecodeStatus::BadType));
    check("bad side + padding", with(with(kAdd, 5, 0), 23, 1), reject(DecodeStatus::BadSide));

    std::printf("test_golden: %s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
