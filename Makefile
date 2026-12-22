VERILATOR ?= verilator
VFLAGS    := --cc --exe --build --trace-fst -Wall -j 0
BUILD     := build

.PHONY: all hello hello-wave clean

all: hello

# Toolchain check: build and run the counter, writing build/hello/counter.fst
hello:
	@mkdir -p $(BUILD)/hello/obj
	$(VERILATOR) $(VFLAGS) --Mdir $(BUILD)/hello/obj --top-module counter \
		$(CURDIR)/rtl/hello/counter.sv $(CURDIR)/tb/hello/tb_counter.cpp -o Vcounter
	$(BUILD)/hello/obj/Vcounter

hello-wave: hello
	gtkwave $(BUILD)/hello/counter.fst

clean:
	rm -rf $(BUILD)
