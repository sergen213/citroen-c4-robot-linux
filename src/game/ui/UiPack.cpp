#include "UiPack.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace c4::ui {
namespace {
[[noreturn]] void invalid(const std::string& reason) {
    throw std::runtime_error("UI pack manifest: " + reason);
}

// Strict reader for the flat pack manifest: objects, arrays, strings, numbers,
// true/false/null. No JSON library exists in the project.
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type{Type::Null};
    double number{};
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;
    const Json* find(std::string_view key) const {
        for (const auto& [name, value] : members) if (name == key) return &value;
        return nullptr;
    }
};

class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}
    Json document() {
        auto value = parse(0);
        skip();
        if (at_ != text_.size()) invalid("trailing data");
        return value;
    }
private:
    std::string_view text_;
    std::size_t at_{};
    void skip() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\n' ||
                                      text_[at_] == '\r' || text_[at_] == '\t')) ++at_;
    }
    char peek() {
        skip();
        if (at_ >= text_.size()) invalid("unexpected end");
        return text_[at_];
    }
    void expect(char c) {
        if (peek() != c) invalid(std::string("expected '") + c + "' at byte " + std::to_string(at_));
        ++at_;
    }
    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (at_ >= text_.size()) invalid("unterminated string");
            const char c = text_[at_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) invalid("control character in string");
            if (c != '\\') { out.push_back(c); continue; }
            if (at_ >= text_.size()) invalid("truncated escape");
            switch (const char e = text_[at_++]) {
            case '"': case '\\': case '/': out.push_back(e); break;
            case 'n': out.push_back('\n'); break;
            case 't': out.push_back('\t'); break;
            default: invalid("unsupported escape"); // Pack names are plain ASCII.
            }
        }
    }
    Json parse(int depth) {
        if (depth > 16) invalid("nesting too deep");
        Json value;
        const char c = peek();
        if (c == '{') {
            value.type = Json::Type::Object;
            ++at_;
            if (peek() == '}') { ++at_; return value; }
            while (true) {
                auto key = string();
                expect(':');
                value.members.emplace_back(std::move(key), parse(depth + 1));
                if (peek() == ',') { ++at_; continue; }
                expect('}');
                return value;
            }
        }
        if (c == '[') {
            value.type = Json::Type::Array;
            ++at_;
            if (peek() == ']') { ++at_; return value; }
            while (true) {
                value.items.push_back(parse(depth + 1));
                if (peek() == ',') { ++at_; continue; }
                expect(']');
                return value;
            }
        }
        if (c == '"') { value.type = Json::Type::String; value.text = string(); return value; }
        for (const std::string_view word : {"true", "false", "null"}) {
            if (text_.substr(at_, word.size()) == word) {
                at_ += word.size();
                value.type = word == "null" ? Json::Type::Null : Json::Type::Bool;
                return value;
            }
        }
        const auto begin = at_;
        while (at_ < text_.size() && std::string_view("+-.0123456789eE").find(text_[at_]) != std::string_view::npos) ++at_;
        if (begin == at_) invalid("unexpected character at byte " + std::to_string(at_));
        const std::string number(text_.substr(begin, at_ - begin));
        char* end = nullptr;
        value.number = std::strtod(number.c_str(), &end);
        if (end != number.c_str() + number.size() || !std::isfinite(value.number)) invalid("malformed number");
        value.type = Json::Type::Number;
        return value;
    }
};

const std::string& text_field(const Json& object, std::string_view key) {
    const auto* value = object.find(key);
    if (!value || value->type != Json::Type::String || value->text.empty())
        invalid("entry field '" + std::string(key) + "' must be a non-empty string");
    return value->text;
}
std::uint32_t positive_field(const Json& value, std::string_view key) {
    if (value.type != Json::Type::Number || value.number < 1 || value.number > 16384 ||
        value.number != std::floor(value.number))
        invalid("field '" + std::string(key) + "' must be an integer in [1, 16384]");
    return static_cast<std::uint32_t>(value.number);
}

