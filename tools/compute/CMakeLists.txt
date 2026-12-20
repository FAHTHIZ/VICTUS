# SPDX-License-Identifier: Apache-2.0
# victus-compute: headless CLI for remote and local compute jobs (ADR-0508).
add_executable(victus_compute_cli victus_compute.cpp)
set_target_properties(victus_compute_cli PROPERTIES OUTPUT_NAME victus-compute)
target_link_libraries(victus_compute_cli PRIVATE VICTUS::Compute VICTUS::Core)
victus_configure_target(victus_compute_cli)
