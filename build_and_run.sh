#!/bin/bash
set -e
cd "$(dirname "$0")"
make clean
make -j$(nproc)
./start_qemu.sh > output.md
