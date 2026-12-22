// Market-data stream generator.
//
// Writes a binary file of 24-byte messages (see include/msg.hpp) that the
// golden model and the RTL testbench both read. By default every message is
// valid: Cancels and Executes only refer to orders that are still live, and
// never for more than the order's remaining quantity.
//
// --bad-pct N   makes about N% of the messages malformed. They are extras that
//               never touch the order book, so the valid messages around them
//               still form a consistent stream.
// --gaps FILE   writes one byte per 64-bit word (3 per message): how many idle
//               cycles the testbench inserts before that word. --gap-pct N
//               sets the share of words that have a gap (default 0).
//
// Usage: gen --seed N --count N --out FILE [--bad-pct N]
//            [--gaps FILE [--gap-pct N]] [--print]

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "msg.hpp"

using namespace md;

namespace {

// The standard <random> distributions can differ between C++ libraries, so
// the same seed could give different files on different machines. This
// self-contained generator keeps a given seed producing identical bytes
// everywhere.
class Rng {
public:
    explicit Rng(std::uint64_t seed) : state_(seed) {}

    // splitmix64: small, fast and fully specified
    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    // Uniform in [0, n). The modulo bias is negligible for n this small.
    std::uint32_t below(std::uint32_t n) { return static_cast<std::uint32_t>(next() % n); }

    // Uniform in [lo, hi]
    std::uint32_t range(std::uint32_t lo, std::uint32_t hi) { return lo + below(hi - lo + 1); }

private:
    std::uint64_t state_;
};

struct Instrument {
    const char*   name;
    std::uint32_t mid;    // in ticks: 4 implied decimals, so 1'000'000 = 100.0000
};

constexpr Instrument kInstruments[] = {
    {"AAPL", 1'950'000}, {"MSFT", 4'200'000}, {"NVDA", 1'300'000}, {"AMZN", 1'850'000},
    {"GOOGL", 1'700'000}, {"META", 5'100'000}, {"TSLA", 2'400'000}, {"ASML", 7'000'000},
};
constexpr std::uint32_t kNumInstruments = sizeof(kInstruments) / sizeof(kInstruments[0]);

struct LiveOrder {
    std::uint32_t id;
    std::uint32_t remaining;
};

// Live orders in a vector: pick one at random in O(1), and remove one in
// O(1) by swapping it with the last element.
class Book {
public:
    bool empty() const { return orders_.empty(); }
    std::size_t size() const { return orders_.size(); }
    void add(std::uint32_t id, std::uint32_t qty) { orders_.push_back({id, qty}); }
    std::size_t pick(Rng& rng) const { return rng.below(static_cast<std::uint32_t>(orders_.size())); }
    LiveOrder& at(std::size_t i) { return orders_[i]; }
    void remove(std::size_t i) {
        orders_[i] = orders_.back();
        orders_.pop_back();
    }

private:
    std::vector<LiveOrder> orders_;
};

class Generator {
public:
    explicit Generator(std::uint64_t seed) : rng_(seed) {}

    Msg next() {
        // Mix: about half Adds, a quarter each Cancels and Executes.
        // With no live orders, only an Add is possible.
        const std::uint32_t roll = rng_.below(100);
        if (book_.empty() || roll < 50) return make_add();
        if (roll < 75) return make_cancel();
        return make_execute();
    }

    std::size_t live_orders() const { return book_.size(); }

private:
    AddMsg make_add() {
        const Instrument& inst = kInstruments[rng_.below(kNumInstruments)];
        AddMsg m;
        m.order_id = next_id_++;
        m.side     = rng_.below(2) ? Side::Sell : Side::Buy;
        // Within +/- 5.0000 of the mid, in whole cents (100 ticks)
        m.price  = inst.mid - 50'000 + 100 * rng_.range(0, 1000);
        m.qty    = 100 * rng_.range(1, 50);   // round lots, 100 to 5000
        m.symbol = make_symbol(inst.name);
        book_.add(m.order_id, m.qty);
        return m;
    }

    CancelMsg make_cancel() {
        const std::size_t i = book_.pick(rng_);
        LiveOrder& o = book_.at(i);
        // Half the time cancel the whole order, otherwise part of it
        const std::uint32_t qty = rng_.below(2) ? o.remaining : rng_.range(1, o.remaining);
        const CancelMsg m{o.id, qty};
        consume(i, qty);
        return m;
    }

    ExecuteMsg make_execute() {
        const std::size_t i = book_.pick(rng_);
        LiveOrder& o = book_.at(i);
        const std::uint32_t qty = rng_.range(1, o.remaining);
        const ExecuteMsg m{o.id, qty};
        consume(i, qty);
        return m;
    }

