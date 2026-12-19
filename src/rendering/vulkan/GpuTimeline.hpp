#pragma once

#include "VulkanDispatch.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace c4::rendering {

// Per-pass GPU timestamps for one frame command buffer. mark(label) closes the
// span that began at the previous mark; completed frames feed per-label samples.
// Opt-in (C4_VULKAN_GPU_PASSES=1): each bottom-of-pipe timestamp drains the GPU
// between passes, which costs about 0.15 ms per frame in Original.
class GpuTimeline {
public:
    static constexpr std::uint32_t capacity = 64;
    struct Pass { std::string name; std::uint64_t median_ns{}, p95_ns{}, total_ns{}, frames{}; };

    void create(VkDevice device, std::uint32_t timestamp_bits, float period) {
        const char* requested = std::getenv("C4_VULKAN_GPU_PASSES");
        if (!timestamp_bits || !requested || !*requested || std::string_view(requested) == "0") return;
        device_ = device; period_ = period;
        mask_ = timestamp_bits == 64 ? UINT64_MAX : (std::uint64_t(1) << timestamp_bits) - 1;
        VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        info.queryType = VK_QUERY_TYPE_TIMESTAMP; info.queryCount = capacity;
        if (vkCreateQueryPool(device, &info, nullptr, &pool_) != VK_SUCCESS) pool_ = VK_NULL_HANDLE;
    }
    void destroy() noexcept {
        if (pool_) vkDestroyQueryPool(device_, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
    }
    void begin(VkCommandBuffer command) {
        recorded_ = 0;
        if (!pool_) return;
        vkCmdResetQueryPool(command, pool_, 0, capacity);
        vkCmdWriteTimestamp(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, pool_, 0);
        labels_[recorded_++] = "start";
    }
    void mark(VkCommandBuffer command, const char* label) {
        if (!pool_ || !recorded_ || recorded_ >= capacity) return;
        vkCmdWriteTimestamp(command, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool_, recorded_);
        labels_[recorded_++] = label;
    }
    // After the frame fence: attribute each span to the label that closed it.
    void completed() {
        if (!pool_ || recorded_ < 2) { recorded_ = 0; return; }
        std::array<std::uint64_t, capacity> values{};
        if (vkGetQueryPoolResults(device_, pool_, 0, recorded_, recorded_ * sizeof(std::uint64_t), values.data(),
                sizeof(std::uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) { recorded_ = 0; return; }
        std::array<std::uint64_t, capacity> frame{};
        for (std::uint32_t i = 1; i < recorded_; ++i) {
            const auto ns = std::uint64_t(double((values[i] - values[i - 1]) & mask_) * period_);
            auto& series = find(labels_[i]);
            frame[std::size_t(&series - samples_.data())] += ns;
        }
        for (std::size_t i = 0; i < samples_.size(); ++i) {
            auto& series = samples_[i];
            series.values[series.count++ % series.values.size()] = frame[i];
            series.total += frame[i];
        }
        recorded_ = 0;
    }
    std::vector<Pass> passes() const {
        std::vector<Pass> result;
        for (const auto& series : samples_) {
            const auto count = std::min<std::size_t>(series.count, series.values.size());
            if (!count) continue;
            std::vector<std::uint64_t> sorted(series.values.begin(), series.values.begin() + std::ptrdiff_t(count));
            std::sort(sorted.begin(), sorted.end());
            result.push_back({series.name, sorted[count / 2], sorted[std::min(count - 1, count * 95 / 100)],
                              series.total, series.count});
        }
        return result;
    }

private:
    struct Series { std::string name; std::array<std::uint64_t, 1024> values{}; std::size_t count{}; std::uint64_t total{}; };
    Series& find(const char* label) {
        for (auto& series : samples_) if (series.name == label) return series;
        samples_.push_back({label, {}, 0, 0});
        // A pass first seen now has no earlier samples; earlier frames count as zero.
        return samples_.back();
    }
    VkDevice device_{};
    VkQueryPool pool_{};
    std::uint64_t mask_{};
    float period_{};
    std::uint32_t recorded_{};
    std::array<const char*, capacity> labels_{};
    std::vector<Series> samples_;
};

} // namespace c4::rendering
