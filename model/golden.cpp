// Runs the golden model over a stream file and prints one line per message,
// then a count of rejects by reason.
//
// Usage: golden FILE

#include <array>
#include <cinttypes>
#include <cstdio>
#include <fstream>

#include "golden.hpp"

using namespace md;

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: golden FILE\n");
        return 2;
    }
    std::ifstream f(argv[1], std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "golden: cannot open %s\n", argv[1]);
        return 2;
    }

    std::array<std::size_t, 4> count{};   // indexed by DecodeStatus
    Bytes b;
    for (std::size_t n = 0; f.read(reinterpret_cast<char*>(b.data()), kMsgBytes); ++n) {
        const Record r = golden(b);
        ++count[static_cast<std::size_t>(r.status)];
        std::printf("%zu %s type=%02x id=%08" PRIx32 " side=%02x price=%08" PRIx32 " qty=%08" PRIx32
                    " symbol=%016" PRIx64 "\n",
                    n, status_name(r.status), r.type, r.order_id, r.side, r.price, r.qty, r.symbol);
    }
    // The last read stops short at end of file. Any bytes it did get are a
    // message that was cut off.
    if (f.gcount() != 0) {
        std::fprintf(stderr, "golden: file ends with a partial message\n");
        return 1;
    }

    std::printf("rejects: BadType=%zu BadSide=%zu NonZeroPad=%zu\n",
                count[static_cast<std::size_t>(DecodeStatus::BadType)],
                count[static_cast<std::size_t>(DecodeStatus::BadSide)],
                count[static_cast<std::size_t>(DecodeStatus::NonZeroPad)]);
    return 0;
}
