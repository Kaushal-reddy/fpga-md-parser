# FPGA market-data message parser

Project 1 of my Optiver Career Kickstarter prep. Timeline: Mon 21 Dec to Sat 26 Dec 2026.

A streaming parser in Verilog that takes a byte stream of binary market-data messages (Add, Cancel, Execute), splits it into messages, extracts the fields, and maps each symbol to a small internal id. Every output is checked against a C++ golden model in Verilator. The design is then built in Vivado for the Kria KV260 to get latency and timing numbers.

Status: in progress.

## Goals

- Accept one 64-bit input word per cycle with no stalls (one 24-byte message every 3 cycles), with a fixed, measured latency.
- Match the C++ golden model on every message in directed and random tests.
- Handle back-to-back messages, idle gaps in the stream and malformed input without losing alignment.
- Report latency (cycles and ns), Fmax and resource use from Vivado.

## Message format (draft, to be fixed in `msg.hpp` on day 1)

Fixed-size (24 bytes, zero-padded), big-endian binary messages, loosely modelled on exchange feeds such as ITCH. Every message starts with a 1-byte type.

| Type | Fields |
|---|---|
| `A` Add | order id, side, price, quantity, symbol |
| `X` Cancel | order id, quantity |
| `E` Execute | order id, quantity |

Field widths and the symbol length are set in `msg.hpp` and shared by the generator, the golden model and the RTL parameters.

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

## Plan

| Day | Work | Done when |
|---|---|---|
| Mon 21 Dec | Set up WSL2/Ubuntu, Verilator 5.x, GTKWave, VS Code extensions. Create the repo skeleton. Write `msg.hpp`. Start the C++ generator. | Verilator builds a hello-world module; `msg.hpp` compiles; generator writes a few messages to a file |
| Tue 22 Dec | Finish the generator (random mix, gaps, bad messages). Write the golden model. Write the parser RTL. | Golden model decodes generator output; parser RTL lints clean |
| Wed 23 Dec | Parser smoke test. Verilator compare harness (RTL output against the golden model). | A short stream passes the compare with zero mismatches |
| Thu 24 Dec | Symbol table, top level, hazard test (back-to-back messages, same symbol twice in a row). | Top passes the compare with the symbol table in the path |
| Fri 25 Dec | Directed tests. Random runs with idle gaps and malformed messages. | All directed tests pass; a long random run passes |
| Sat 26 Dec | Vivado run on the KV260: latency, Fmax, resources. Write up results. Push to GitHub. Read Ethernet/IP/UDP header formats for Project 2. | Numbers in `results/`, this README updated, repo public |

If it slips past 26 Dec: ship the parser without the symbol table, and add the table after applying on 10 Jan.

## Results

To be filled in on 26 Dec.

| Metric | Value |
|---|---|
| Latency (cycles) | |
| Latency (ns) | |
| Fmax | |
| LUTs / FFs / BRAM | |

## How to run

To be filled in once the harness exists.
