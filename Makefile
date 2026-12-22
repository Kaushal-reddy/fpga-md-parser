VERILATOR ?= verilator
VFLAGS    := --cc --exe --build --trace-fst -Wall -j 0
CXX       ?= g++
CXXFLAGS  := -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -Iinclude
BUILD     := build

.PHONY: all test hello hello-wave msg-test gen gen-sample gen-test clean

all: test

# Every check that exists so far
test: hello msg-test gen-test

# ---- Toolchain check ----------------------------------------------------------

# Build and run the counter, writing build/hello/counter.fst
hello:
	@mkdir -p $(BUILD)/hello/obj
	$(VERILATOR) $(VFLAGS) --Mdir $(BUILD)/hello/obj --top-module counter \
		$(CURDIR)/rtl/hello/counter.sv $(CURDIR)/tb/hello/tb_counter.cpp -o Vcounter
	$(BUILD)/hello/obj/Vcounter

hello-wave: hello
	gtkwave $(BUILD)/hello/counter.fst

# ---- Message format (include/msg.hpp) -----------------------------------------

$(BUILD)/model/test_msg: model/test_msg.cpp include/msg.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $< -o $@

msg-test: $(BUILD)/model/test_msg
	$<

# ---- Generator (model/gen.cpp) -------------------------------------------------

$(BUILD)/model/gen: model/gen.cpp include/msg.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD)/model/check_stream: model/check_stream.cpp include/msg.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $< -o $@

gen: $(BUILD)/model/gen

# Ten messages, printed as text and as hex (one 24-byte message per line)
gen-sample: $(BUILD)/model/gen
	$< --seed 1 --count 10 --out $(BUILD)/sample.bin --print
	xxd -c 24 -g 8 $(BUILD)/sample.bin

# Same seed gives identical bytes; a different seed does not; every message
# in a long stream decodes and refers only to live orders
gen-test: $(BUILD)/model/gen $(BUILD)/model/check_stream
	$(BUILD)/model/gen --seed 42 --count 100000 --out $(BUILD)/gen_a.bin
	$(BUILD)/model/gen --seed 42 --count 100000 --out $(BUILD)/gen_b.bin
	$(BUILD)/model/gen --seed 43 --count 100000 --out $(BUILD)/gen_c.bin
	cmp $(BUILD)/gen_a.bin $(BUILD)/gen_b.bin
	! cmp -s $(BUILD)/gen_a.bin $(BUILD)/gen_c.bin
	$(BUILD)/model/check_stream $(BUILD)/gen_a.bin
	@echo "gen-test: PASS"

clean:
	rm -rf $(BUILD)
