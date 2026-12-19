#pragma once

#include <span>

namespace c4 {

// tests/data/race_two_lap.input, embedded at build time so --self-test also
// runs from an installed package: an earned normal-input two-lap route to Results.
extern const std::span<const unsigned char> self_test_route;

} // namespace c4
