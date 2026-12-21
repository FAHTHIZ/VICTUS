# SPDX-License-Identifier: Apache-2.0
# `victus merge` (ADR-0578): clean three-way scene merge, a conflict with --prefer and --report,
# the line-merge fallback for non-JSON input, and `victus merge install` as a git merge driver
# that resolves a real `git merge` of two branches editing one scene. No GPU needed.
#   cmake -DVICTUS_CLI=<victus> -DWORK=<dir> -P merge_smoke.cmake
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

set(head "{\"format\": \"victus.scene\", \"version\": 1, \"name\": \"Level\", \"entities\": [")
set(cam_base "{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000001\", \"name\": \"Camera\", \"components\": {\"Camera\": {\"fov_y\": 60}}}")
set(cam_ours "{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000001\", \"name\": \"Camera\", \"components\": {\"Camera\": {\"fov_y\": 75}}}")
set(player_base "{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000002\", \"name\": \"Player\", \"components\": {}}")
set(player_theirs "{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000002\", \"name\": \"Hero\", \"components\": {}}")
set(sun "{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000004\", \"name\": \"Sun\", \"components\": {}}")
file(WRITE "${WORK}/base.vscene" "${head}${cam_base}, ${player_base}]}")
file(WRITE "${WORK}/ours.vscene" "${head}${cam_ours}, ${player_base}]}")
file(WRITE "${WORK}/theirs.vscene" "${head}${cam_base}, ${player_theirs}, ${sun}]}")

execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/ours.vscene" "${WORK}/theirs.vscene"
                        --output "${WORK}/merged.vscene" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "merged cleanly")
    message(FATAL_ERROR "clean merge failed (${rc}):\n${out}\n${err}")
endif()
file(READ "${WORK}/merged.vscene" merged)
if(NOT merged MATCHES "\"fov_y\": 75" OR NOT merged MATCHES "\"Hero\"" OR NOT merged MATCHES "\"Sun\"")
    message(FATAL_ERROR "merged scene lacks a change:\n${merged}")
endif()

# Both sides change the camera's field of view: a conflict, exit 1, ours kept, report written.
file(WRITE "${WORK}/theirs2.vscene" "${head}{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000001\", \"name\": \"Camera\", \"components\": {\"Camera\": {\"fov_y\": 90}}}, ${player_base}]}")
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/ours.vscene" "${WORK}/theirs2.vscene"
                        --output "${WORK}/conflict.vscene" --report "${WORK}/report.json" --name scenes/level.vscene
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 1 OR NOT err MATCHES "scenes/level.vscene has 1 conflict" OR NOT err MATCHES "components.Camera.fov_y: both changed")
    message(FATAL_ERROR "conflict not reported (${rc}):\n${out}\n${err}")
endif()
file(READ "${WORK}/conflict.vscene" merged)
file(READ "${WORK}/report.json" report)
if(NOT merged MATCHES "\"fov_y\": 75" OR NOT report MATCHES "victus.merge_report")
    message(FATAL_ERROR "conflict output wrong:\n${merged}\n${report}")
endif()
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/ours.vscene" "${WORK}/theirs2.vscene"
                        --output "${WORK}/theirs_won.vscene" --prefer theirs RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
file(READ "${WORK}/theirs_won.vscene" merged)
if(NOT rc EQUAL 1 OR NOT merged MATCHES "\"fov_y\": 90")
    message(FATAL_ERROR "--prefer theirs did not keep theirs (${rc}):\n${merged}")
endif()

# Different formats cannot merge; bad options are usage errors.
file(WRITE "${WORK}/mat.vmat" "{\"format\": \"victus.material\"}")
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/ours.vscene" "${WORK}/mat.vmat" --dry-run
                RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(NOT rc EQUAL 2)
    message(FATAL_ERROR "merging a scene with a material should exit 2, got ${rc}")
endif()
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/ours.vscene" "${WORK}/theirs.vscene" --prefer mine
                RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
if(NOT rc EQUAL 2)
    message(FATAL_ERROR "--prefer mine should exit 2, got ${rc}")
