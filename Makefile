VERILATOR ?= verilator
VFLAGS    := --cc --exe --build --trace-fst -Wall -j 0
CXX       ?= g++
CXXFLAGS  := -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -Iinclude
BUILD     := build

.PHONY: all test hello hello-wave msg-test gen gen-sample gen-test golden golden-test lint clean

all: test

# Every check that exists so far
test: hello msg-test gen-test golden-test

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
# in a long stream decodes and refers only to live orders. The checksum pins
# seed 42, so new generator options cannot quietly change the default stream.
GEN_SHA := 8365fa01ca444f23403948ee40430c49e1b0518ca2a0d5cf9bae2415b136af10

gen-test: $(BUILD)/model/gen $(BUILD)/model/check_stream
	$(BUILD)/model/gen --seed 42 --count 100000 --out $(BUILD)/gen_a.bin
	$(BUILD)/model/gen --seed 42 --count 100000 --out $(BUILD)/gen_b.bin
	$(BUILD)/model/gen --seed 43 --count 100000 --out $(BUILD)/gen_c.bin
	cmp $(BUILD)/gen_a.bin $(BUILD)/gen_b.bin
	! cmp -s $(BUILD)/gen_a.bin $(BUILD)/gen_c.bin
	echo "$(GEN_SHA)  $(BUILD)/gen_a.bin" | sha256sum -c -
	$(BUILD)/model/check_stream $(BUILD)/gen_a.bin
	$(BUILD)/model/gen --seed 42 --count 100000 --bad-pct 10 --out $(BUILD)/mix_a.bin
	$(BUILD)/model/gen --seed 42 --count 100000 --bad-pct 10 --gap-pct 20 \
		--gaps $(BUILD)/mix_b.gaps --out $(BUILD)/mix_b.bin
	cmp $(BUILD)/mix_a.bin $(BUILD)/mix_b.bin
	test $$(stat -c %s $(BUILD)/mix_b.gaps) -eq 300000
	$(BUILD)/model/check_stream $(BUILD)/mix_a.bin --allow-bad
	@echo "gen-test: PASS"

# ---- Golden model (model/golden.hpp) ---------------------------------------------

$(BUILD)/model/golden: model/golden.cpp model/golden.hpp include/msg.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $< -o $@

$(BUILD)/model/test_golden: model/test_golden.cpp model/golden.hpp include/msg.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $< -o $@

golden: $(BUILD)/model/golden

# Hand-worked messages, then a long mixed stream: the model must reject exactly
# what the generator broke, reason by reason
golden-test: $(BUILD)/model/gen $(BUILD)/model/golden $(BUILD)/model/test_golden
	$(BUILD)/model/test_golden
	$(BUILD)/model/gen --seed 7 --count 100000 --bad-pct 10 --out $(BUILD)/gold.bin | grep '^rejects' > $(BUILD)/want.txt
	$(BUILD)/model/golden $(BUILD)/gold.bin > $(BUILD)/gold.txt
	test $$(grep -vc '^rejects' $(BUILD)/gold.txt) -eq 100000
	grep '^rejects' $(BUILD)/gold.txt | diff $(BUILD)/want.txt -
	@echo "golden-test: PASS"

# ---- Parser RTL ------------------------------------------------------------------

lint:
	$(VERILATOR) --lint-only -Wall --top-module parser rtl/parser.sv

clean:
	rm -rf $(BUILD)