    void consume(std::size_t i, std::uint32_t qty) {
        LiveOrder& o = book_.at(i);
        o.remaining -= qty;
        if (o.remaining == 0) book_.remove(i);
    }

    Rng           rng_;
    Book          book_;
    std::uint32_t next_id_ = 1;
};

// Builds malformed messages. It has its own Rng, so turning bad messages on
// does not change which valid messages a seed produces.
class BadMaker {
public:
    explicit BadMaker(std::uint64_t seed) : rng_(seed ^ 0xBADBADBADBADBADBull) {}

    bool roll(std::uint32_t pct) { return pct != 0 && rng_.below(100) < pct; }

    // Sets `why` to the reason the parser must report.
    Bytes make(DecodeStatus& why) {
        switch (rng_.below(3)) {
        case 0:  why = DecodeStatus::BadType;    return bad_type();
        case 1:  why = DecodeStatus::BadSide;    return bad_side();
        default: why = DecodeStatus::NonZeroPad; return bad_pad();
        }
    }

private:
    std::uint8_t byte() { return static_cast<std::uint8_t>(rng_.below(256)); }

    Bytes random_add() {
        AddMsg m;
        m.order_id = static_cast<std::uint32_t>(rng_.next());
        m.side     = rng_.below(2) ? Side::Sell : Side::Buy;
        m.price    = static_cast<std::uint32_t>(rng_.next());
        m.qty      = static_cast<std::uint32_t>(rng_.next());
        m.symbol   = make_symbol(kInstruments[rng_.below(kNumInstruments)].name);
        return encode(m);
    }

    Bytes random_cx() {
        const auto id  = static_cast<std::uint32_t>(rng_.next());
        const auto qty = static_cast<std::uint32_t>(rng_.next());
        return rng_.below(2) ? encode(CancelMsg{id, qty}) : encode(ExecuteMsg{id, qty});
    }

    // Puts a non-zero value in one padding byte, chosen at random
    void dirty_pad(Bytes& b, std::size_t from) {
        b[rng_.range(static_cast<std::uint32_t>(from), kMsgBytes - 1)] =
            static_cast<std::uint8_t>(rng_.range(1, 255));
    }

    // Unknown type, and the rest of the message is random too
    Bytes bad_type() {
        Bytes b;
        for (auto& x : b) x = byte();
        while (b[off::type] == 'A' || b[off::type] == 'X' || b[off::type] == 'E') b[off::type] = byte();
        return b;
    }

    // Half of these have dirty padding as well, to check that the bad side
    // is the fault that gets reported
    Bytes bad_side() {
        Bytes b = random_add();
        do b[off::add_side] = byte(); while (b[off::add_side] == 'B' || b[off::add_side] == 'S');
        if (rng_.below(2)) dirty_pad(b, off::add_end);
        return b;
    }

    Bytes bad_pad() {
        const bool add = rng_.below(2) != 0;
        Bytes b = add ? random_add() : random_cx();
        dirty_pad(b, add ? off::add_end : off::cx_end);
        return b;
    }

    Rng rng_;
};

// Idle cycles before each word. Also has its own Rng, so gaps never change
// the message bytes.
class GapMaker {
public:
    GapMaker(std::uint64_t seed, std::uint32_t pct) : rng_(seed ^ 0x6A96A96A96A96A96ull), pct_(pct) {}

    std::uint8_t next() {
        if (pct_ == 0 || rng_.below(100) >= pct_) return 0;
        return static_cast<std::uint8_t>(rng_.range(1, kMaxGap));
    }

private:
    static constexpr std::uint32_t kMaxGap = 8;
    Rng           rng_;
    std::uint32_t pct_;
};

void print_msg(std::size_t n, const Msg& msg) {
    if (const auto* a = std::get_if<AddMsg>(&msg)) {
        std::printf("%6zu  A  id=%-8u %c  %-8.8s  qty=%-6u price=%u.%04u\n", n, a->order_id,
                    static_cast<char>(a->side), a->symbol.data(), a->qty, a->price / 10000,
                    a->price % 10000);
    } else if (const auto* x = std::get_if<CancelMsg>(&msg)) {
        std::printf("%6zu  X  id=%-8u              qty=%u\n", n, x->order_id, x->qty);
    } else if (const auto* e = std::get_if<ExecuteMsg>(&msg)) {
        std::printf("%6zu  E  id=%-8u              qty=%u\n", n, e->order_id, e->qty);
    }
}

[[noreturn]] void usage(const char* why) {
    std::fprintf(stderr, "gen: %s\nusage: gen --seed N --count N --out FILE [--bad-pct N]\n"
                         "           [--gaps FILE [--gap-pct N]] [--print]\n", why);
    std::exit(2);
}

std::uint64_t parse_number(const char* flag, const char* s) {
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s, &end, 10);
    if (end == s || *end != '\0') usage((std::string("bad number for ") + flag).c_str());
    return v;
}