class Sha256 { // FIPS 180-4
public:
    void update(std::span<const std::uint8_t> bytes) {
        total_ += bytes.size();
        for (const auto byte : bytes) {
            block_[used_++] = byte;
            if (used_ == 64) { compress(); used_ = 0; }
        }
    }
    std::string hex() {
        const std::uint64_t bits = total_ * 8;
        block_[used_++] = 0x80;
        if (used_ > 56) { std::fill(block_.begin() + used_, block_.end(), 0); compress(); used_ = 0; }
        std::fill(block_.begin() + used_, block_.begin() + 56, 0);
        for (int i = 0; i < 8; ++i) block_[56 + i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
        compress();
        static constexpr char digits[] = "0123456789abcdef";
        std::string text;
        text.reserve(64);
        for (const auto word : state_)
            for (int shift = 28; shift >= 0; shift -= 4) text.push_back(digits[(word >> shift) & 15]);
        return text;
    }
private:
    std::array<std::uint32_t, 8> state_{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_{};
    std::uint64_t total_{};
    static std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void compress() {
        static constexpr std::uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
            0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
            0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
            0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
            0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
            0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
            0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
            0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(block_[4 * i]) << 24) | (std::uint32_t(block_[4 * i + 1]) << 16) |
                   (std::uint32_t(block_[4 * i + 2]) << 8) | std::uint32_t(block_[4 * i + 3]);
        for (int i = 16; i < 64; ++i) {
            const auto s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const auto s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        auto [a, b, c, d, e, f, g, h] = state_;
        for (int i = 0; i < 64; ++i) {
            const auto t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const auto t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }
};

// Output pixel i covers input [i*ratio, (i+1)*ratio); weights are overlaps.
struct Tap { std::uint32_t first, count; std::size_t weights; };
std::vector<Tap> area_taps(std::uint32_t in, std::uint32_t out, std::vector<float>& weights) {
    std::vector<Tap> taps(out);
    const double ratio = double(in) / double(out);
    for (std::uint32_t i = 0; i < out; ++i) {
        const double begin = i * ratio, end = (i + 1) * ratio;
        const auto first = static_cast<std::uint32_t>(begin);
        const auto last = std::min(in, static_cast<std::uint32_t>(std::ceil(end)));
        taps[i] = {first, last - first, weights.size()};
        for (auto x = first; x < last; ++x)
            weights.push_back(static_cast<float>(std::min(end, x + 1.0) - std::max(begin, double(x))));
    }
    return taps;
}
} // namespace

UiPack::UiPack(std::filesystem::path directory) : directory_(std::move(directory)) {
    const auto manifest = directory_ / "manifest.json";
    std::ifstream in(manifest, std::ios::binary);
    if (!in) invalid("cannot open " + manifest.string());
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const auto root = Reader(text).document();
    const auto* format = root.find("format");
    const auto* version = root.find("version");
    const auto* entries = root.find("entries");
    if (root.type != Json::Type::Object || !format || format->text != "c4-ui-pack" ||
        !version || version->type != Json::Type::Number || version->number != 1 ||
        !entries || entries->type != Json::Type::Array)
        invalid("expected {\"format\":\"c4-ui-pack\",\"version\":1,\"entries\":[...]}");
    for (const auto& item : entries->items) {
        if (item.type != Json::Type::Object) invalid("entries must be objects");
        UiPackEntry entry;
        const auto& name = text_field(item, "name");
        entry.original_sha256 = text_field(item, "original_sha256");
        if (entry.original_sha256.size() != 64 ||
            entry.original_sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
            invalid(name + ": original_sha256 must be 64 lowercase hex digits");
        const auto* size = item.find("original_size");
        if (!size || size->type != Json::Type::Array || size->items.size() != 2)
            invalid(name + ": original_size must be [width, height]");
        entry.original_width = positive_field(size->items[0], "original_size");
        entry.original_height = positive_field(size->items[1], "original_size");
        const auto* scale = item.find("scale");
        if (!scale) invalid(name + ": missing scale");
        entry.scale = positive_field(*scale, "scale");
        if (entry.scale > 8) invalid(name + ": scale must be in [1, 8]");
        const std::filesystem::path restored = text_field(item, "restored");
        for (const auto& part : restored)
            if (part == ".." || restored.is_absolute())
                invalid(name + ": restored path must stay inside the pack");
        entry.restored = directory_ / restored;
        if (!entries_.emplace(name, std::move(entry)).second) invalid("duplicate entry " + name);
    }
}

std::optional<std::filesystem::path> UiPack::environment_directory() {
    const char* value = std::getenv("C4_UI_PACK");
    if (!value || !*value) return std::nullopt;
    return std::filesystem::path(value);
}

const UiPackEntry* UiPack::find(std::string_view name) const {
    const auto found = entries_.find(name);
    return found == entries_.end() ? nullptr : &found->second;
}

std::string sha256_hex(std::span<const std::uint8_t> bytes) {
    Sha256 hash;
    hash.update(bytes);
    return hash.hex();
}

assets::GpuImage enhanced_gpu_image(const assets::Image& restored, std::uint32_t logical_width,
                                    std::uint32_t logical_height, float factor,
                                    std::uint32_t maximum_dimension) {
    if (!logical_width || !logical_height || restored.face_count != 1 ||
        restored.width < logical_width || restored.height < logical_height ||
        restored.rgba.size() != std::size_t(restored.width) * restored.height * 4)
        throw std::runtime_error("UI pack: restored image is smaller than or malformed for its original");
    const double max_factor = double(restored.width) / logical_width;
    double scale = std::clamp(double(factor), 1.0, max_factor);
    if (maximum_dimension)
        scale = std::min(scale, double(maximum_dimension) / std::max(logical_width, logical_height));
    scale = std::max(scale, 1.0);
    std::uint32_t width = restored.width, height = restored.height;
    if (scale < max_factor) {
        width = std::max(logical_width, static_cast<std::uint32_t>(std::lround(logical_width * scale)));
        height = std::max(logical_height, static_cast<std::uint32_t>(std::lround(logical_height * scale)));
    }
    assets::GpuImage out;
    out.width = width;
    out.height = height;
    out.format = assets::GpuImageFormat::Rgba8Unorm;
    out.source_format = restored.source_format;
    out.source_bits_per_pixel = 32;
    out.source_alpha_known = out.source_alpha_flag = true;
    // A restoration is never bit-identical source GPU parity.
    out.implementation_precision_fallback = true;
    const std::size_t bytes = std::size_t(width) * height * 4;
    out.levels.push_back({width, height, 0, bytes, std::size_t(width) * 4, bytes});
    out.runtime = assets::GpuImageRuntimeInfo{logical_width, logical_height, logical_width, logical_height,
                                              width, height, 1, 1, 0};
    out.runtime->original_padding_known = false;
    if (width == restored.width && height == restored.height) {
        out.texels = restored.rgba;
        return out;
    }
    // Alpha-weighted area reduction: color never bleeds from transparent texels;
    // fully transparent outputs keep the unweighted mean (packs bleed RGB there).
    out.texels.resize(bytes);
    std::vector<float> wx, wy;
    const auto tx = area_taps(restored.width, width, wx);
    const auto ty = area_taps(restored.height, height, wy);
    std::vector<float> row(std::size_t(width) * 8);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::fill(row.begin(), row.end(), 0.0f);
        for (std::uint32_t j = 0; j < ty[y].count; ++j) {
            const float weight_y = wy[ty[y].weights + j];
            const auto* source = restored.rgba.data() + std::size_t(ty[y].first + j) * restored.width * 4;
            for (std::uint32_t x = 0; x < width; ++x) {
                float* acc = row.data() + std::size_t(x) * 8;
                for (std::uint32_t i = 0; i < tx[x].count; ++i) {
                    const auto* p = source + std::size_t(tx[x].first + i) * 4;
                    const float w = weight_y * wx[tx[x].weights + i];
                    const float wa = w * p[3];
                    acc[0] += wa * p[0]; acc[1] += wa * p[1]; acc[2] += wa * p[2]; acc[3] += wa;
                    acc[4] += w * p[0]; acc[5] += w * p[1]; acc[6] += w * p[2]; acc[7] += w;
                }
            }
        }
        auto* target = out.texels.data() + std::size_t(y) * width * 4;
        for (std::uint32_t x = 0; x < width; ++x) {
            const float* acc = row.data() + std::size_t(x) * 8;
            const auto store = [](float value) {
                return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0l, 255l));
            };
            if (acc[3] > 0) {
                for (int c = 0; c < 3; ++c) target[x * 4 + c] = store(acc[c] / acc[3]);
            } else {
                for (int c = 0; c < 3; ++c) target[x * 4 + c] = store(acc[4 + c] / acc[7]);
            }
            target[x * 4 + 3] = store(acc[3] / acc[7]);
        }
    }
    return out;
}

} // namespace c4::ui