endif()

find_program(GIT git)
if(NOT GIT)
    message(STATUS "git not found: skipping the text fallback and merge driver checks")
    return()
endif()

# Not JSON: git's line merge with markers.
file(WRITE "${WORK}/b.txt" "one\ntwo\n")
file(WRITE "${WORK}/o.txt" "one\nours\n")
file(WRITE "${WORK}/t.txt" "one\ntheirs\n")
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/b.txt" "${WORK}/o.txt" "${WORK}/t.txt" --output "${WORK}/m.txt"
                RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
file(READ "${WORK}/m.txt" text)
if(NOT rc EQUAL 1 OR NOT text MATCHES "<<<<<<< ours" OR NOT err MATCHES "falling back to a line merge")
    message(FATAL_ERROR "text fallback wrong (${rc}):\n${text}\n${err}")
endif()

# A real git merge through the installed driver.
set(repo "${WORK}/repo")
file(MAKE_DIRECTORY "${repo}/scenes")
function(git)
    execute_process(COMMAND "${GIT}" -c user.name=VICTUS -c user.email=ci@victus.invalid -c init.defaultBranch=main ${ARGN}
                    WORKING_DIRECTORY "${repo}" RESULT_VARIABLE grc OUTPUT_VARIABLE gout ERROR_VARIABLE gerr)
    set(GIT_RC ${grc} PARENT_SCOPE)
    set(GIT_OUT "${gout}${gerr}" PARENT_SCOPE)
endfunction()
git(init -q)
execute_process(COMMAND "${VICTUS_CLI}" merge install "${repo}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT out MATCHES "registered the VICTUS merge driver")
    message(FATAL_ERROR "merge install failed (${rc}):\n${out}\n${err}")
endif()
file(READ "${repo}/.gitattributes" attrs)
if(NOT attrs MATCHES "\\*\\.vscene merge=victus")
    message(FATAL_ERROR ".gitattributes lacks the scene pattern:\n${attrs}")
endif()
execute_process(COMMAND "${VICTUS_CLI}" merge install "${repo}" OUTPUT_VARIABLE out ERROR_QUIET)
if(NOT out MATCHES "kept .gitattributes")
    message(FATAL_ERROR "second install rewrote .gitattributes:\n${out}")
endif()
# Pretty-printed; ours edits the Player's components on the line after theirs renames it, so a
# line merge would conflict and only the driver resolves it.
set(player_ours "{\"uuid\": \"aaaaaaaa-0000-0000-0000-000000000002\", \"name\": \"Player\", \"components\": {\"Rotator\": {\"degrees_per_second\": 90}}}")
file(WRITE "${WORK}/ours_git.vscene" "${head}${cam_base}, ${player_ours}]}")
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/base.vscene" "${WORK}/base.vscene"
                        --output "${repo}/scenes/level.vscene" OUTPUT_QUIET)
git(add -A)
git(commit -q -m base)
git(checkout -q -b theirs)
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/base.vscene" "${WORK}/theirs.vscene"
                        --output "${repo}/scenes/level.vscene" OUTPUT_QUIET)
git(commit -q -am theirs)
git(checkout -q main)
execute_process(COMMAND "${VICTUS_CLI}" merge "${WORK}/base.vscene" "${WORK}/base.vscene" "${WORK}/ours_git.vscene"
                        --output "${repo}/scenes/level.vscene" OUTPUT_QUIET)
git(commit -q -am ours)
git(merge -q --no-edit theirs)
if(NOT GIT_RC EQUAL 0)
    message(FATAL_ERROR "git merge through the VICTUS driver failed:\n${GIT_OUT}")
endif()
file(READ "${repo}/scenes/level.vscene" merged)
if(NOT merged MATCHES "\"Rotator\"" OR NOT merged MATCHES "\"Hero\"" OR NOT merged MATCHES "\"Sun\"" OR merged MATCHES "<<<<<<<")
    message(FATAL_ERROR "git merge result wrong:\n${merged}")
endif()
message(STATUS "victus merge smoke passed")
