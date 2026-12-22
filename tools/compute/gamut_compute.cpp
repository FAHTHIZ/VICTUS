// SPDX-License-Identifier: Apache-2.0
// gamut-compute: headless command-line front end for gamut::compute (ADR-0508). The same
// commands are available as `gamut compute ...`. See docs/REMOTE_COMPUTE.md.
#include "gamut/compute/compute.hpp"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    return gamut::compute::run_cli(std::vector<std::string>(argv + 1, argv + argc), std::cout, std::cerr);
}
