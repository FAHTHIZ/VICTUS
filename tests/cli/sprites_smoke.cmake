# SPDX-License-Identifier: Apache-2.0
# `victus sprites` (ADR-0496): pack a folder of images into an atlas + .vsheet, then import a
# TexturePacker JSON export. No GPU needed.
#   cmake -DVICTUS_CLI=<victus> -DDATA=<tests/data/sprites> -DWORK=<dir> -P sprites_smoke.cmake
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(run_ok)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "command failed (${rc}): ${ARGN}\n${out}\n${err}")
    endif()
    set(LAST_OUTPUT "${out}" PARENT_SCOPE)
endfunction()

run_ok("${VICTUS_CLI}" sprites pack "${DATA}" --out "${WORK}/atlas.png" --padding 1 --ppu 16)
if(NOT LAST_OUTPUT MATCHES "packed 3 images into .*atlas.png .* 1 clips")
    message(FATAL_ERROR "unexpected pack output:\n${LAST_OUTPUT}")
endif()
if(NOT EXISTS "${WORK}/atlas.png" OR NOT EXISTS "${WORK}/atlas.vsheet")
    message(FATAL_ERROR "pack did not write atlas.png + atlas.vsheet")
endif()
file(READ "${WORK}/atlas.vsheet" sheet)
if(NOT sheet MATCHES "\"walk\"")
    message(FATAL_ERROR "atlas.vsheet lacks the walk clip:\n${sheet}")
endif()
foreach(name walk_0 walk_1 idle)
    if(NOT sheet MATCHES "\"${name}\"")
        message(FATAL_ERROR "atlas.vsheet lacks frame ${name}:\n${sheet}")
    endif()
endforeach()

run_ok("${VICTUS_CLI}" sprites import "${DATA}/hero.json" --out "${WORK}/hero.vsheet")
if(NOT LAST_OUTPUT MATCHES "imported 2 frames and 1 clips")
    message(FATAL_ERROR "unexpected import output:\n${LAST_OUTPUT}")
endif()

# Errors are reported, not crashes.
execute_process(COMMAND "${VICTUS_CLI}" sprites pack "${WORK}/missing" --out "${WORK}/x.png" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
    message(FATAL_ERROR "packing a missing folder succeeded")
endif()
execute_process(COMMAND "${VICTUS_CLI}" sprites import "${DATA}/hero.json" --out "${WORK}/x.txt" RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(rc EQUAL 0)
    message(FATAL_ERROR "import to a non-.vsheet path succeeded")
endif()
message(STATUS "victus sprites: pack + import OK")