std::uint32_t parse_pct(const char* flag, const char* s) {
    const std::uint64_t v = parse_number(flag, s);
    if (v > 100) usage((std::string(flag) + " must be 0 to 100").c_str());
    return static_cast<std::uint32_t>(v);
}

}  // namespace

int main(int argc, char** argv) {
    std::uint64_t seed = 1;
    std::uint64_t count = 0;
    std::uint32_t bad_pct = 0;
    std::uint32_t gap_pct = 0;
    std::string out;
    std::string gaps;
    bool print = false;
    bool have_count = false;

    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) usage((std::string("missing value for ") + a).c_str());
            return argv[++i];
        };
        if (!std::strcmp(a, "--seed"))       seed = parse_number(a, value());
        else if (!std::strcmp(a, "--count")) { count = parse_number(a, value()); have_count = true; }
        else if (!std::strcmp(a, "--out"))   out = value();
        else if (!std::strcmp(a, "--bad-pct")) bad_pct = parse_pct(a, value());
        else if (!std::strcmp(a, "--gap-pct")) gap_pct = parse_pct(a, value());
        else if (!std::strcmp(a, "--gaps"))    gaps = value();
        else if (!std::strcmp(a, "--print")) print = true;
        else usage((std::string("unknown argument ") + a).c_str());
    }
    if (!have_count) usage("--count is required");
    if (out.empty()) usage("--out is required");
    if (gap_pct != 0 && gaps.empty()) usage("--gap-pct needs --gaps FILE");

    std::ofstream f(out, std::ios::binary);
    if (!f) usage(("cannot open " + out).c_str());

    std::ofstream g;
    if (!gaps.empty()) {
        g.open(gaps, std::ios::binary);
        if (!g) usage(("cannot open " + gaps).c_str());
    }

    Generator gen(seed);
    BadMaker  bad(seed);
    GapMaker  gap(seed, gap_pct);
    std::size_t bad_type = 0, bad_side = 0, bad_pad = 0, gap_words = 0, idle = 0;
    std::size_t adds = 0, cancels = 0, executes = 0;
    for (std::uint64_t n = 0; n < count; ++n) {
        if (g.is_open()) {
            for (std::size_t w = 0; w < kWordsPerMsg; ++w) {
                const std::uint8_t cycles = gap.next();
                g.put(static_cast<char>(cycles));
                gap_words += cycles != 0;
                idle += cycles;
            }
        }
        if (bad.roll(bad_pct)) {
            DecodeStatus why{};
            const Bytes b = bad.make(why);
            f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
            bad_type += why == DecodeStatus::BadType;
            bad_side += why == DecodeStatus::BadSide;
            bad_pad  += why == DecodeStatus::NonZeroPad;
            if (print) std::printf("%6zu  malformed: %s\n", static_cast<std::size_t>(n), status_name(why));
            continue;
        }
        const Msg m = gen.next();
        const Bytes b = encode(m);
        f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
        switch (m.index()) {
        case 0: ++adds; break;
        case 1: ++cancels; break;
        default: ++executes; break;
        }
        if (print) print_msg(static_cast<std::size_t>(n), m);
    }
    f.close();
    if (!f) usage(("write failed for " + out).c_str());
    if (g.is_open()) {
        g.close();
        if (!g) usage(("write failed for " + gaps).c_str());
    }

    std::printf("gen: seed %llu, %llu messages (%zu A, %zu X, %zu E), %llu bytes, %zu orders live at end -> %s\n",
                static_cast<unsigned long long>(seed), static_cast<unsigned long long>(count), adds,
                cancels, executes, static_cast<unsigned long long>(count * kMsgBytes),
                gen.live_orders(), out.c_str());
    // Same format as the golden model's line, so the two can be compared
    std::printf("rejects: BadType=%zu BadSide=%zu NonZeroPad=%zu\n", bad_type, bad_side, bad_pad);
    if (!gaps.empty())
        std::printf("gaps: %zu words delayed, %zu idle cycles -> %s\n", gap_words, idle, gaps.c_str());
    return 0;
}
