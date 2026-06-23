#!/bin/bash

set -e

TRACE_FLAGS="--trace-depth 3 --trace -DTRACE_ON -CFLAGS '-DTRACE_ON'"
verilator -DBENCH -Wno-fatal --j 12 --timing --top-module tb -cc -exe ${TRACE_FLAGS} ../../../../cell_models.v ../../../../module.gl.v ../src/top.v ../../TestPGM/code.v tb.v bench.cpp
cd obj_dir
make -f Vtb.mk
cd ..
