// Toolchain check: drives the counter, checks its value and writes a waveform.
#include <cstdio>
#include <memory>

#include "Vcounter.h"
#include "verilated.h"
#include "verilated_fst_c.h"

int main(int argc, char** argv) {
    auto ctx = std::make_unique<VerilatedContext>();
    ctx->commandArgs(argc, argv);
    ctx->traceEverOn(true);
    auto dut = std::make_unique<Vcounter>(ctx.get());
    auto trace = std::make_unique<VerilatedFstC>();
    dut->trace(trace.get(), 99);
    trace->open("build/hello/counter.fst");

    auto tick = [&] {
        dut->clk = 0; dut->eval(); trace->dump(ctx->time()); ctx->timeInc(1);
        dut->clk = 1; dut->eval(); trace->dump(ctx->time()); ctx->timeInc(1);
    };

    dut->rst = 1; dut->en = 0;
    tick(); tick();
    dut->rst = 0; dut->en = 1;
    const int cycles = 20;
    for (int i = 0; i < cycles; ++i) tick();
    dut->en = 0;
    tick(); tick();  // count must hold while en is low

    trace->close();
    dut->final();
    if (dut->count != cycles) {
        std::printf("FAIL: count = %u, expected %d\n", dut->count, cycles);
        return 1;
    }
    std::printf("PASS: count = %u after %d enabled cycles\n", dut->count, cycles);
    return 0;
}
