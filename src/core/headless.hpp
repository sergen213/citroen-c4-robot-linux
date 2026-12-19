#pragma once

#include "assets/GpuImage.hpp"
#include "core/settings.hpp"

namespace c4 {

// Native gameplay without window, GPU or audio device (--headless).
int run_headless(const Settings& settings);
// Scripted gameplay checks with measured results written to settings.self_test (--self-test).
int run_self_test(const Settings& settings);
// Restart/menu soak with per-cycle memory and object counts written to settings.soak (--soak).
int run_soak(const Settings& settings);
// Developer validation modes; each prints one JSON report on stdout and returns 0 only on a measured pass.
int run_validate_physics(const Settings& settings);    // --validate-physics (headless)
int run_validate_animation(const Settings& settings);  // --validate-animation (headless)
int run_validate_renderer(const Settings& settings);   // --validate-renderer (needs a display)
int run_benchmark(const Settings& settings);           // --benchmark (needs a display)
// Cold source texture context for runs without a device: the 16384/mip cap every
// recorded windowed backend reports, which prepares at 4096 like windowed play.
assets::GpuImageRuntimeContext headless_gpu_context();

} // namespace c4
