# SPDX-License-Identifier: Apache-2.0
# gamut-compute: headless CLI for remote and local compute jobs (ADR-0508).
add_executable(gamut_compute_cli gamut_compute.cpp)
set_target_properties(gamut_compute_cli PROPERTIES OUTPUT_NAME gamut-compute)
target_link_libraries(gamut_compute_cli PRIVATE GAMUT::Compute GAMUT::Core)
gamut_configure_target(gamut_compute_cli)
