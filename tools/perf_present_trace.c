// LD_PRELOAD present tracer for citroen-c4-robot performance runs (no source changes,
// no overlay). Hooks SDL_GL_SwapWindow (OpenGL) and, through the vkGetInstanceProcAddr
// SDL hands to the runtime, vkAcquireNextImageKHR/vkQueuePresentKHR (Vulkan).
// Per present it records CLOCK_MONOTONIC entry/return and the acquire time spent since
// the previous present; the trace is written once at process exit to
// $C4_PERF_PRESENT_TRACE as little-endian uint64 triples (entry_ns, return_ns, acquire_ns).
// Build: cc -O2 -shared -fPIC -o libc4presenttrace.so tools/perf_present_trace.c -ldl
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

typedef struct { uint64_t entry, ret, acquire; } Record;
enum { CAPACITY = 1 << 21 };
static Record records[CAPACITY];
static uint64_t count, pending_acquire;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static void observe(uint64_t entry, uint64_t ret) {
    if (count < CAPACITY) records[count] = (Record){entry, ret, pending_acquire};
    ++count;
    pending_acquire = 0;
}

__attribute__((destructor)) static void write_trace(void) {
    const char* path = getenv("C4_PERF_PRESENT_TRACE");
    if (!path || !*path) return;
    FILE* file = fopen(path, "wb");
    if (!file) return;
    const uint64_t kept = count < CAPACITY ? count : CAPACITY;
    fwrite(records, sizeof(Record), kept, file);
    fclose(file);
}

// OpenGL ----------------------------------------------------------------------------
typedef struct SDL_Window SDL_Window;
bool SDL_GL_SwapWindow(SDL_Window* window) {
    static bool (*real)(SDL_Window*);
    if (!real) real = (bool (*)(SDL_Window*))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    const uint64_t entry = now_ns();
    const bool result = real(window);
    if (result) observe(entry, now_ns());
    return result;
}

// Vulkan ----------------------------------------------------------------------------
static PFN_vkGetInstanceProcAddr real_gipa;
static PFN_vkGetDeviceProcAddr real_gdpa;
static PFN_vkQueuePresentKHR real_present;
static PFN_vkAcquireNextImageKHR real_acquire;

static VKAPI_ATTR VkResult VKAPI_CALL traced_present(VkQueue queue, const VkPresentInfoKHR* info) {
    const uint64_t entry = now_ns();
    const VkResult result = real_present(queue, info);
    if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) observe(entry, now_ns());
    return result;
}

static VKAPI_ATTR VkResult VKAPI_CALL traced_acquire(VkDevice device, VkSwapchainKHR swapchain,
        uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* index) {
    const uint64_t entry = now_ns();
    const VkResult result = real_acquire(device, swapchain, timeout, semaphore, fence, index);
    pending_acquire += now_ns() - entry;
    return result;
}

static PFN_vkVoidFunction wrap_device_function(const char* name, PFN_vkVoidFunction function) {
    if (!function) return function;
    if (!strcmp(name, "vkQueuePresentKHR")) {
        real_present = (PFN_vkQueuePresentKHR)function;
        return (PFN_vkVoidFunction)traced_present;
    }
    if (!strcmp(name, "vkAcquireNextImageKHR")) {
        real_acquire = (PFN_vkAcquireNextImageKHR)function;
        return (PFN_vkVoidFunction)traced_acquire;
    }
    return function;
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL traced_gdpa(VkDevice device, const char* name) {
    return wrap_device_function(name, real_gdpa(device, name));
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL traced_gipa(VkInstance instance, const char* name) {
    PFN_vkVoidFunction function = real_gipa(instance, name);
    if (function && !strcmp(name, "vkGetDeviceProcAddr")) {
        real_gdpa = (PFN_vkGetDeviceProcAddr)function;
        return (PFN_vkVoidFunction)traced_gdpa;
    }
    return wrap_device_function(name, function);
}

void* SDL_Vulkan_GetVkGetInstanceProcAddr(void) {
    static void* (*real)(void);
    if (!real) real = (void* (*)(void))dlsym(RTLD_NEXT, "SDL_Vulkan_GetVkGetInstanceProcAddr");
    real_gipa = (PFN_vkGetInstanceProcAddr)real();
    return real_gipa ? (void*)traced_gipa : NULL;
}
