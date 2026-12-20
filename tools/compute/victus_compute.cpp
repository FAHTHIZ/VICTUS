// SPDX-License-Identifier: Apache-2.0
// victus-compute: headless command-line front end for victus::compute (ADR-0508). The same
// commands are available as `victus compute ...`. See docs/REMOTE_COMPUTE.md.
#include "victus/compute/compute.hpp"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    return victus::compute::run_cli(std::vector<std::string>(argv + 1, argv + argc), std::cout, std::cerr);
}
