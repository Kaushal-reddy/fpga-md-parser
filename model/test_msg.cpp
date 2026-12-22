// Unit test for include/msg.hpp: byte positions, round trips and rejects.
// Run with: make msg-test
#include <cstdio>
#include <cstdlib>

#include "msg.hpp"

using namespace md;

static int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

static void test_add_layout() {
    AddMsg m{0x01020304, Side::Sell, 0x0A0B0C0D, 0x11223344, make_symbol("ABCDEFGH")};
    const Bytes b = encode(m);

    const Bytes want = {
        'A',                          // type
        0x01, 0x02, 0x03, 0x04,       // order id, big-endian
        'S',                          // side
        0x0A, 0x0B, 0x0C, 0x0D,       // price
        0x11, 0x22, 0x33, 0x44,       // quantity
        'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',  // symbol
        0x00, 0x00,                   // padding
    };
    CHECK(b == want);

    const Decoded d = decode(b);
    CHECK(d.status == DecodeStatus::Ok);
    CHECK(std::get<AddMsg>(d.msg) == m);
}

static void test_cancel_execute_layout() {
    const Bytes x = encode(CancelMsg{0xDEADBEEF, 0x00000064});
    const Bytes want_x = {'X', 0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x00, 0x00, 0x64,
                          0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(x == want_x);

    const Bytes e = encode(ExecuteMsg{7, 250});
    CHECK(e[0] == 'E');
    CHECK(get_be32(e, off::order_id) == 7);
    CHECK(get_be32(e, off::cx_qty) == 250);

    const Decoded dx = decode(x);
    CHECK(dx.status == DecodeStatus::Ok);
    CHECK((std::get<CancelMsg>(dx.msg) == CancelMsg{0xDEADBEEF, 100}));

    const Decoded de = decode(e);
    CHECK(de.status == DecodeStatus::Ok);
    CHECK((std::get<ExecuteMsg>(de.msg) == ExecuteMsg{7, 250}));
}

static void test_word_split() {
    // The parser sees word 0 = bytes 0..7, word 1 = 8..15, word 2 = 16..23.
    // An Add's fields cross word boundaries: price spans words 0 and 1,
    // the symbol spans words 1 and 2. Check the bytes land where the RTL
    // will look for them.
    AddMsg m{1, Side::Buy, 0xAABBCCDD, 5, make_symbol("SYM")};
    const Bytes b = encode(m);
    CHECK(b[6] == 0xAA && b[7] == 0xBB);   // end of word 0
    CHECK(b[8] == 0xCC && b[9] == 0xDD);   // start of word 1
    CHECK(b[14] == 'S' && b[15] == 'Y');   // symbol starts in word 1
    CHECK(b[16] == 'M' && b[21] == ' ');   // and ends in word 2, space-padded
}

static void test_rejects() {
    Bytes b = encode(AddMsg{1, Side::Buy, 100, 10, make_symbol("X")});

    Bytes bad_type = b;
    bad_type[0] = 'Q';
    CHECK(decode(bad_type).status == DecodeStatus::BadType);

    Bytes bad_side = b;
    bad_side[off::add_side] = 'Z';
    CHECK(decode(bad_side).status == DecodeStatus::BadSide);

    Bytes bad_pad = b;
    bad_pad[23] = 1;
    CHECK(decode(bad_pad).status == DecodeStatus::NonZeroPad);

    Bytes cx = encode(CancelMsg{1, 1});
    cx[off::cx_end] = 0xFF;   // first padding byte of a Cancel
    CHECK(decode(cx).status == DecodeStatus::NonZeroPad);

    Bytes zero{};             // an all-zero frame is not a message
    CHECK(decode(zero).status == DecodeStatus::BadType);
}

static void test_extremes() {
    AddMsg m{0xFFFFFFFF, Side::Buy, 0xFFFFFFFF, 0xFFFFFFFF, make_symbol("LONGSYMBOL")};
    CHECK(m.symbol == make_symbol("LONGSYMB"));   // truncated to 8
    const Decoded d = decode(encode(m));
    CHECK(d.status == DecodeStatus::Ok);
    CHECK(std::get<AddMsg>(d.msg) == m);
}

int main() {
    test_add_layout();
    test_cancel_execute_layout();
    test_word_split();
    test_rejects();
    test_extremes();
    if (failures) {
        std::printf("msg-test: %d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("msg-test: PASS\n");
    return EXIT_SUCCESS;
}
