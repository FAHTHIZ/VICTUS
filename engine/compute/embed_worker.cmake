# SPDX-License-Identifier: Apache-2.0
file(READ ${INPUT} _hex HEX)
string(LENGTH "${_hex}" _len)
math(EXPR _size "${_len} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
file(WRITE ${OUTPUT} "// Generated from tools/compute/worker/victus_worker.py; do not edit.\n#pragma once\n#include <cstddef>\nstatic const unsigned char kVictusWorker[] = {${_bytes}};\nstatic constexpr std::size_t kVictusWorkerSize = ${_size};\n")
