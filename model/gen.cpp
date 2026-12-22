// Market-data stream generator.
//
// Writes a binary file of 24-byte messages (see include/msg.hpp) that the
// golden model and the RTL testbench both read. Every message is valid:
// Cancels and Executes only refer to orders that are still live, and never
// for more than the order's remaining quantity.
//
// Idle gaps and malformed messages are added on day 2 (see the README plan).
//
// Usage: gen --seed N --count N --out FILE [--print]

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
    std::fprintf(stderr, "gen: %s\nusage: gen --seed N --count N --out FILE [--print]\n", why);
    std::exit(2);
}

std::uint64_t parse_number(const char* flag, const char* s) {
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s, &end, 10);
    if (end == s || *end != '\0') usage((std::string("bad number for ") + flag).c_str());
    return v;
}

}  // namespace

int main(int argc, char** argv) {
    std::uint64_t seed = 1;
    std::uint64_t count = 0;
    std::string out;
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
        else if (!std::strcmp(a, "--print")) print = true;
        else usage((std::string("unknown argument ") + a).c_str());
    }
    if (!have_count) usage("--count is required");
    if (out.empty()) usage("--out is required");

    std::ofstream f(out, std::ios::binary);
    if (!f) usage(("cannot open " + out).c_str());

    Generator gen(seed);
    std::size_t adds = 0, cancels = 0, executes = 0;
    for (std::uint64_t n = 0; n < count; ++n) {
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

    std::printf("gen: seed %llu, %llu messages (%zu A, %zu X, %zu E), %llu bytes, %zu orders live at end -> %s\n",
                static_cast<unsigned long long>(seed), static_cast<unsigned long long>(count), adds,
                cancels, executes, static_cast<unsigned long long>(count * kMsgBytes),
                gen.live_orders(), out.c_str());
    return 0;
}
