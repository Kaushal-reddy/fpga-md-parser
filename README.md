# FPGA market-data message parser

A streaming parser in Verilog that takes a byte stream of binary market-data messages (Add, Cancel, Execute), splits it into messages, extracts the fields, and maps each symbol to a small internal id. Every output is checked against a C++ golden model in Verilator. The design is then built in Vivado for the Kria KV260 to get latency and timing numbers.

Status: in progress.

## Goals

- Accept one 64-bit input word per cycle with no stalls (one 24-byte message every 3 cycles), with a fixed, measured latency.
- Match the C++ golden model on every message in directed and random tests.
- Handle back-to-back messages, idle gaps in the stream and malformed input without losing alignment.
- Report latency (cycles and ns), Fmax and resource use from Vivado.

## Message format (`include/msg.hpp`)

Fixed-size (24 bytes, zero-padded), big-endian binary messages, loosely modelled on exchange feeds such as ITCH. Every message starts with a 1-byte ASCII type. The parser receives one 64-bit word per cycle, so each message is 3 words. Because every message is the same size, a malformed message never knocks the stream out of alignment.

| Type | Layout (byte offset: field, length) |
|---|---|
| `A` Add | 0: type 1, 1: order id 4, 5: side 1 (`B`/`S`), 6: price 4, 10: quantity 4, 14: symbol 8, 22: padding 2 |
| `X` Cancel | 0: type 1, 1: order id 4, 5: quantity 4, 9: padding 15 |
| `E` Execute | 0: type 1, 1: order id 4, 5: quantity 4, 9: padding 15 |

Prices are unsigned ticks with 4 implied decimals (1 000 000 = 100.0000). Symbols are 8 ASCII characters, space-padded. A message is rejected if its type is unknown, an Add's side is not `B` or `S`, or any padding byte is non-zero. The offsets in `msg.hpp` are explicit constants, not packed structs, so the generator, the golden model and the RTL all use the same numbers.

## Structure

```
.
├── include/msg.hpp        # message layouts, shared constants
├── model/                 # C++ generator and golden model
├── rtl/                   # parser, symbol table, top
├── tb/                    # Verilator harness and tests
├── vivado/                # build script and constraints for the KV260
└── results/               # latency, timing and resource numbers
```

## Toolchain

- WSL2 with Ubuntu
- Verilator 5.x, GTKWave
- VS Code (Verilog and C++ extensions)
- Vivado, KV260 target, for synthesis and timing at the end

## Results

To be filled in after the Vivado run.

| Metric | Value |
|---|---|
| Latency (cycles) | |
| Latency (ns) | |
| Fmax | |
| LUTs / FFs / BRAM | |

## How to run

Needs Ubuntu (or WSL2) with `verilator gtkwave g++ make zlib1g-dev`.

```bash
make test         # everything below
make hello        # Verilator toolchain check (counter + waveform)
make msg-test     # message format: byte positions, round trips, rejects
make gen-test     # generator: same seed = same bytes, 100k messages all valid
make golden-test  # golden model: hand-worked messages, reject counts match the generator
make lint         # parser RTL, all Verilator warnings on (not part of make test yet)
make gen-sample   # 10 messages printed as text and as hex
```

Generator on its own: `build/model/gen --seed 1 --count 1000 --out stream.bin [--bad-pct 10] [--gaps stream.gaps --gap-pct 20] [--print]`. The gaps file holds one byte per 64-bit word: the idle cycles to insert before it.

Golden model on its own: `build/model/golden stream.bin` prints one record per message.
