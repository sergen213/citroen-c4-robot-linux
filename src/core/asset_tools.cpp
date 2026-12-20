#include "core/asset_tools.hpp"

#include "assets/Animation.hpp"
#include "assets/Assets.hpp"
#include "assets/Resources.hpp"
#include "assets/World.hpp"
#include "audio/Audio.hpp"
#include "game/Ghost.hpp"
#include "game/ui/MenuVideo.hpp"
#include "rendering/Material.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace c4 {
namespace {
namespace fs = std::filesystem;

// ---------------------------------------------------------------- text encoding

// Length of the strictly valid UTF-8 sequence at text[i], or zero.
std::size_t utf8_length(std::string_view text, std::size_t i) noexcept {
    const auto lead = static_cast<unsigned char>(text[i]);
    if (lead < 0x80) return 1;
    std::size_t length;
    char32_t code, minimum;
    if (lead >= 0xc2 && lead <= 0xdf) { length = 2; code = lead & 0x1f; minimum = 0x80; }
    else if ((lead & 0xf0) == 0xe0) { length = 3; code = lead & 0x0f; minimum = 0x800; }
    else if (lead >= 0xf0 && lead <= 0xf4) { length = 4; code = lead & 0x07; minimum = 0x10000; }
    else return 0;
    if (text.size() - i < length) return 0;
    for (std::size_t k = 1; k < length; ++k) {
        const auto next = static_cast<unsigned char>(text[i + k]);
        if ((next & 0xc0) != 0x80) return 0;
        code = (code << 6) | (next & 0x3f);
    }
    if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return 0;
    return length;
}

// Windows-1254 (Turkish) code page, the original game's legacy encoding.
// Bytes the code page leaves undefined map to U+FFFD.
char32_t cp1254(unsigned char byte) noexcept {
    static constexpr char32_t high[32] = {
        0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
        0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd, 0xfffd, 0xfffd,
        0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
        0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0xfffd, 0xfffd, 0x0178};
    if (byte < 0x80) return byte;
    if (byte < 0xa0) return high[byte - 0x80];
    switch (byte) {
    case 0xd0: return 0x011e; case 0xdd: return 0x0130; case 0xde: return 0x015e;
    case 0xf0: return 0x011f; case 0xfd: return 0x0131; case 0xfe: return 0x015f;
    default: return byte;
    }
}

// ---------------------------------------------------------------- JSON writer

// Always emits valid UTF-8 JSON: valid UTF-8 passes through, any other byte is
// decoded as CP1254 and written as a \u escape. Non-finite numbers become null.
class Json {
public:
    explicit Json(std::ostream& out) : out_(out) {}

    void begin_object() { open('{'); }
    void end_object() { close('}'); }
    void begin_array() { open('['); }
    void end_array() { close(']'); }
    // Containers opened inline keep all nested elements on one line.
    void begin_inline_object() { open('{'); inline_from(); }
    void begin_inline_array() { open('['); inline_from(); }

    Json& key(std::string_view name) {
        element();
        string(name);
        out_ << ": ";
        pending_key_ = true;
        return *this;
    }
    void null() { element(); out_ << "null"; }
    void value(std::string_view text) { element(); string(text); }
    void value(const std::string& text) { value(std::string_view(text)); }
    void value(const char* text) { value(std::string_view(text)); }
    void value(bool flag) { element(); out_ << (flag ? "true" : "false"); }
    template<class Number>
        requires ((std::is_integral_v<Number> && !std::is_same_v<Number, bool>) ||
                  std::is_floating_point_v<Number>)
    void value(Number number) {
        element();
        if constexpr (std::is_floating_point_v<Number>) {
            if (!std::isfinite(number)) { out_ << "null"; return; }
        }
        char buffer[64];
        const auto result = std::to_chars(buffer, buffer + sizeof buffer, number);
        if (result.ec != std::errc{}) throw std::runtime_error("cannot format JSON number");
        out_.write(buffer, result.ptr - buffer);
    }
    template<class Value> void field(std::string_view name, const Value& v) { key(name); value(v); }
    void path_field(std::string_view name, const std::string& text) {
        key(name);
        if (text.empty()) null(); else value(text);
    }
    template<class Number> void numbers(std::span<const Number> list) {
        begin_inline_array();
        for (const auto number : list) value(number);
        end_array();
    }
    template<class Number, std::size_t N> void numbers(const std::array<Number, N>& list) {
        numbers(std::span<const Number>(list));
    }

private:
    std::ostream& out_;
    std::vector<bool> empty_;
    std::size_t inline_depth_{std::numeric_limits<std::size_t>::max()};
    bool pending_key_{};

    void inline_from() {
        if (inline_depth_ == std::numeric_limits<std::size_t>::max()) inline_depth_ = empty_.size();
    }
    void separator() {
        if (empty_.size() >= inline_depth_) { out_ << ' '; return; }
        indent();
    }
    void indent() {
        out_ << '\n';
        for (std::size_t i = 0; i < empty_.size(); ++i) out_ << "  ";
    }
    void element() {
        if (pending_key_) { pending_key_ = false; return; }
        if (empty_.empty()) return;
        if (!empty_.back()) out_ << ',';
        empty_.back() = false;
        separator();
    }
    void open(char bracket) {
        element();
        out_ << bracket;
        empty_.push_back(true);
    }
    void close(char bracket) {
        const bool empty = empty_.back();
        const bool inline_container = empty_.size() >= inline_depth_;
        if (empty_.size() == inline_depth_) inline_depth_ = std::numeric_limits<std::size_t>::max();
        empty_.pop_back();
        if (!empty) {
            if (inline_container) out_ << ' ';
            else indent();
        }
        out_ << bracket;
        if (empty_.empty()) out_ << '\n';
    }
    void escaped(char32_t code) {
        static constexpr char hex[] = "0123456789abcdef";
        const auto unit = [&](unsigned value) {
            const char text[] = {'\\', 'u', hex[(value >> 12) & 15], hex[(value >> 8) & 15],
                                 hex[(value >> 4) & 15], hex[value & 15]};
            out_.write(text, sizeof text);
        };
        if (code >= 0x10000) {
            code -= 0x10000;
            unit(0xd800 + (code >> 10));
            unit(0xdc00 + (code & 0x3ff));
        } else {
            unit(code);
        }
    }
    void string(std::string_view text) {
        out_ << '"';
        std::size_t i = 0;
        while (i < text.size()) {
            const auto byte = static_cast<unsigned char>(text[i]);
            const auto length = utf8_length(text, i);
            if (length == 0) { escaped(cp1254(byte)); ++i; continue; }
            if (length == 1) {
                if (byte == '"') out_ << "\\\"";
                else if (byte == '\\') out_ << "\\\\";
                else if (byte < 0x20 || byte == 0x7f) escaped(byte);
                else out_.put(static_cast<char>(byte));
            } else {
                out_.write(text.data() + i, static_cast<std::streamsize>(length));
            }
            i += length;
        }
        out_ << '"';
    }
};

// ---------------------------------------------------------------- SHA-256 (FIPS 180-4)

class Sha256 {
public:
    void update(std::span<const std::uint8_t> bytes) {
        total_ += bytes.size();
        while (!bytes.empty()) {
            if (used_ == 0 && bytes.size() >= 64) {
                compress(bytes.data());
                bytes = bytes.subspan(64);
                continue;
            }
            const auto count = std::min(bytes.size(), 64 - used_);
            std::copy_n(bytes.begin(), count, block_.begin() + used_);
            used_ += count;
            bytes = bytes.subspan(count);
            if (used_ == 64) { compress(block_.data()); used_ = 0; }
        }
    }
    std::string hex() {
        const std::uint64_t bits = total_ * 8;
        block_[used_++] = 0x80;
        if (used_ > 56) {
            std::fill(block_.begin() + used_, block_.end(), 0);
            compress(block_.data());
            used_ = 0;
        }
        std::fill(block_.begin() + used_, block_.begin() + 56, 0);
        for (int i = 0; i < 8; ++i) block_[56 + i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
        compress(block_.data());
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
    void compress(const std::uint8_t* block) {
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
            w[i] = (std::uint32_t(block[4 * i]) << 24) | (std::uint32_t(block[4 * i + 1]) << 16) |
                   (std::uint32_t(block[4 * i + 2]) << 8) | std::uint32_t(block[4 * i + 3]);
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

std::string file_sha256(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("cannot open " + path.string());
    Sha256 hash;
    std::vector<std::uint8_t> buffer(1u << 20);
    while (input) {
        input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
        const auto count = static_cast<std::size_t>(input.gcount());
        hash.update(std::span(buffer.data(), count));
    }
    if (!input.eof()) throw std::runtime_error("cannot read " + path.string());
    return hash.hex();
}

// ---------------------------------------------------------------- manifest JSON reader

// Minimal strict reader for tools/original-assets.json (objects, arrays, strings,
// integers, literals); there is no JSON library in the project.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object } type{Type::Null};
    bool flag{};
    double number{};
    std::string text;
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;
    const JsonValue* find(std::string_view name) const {
        for (const auto& [key, value] : members) if (key == name) return &value;
        return nullptr;
    }
};

class JsonReader {
public:
    explicit JsonReader(std::string_view text) : text_(text) {}
    JsonValue document() {
        auto value = parse();
        skip();
        if (at_ != text_.size()) fail("trailing data");
        return value;
    }

private:
    std::string_view text_;
    std::size_t at_{};
    int depth_{};

    [[noreturn]] void fail(const std::string& why) const {
        throw std::runtime_error("manifest JSON " + why + " at byte " + std::to_string(at_));
    }
    void skip() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\n' || text_[at_] == '\r' || text_[at_] == '\t'))
            ++at_;
    }
    bool literal(std::string_view word) {
        if (text_.substr(at_, word.size()) != word) return false;
        at_ += word.size();
        return true;
    }
    unsigned hex4() {
        if (text_.size() - at_ < 4) fail("truncated escape");
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[at_++];
            value <<= 4;
            if (c >= '0' && c <= '9') value |= unsigned(c - '0');
            else if (c >= 'a' && c <= 'f') value |= unsigned(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= unsigned(c - 'A' + 10);
            else fail("invalid escape");
        }
        return value;
    }
    static void append_utf8(std::string& out, char32_t code) {
        if (code < 0x80) out.push_back(static_cast<char>(code));
        else if (code < 0x800) {
            out.push_back(static_cast<char>(0xc0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else if (code < 0x10000) {
            out.push_back(static_cast<char>(0xe0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        } else {
            out.push_back(static_cast<char>(0xf0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        }
    }
    std::string string() {
        ++at_; // opening quote
        std::string out;
        while (true) {
            if (at_ >= text_.size()) fail("unterminated string");
            const char c = text_[at_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) fail("control character in string");
            if (c != '\\') { out.push_back(c); continue; }
            if (at_ >= text_.size()) fail("truncated escape");
            switch (text_[at_++]) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                char32_t code = hex4();
                if (code >= 0xd800 && code <= 0xdbff) {
                    if (!literal("\\u")) fail("unpaired surrogate");
                    const auto low = hex4();
                    if (low < 0xdc00 || low > 0xdfff) fail("unpaired surrogate");
                    code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                } else if (code >= 0xdc00 && code <= 0xdfff) {
                    fail("unpaired surrogate");
                }
                append_utf8(out, code);
                break;
            }
            default: fail("invalid escape");
            }
        }
    }
    JsonValue parse() {
        skip();
        if (at_ >= text_.size()) fail("unexpected end");
        if (++depth_ > 32) fail("nesting too deep");
        JsonValue value;
        const char c = text_[at_];
        if (c == '{') {
            value.type = JsonValue::Type::Object;
            ++at_;
            skip();
            if (at_ < text_.size() && text_[at_] == '}') ++at_;
            else while (true) {
                skip();
                if (at_ >= text_.size() || text_[at_] != '"') fail("expected member name");
                auto name = string();
                skip();
                if (at_ >= text_.size() || text_[at_++] != ':') fail("expected ':'");
                value.members.emplace_back(std::move(name), parse());
                skip();
                if (at_ < text_.size() && text_[at_] == ',') { ++at_; continue; }
                if (at_ < text_.size() && text_[at_] == '}') { ++at_; break; }
                fail("expected ',' or '}'");
            }
        } else if (c == '[') {
            value.type = JsonValue::Type::Array;
            ++at_;
            skip();
            if (at_ < text_.size() && text_[at_] == ']') ++at_;
            else while (true) {
                value.items.push_back(parse());
                skip();
                if (at_ < text_.size() && text_[at_] == ',') { ++at_; continue; }
                if (at_ < text_.size() && text_[at_] == ']') { ++at_; break; }
                fail("expected ',' or ']'");
            }
        } else if (c == '"') {
            value.type = JsonValue::Type::String;
            value.text = string();
        } else if (literal("true")) {
            value.type = JsonValue::Type::Bool;
            value.flag = true;
        } else if (literal("false")) {
            value.type = JsonValue::Type::Bool;
        } else if (literal("null")) {
        } else {
            const auto begin = text_.data() + at_;
            const auto result = std::from_chars(begin, text_.data() + text_.size(), value.number);
            if (result.ec != std::errc{} || result.ptr == begin) fail("invalid value");
            value.type = JsonValue::Type::Number;
            at_ += static_cast<std::size_t>(result.ptr - begin);
        }
        --depth_;
        return value;
    }
};

// ---------------------------------------------------------------- paths and kinds

std::string lowercase(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string extension_of(std::string_view name) {
    const auto dot = name.rfind('.');
    const auto slash = name.find_last_of("/:");
    if (dot == std::string_view::npos || (slash != std::string_view::npos && slash > dot)) return {};
    return lowercase(name.substr(dot + 1));
}

std::string stem_of(std::string_view name) {
    const auto slash = name.find_last_of("/:");
    auto base = slash == std::string_view::npos ? name : name.substr(slash + 1);
    return lowercase(base.substr(0, base.rfind('.')));
}

std::array<char, 5> loose_prefix(const fs::path& path) {
    std::array<char, 5> prefix{};
    std::ifstream input(path, std::ios::binary);
    if (input) input.read(prefix.data(), prefix.size());
    return prefix;
}

bool is_wrs3(std::span<const char> prefix) {
    return prefix.size() >= 4 && std::memcmp(prefix.data(), "WRS3", 4) == 0;
}
bool is_bmesh(std::span<const char> prefix) {
    return prefix.size() >= 5 && std::memcmp(prefix.data(), "bmesh", 5) == 0;
}

// Content kind by extension; .rc4/.wrs payloads are identified by signature or role name.
std::string_view kind_of(std::string_view name, std::span<const char> prefix) {
    const auto extension = extension_of(name);
    if (extension == "dds" || extension == "tga" || extension == "bmp" || extension == "pcx" ||
        extension == "png" || extension == "jpg" || extension == "jpeg") return "image";
    if (extension == "mdl") return "model";
    if (extension == "hmp") return "terrain";
    if (extension == "wmb") return "world";
    if (extension == "wav" || extension == "ogg") return "audio";
    if (extension == "wmv" || extension == "avi" || extension == "mpg") return "video";
    if (extension == "wdl" || extension == "fx" || extension == "txt" || extension == "htm" ||
        extension == "html" || extension == "c" || extension == "h" || extension == "ini") return "text";
    if (extension == "raw") return "palette";
    if (extension == "exe" || extension == "dll") return "executable";
    if (extension == "wdf") return "engine-definition";
    if (extension == "ttf" || extension == "fnt" || extension == "fon") return "font";
    if (extension == "rc4" || extension == "wrs") {
        if (is_wrs3(prefix)) return "archive";
        if (is_bmesh(prefix)) return "mesh";
        const auto stem = stem_of(name);
        if (stem == "rca0" || stem == "rca1") return "gamma";
        if (stem == "bhlt") return "ghost"; // Original ghost codec (game/Ghost.hpp).
    }
    return "other";
}

// ---------------------------------------------------------------- examination

enum class Status { Loaded, Unsupported, Malformed };
std::string_view status_name(Status status) {
    switch (status) {
    case Status::Loaded: return "loaded";
    case Status::Unsupported: return "unsupported";
    case Status::Malformed: return "malformed";
    }
    return "malformed";
}

using Fact = std::variant<std::uint64_t, double, bool, std::string, std::vector<std::string>>;
struct Examination {
    std::string kind;
    Status status{Status::Unsupported};
    std::string decoder; // Real decoder entry point, empty when none exists.
    std::string message; // Unsupported reason or decoder error.
    std::vector<std::pair<std::string, Fact>> facts;
    void fact(std::string name, Fact value) { facts.emplace_back(std::move(name), std::move(value)); }
};

std::string_view image_format_name(assets::ImageSourceFormat format) {
    switch (format) {
    case assets::ImageSourceFormat::Dds: return "dds";
    case assets::ImageSourceFormat::Tga: return "tga";
    case assets::ImageSourceFormat::Bmp: return "bmp";
    case assets::ImageSourceFormat::ModelSkin: return "model-skin";
    case assets::ImageSourceFormat::Png: return "png";
    case assets::ImageSourceFormat::Unknown: break;
    }
    return "unknown";
}

std::string model_format(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 4) return "unknown";
    std::string signature(reinterpret_cast<const char*>(bytes.data()), 4);
    return signature;
}

void model_facts(Examination& result, const assets::Model& model, std::span<const std::uint8_t> bytes) {
    std::uint64_t vertices = 0, source_vertices = 0, triangles = 0, frames = 0, skins = 0, clips = 0;
    std::vector<std::string> clip_names;
    for (const auto& group : model.groups) {
        vertices += group.mesh.vertices.size();
        source_vertices += group.source_vertices.size();
        triangles += group.mesh.indices.size() / 3;
        frames += group.frames.size();
        skins += group.skins.size();
        clips += group.clips.size();
        for (const auto& clip : group.clips) clip_names.push_back(clip.name);
    }
    result.fact("format", model_format(bytes));
    result.fact("groups", std::uint64_t(model.groups.size()));
    result.fact("vertices", vertices);
    result.fact("source_vertices", source_vertices);
    result.fact("triangles", triangles);
    result.fact("frames", frames);
    result.fact("skins", skins);
    result.fact("clips", clips);
    result.fact("clip_names", std::move(clip_names));
    // decode_model rejects MDL7 bone tables and bone-driven frames; decoded models have none.
    result.fact("bones", std::uint64_t{0});
}

// path is a loose file or archive::member; name is used for kind detection.
Examination examine(const fs::path& path, std::string_view name, std::span<const char> prefix, bool loose) {
    Examination result;
    result.kind = kind_of(name, prefix);
    const auto extension = extension_of(name);
    const auto& kind = result.kind;
    const auto unsupported = [&](std::string why) {
        result.status = Status::Unsupported;
        result.message = std::move(why);
        return result;
    };
    if (kind == "image" && extension != "dds" && extension != "tga" && extension != "bmp")
        return unsupported("no native " + lowercase(extension) + " image decoder");
    if (kind == "terrain") return unsupported("no native HMP terrain decoder");
    if (kind == "palette") return unsupported("raw palette files have no native consumer");
    if (kind == "executable") return unsupported("Windows binary; not loaded by the native port");
    if (kind == "engine-definition") return unsupported("Acknex WDF engine definition; no native decoder");
    if (kind == "font") return unsupported("no native font decoder");
    if (kind == "other") return unsupported("no native decoder for this file type");
    if (kind == "video" && (!loose || extension != "wmv"))
        return unsupported("native video decoding is limited to the loose menu WMV");
    if (kind == "archive" && !loose) return unsupported("nested archives are not mounted by the native port");
    try {
        if (kind == "image") {
            result.decoder = "c4::assets::load_image";
            const auto image = assets::load_image(path);
            result.fact("width", std::uint64_t(image.width));
            result.fact("height", std::uint64_t(image.height));
            result.fact("faces", std::uint64_t(image.face_count));
            result.fact("source_format", std::string(image_format_name(image.source_format)));
            result.fact("source_bits_per_pixel", std::uint64_t(image.source_bits_per_pixel));
            result.fact("mip_levels", std::uint64_t(image.mip_levels.size() + 1));
            if (image.source_alpha_known) result.fact("source_alpha_flag", image.source_alpha_flag);
        } else if (kind == "model") {
            result.decoder = "c4::assets::decode_model";
            const auto bytes = assets::read_resource(path);
            const auto model = assets::decode_model(bytes);
            model_facts(result, model, bytes);
        } else if (kind == "world") {
            result.decoder = "c4::assets::parse_world";
            const auto bytes = assets::read_resource(path);
            std::optional<assets::WorldScene> scene;
            std::string refused;
            try {
                scene = assets::parse_world(bytes);
            } catch (const std::exception& error) {
                refused = error.what();
            }
            if (scene) {
                result.fact("object_count", std::uint64_t(scene->object_count));
                result.fact("entities", std::uint64_t(scene->entities.size()));
                result.fact("compiler_version", double(scene->compiler_version));
                result.fact("has_palette", scene->has_palette);
            } else {
                // A WMB parse_world refuses counts as loaded only when it is a block
                // level the read-only block decoder fully validates; otherwise the
                // parse_world refusal decides the status.
                assets::BlockLevel level;
                try {
                    level = assets::inspect_block_level(bytes);
                } catch (const std::exception& error) {
                    throw std::runtime_error(refused + "; block level: " + error.what());
                }
                result.kind = "world (block level, not drawn by original)";
                result.decoder = "c4::assets::inspect_block_level";
                const auto records = [&](unsigned list) { return std::uint64_t(level.sections[list].records); };
                result.fact("object_count", std::uint64_t(level.object_count));
                result.fact("entities", std::uint64_t{0});
                result.fact("compiler_version", double(level.compiler_version));
                result.fact("has_palette", level.has_palette);
                result.fact("info_flags", std::uint64_t(level.info_flags));
                result.fact("sun_azimuth", double(level.sun_azimuth));
                result.fact("sun_elevation", double(level.sun_elevation));
                result.fact("planes", records(1));
                result.fact("vertices", records(3));
                result.fact("pvs_bytes", records(4));
                result.fact("nodes", records(5));
                result.fact("texinfo", records(6));
                result.fact("faces", records(7));
                result.fact("hull_nodes", records(9));
                result.fact("leafs", records(10));
                result.fact("leaf_faces", records(11));
                result.fact("edges", records(12));
                result.fact("face_edges", records(13));
                result.fact("models", records(14));
                std::vector<std::string> textures;
                for (const auto& texture : level.textures)
                    textures.push_back(texture.name + " " + std::to_string(texture.width) + "x" +
                                       std::to_string(texture.height) + " type " + std::to_string(texture.type));
                result.fact("textures", std::move(textures));
                constexpr const char* axes[] = {"x", "y", "z"};
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    result.fact(std::string("bounds_min_") + axes[axis], double(level.bounds_min[axis]));
                    result.fact(std::string("bounds_max_") + axes[axis], double(level.bounds_max[axis]));
                }
            }
        } else if (kind == "audio") {
            result.decoder = "c4::audio::load_clip";
            const auto clip = audio::load_clip(path);
            result.fact("sample_rate", std::uint64_t(clip->sample_rate));
            result.fact("channels", std::uint64_t(clip->channels));
            result.fact("frames", std::uint64_t(clip->frames()));
            result.fact("seconds", clip->seconds());
        } else if (kind == "video") {
            result.decoder = "c4::ui::MenuVideo";
            ui::MenuVideo video(path);
            assets::Image frame;
            const bool decoded = video.update(0, frame);
            if (!decoded || frame.width != video.width() || frame.height != video.height())
                throw std::runtime_error("first video frame was not decoded");
            result.fact("width", std::uint64_t(video.width()));
            result.fact("height", std::uint64_t(video.height()));
            result.fact("first_frame_decoded", true);
        } else if (kind == "text") {
            result.decoder = "text encoding check (UTF-8, CP1254)";
            const auto bytes = assets::read_resource(path);
            const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            bool ascii = true, utf8 = true;
            std::uint64_t lines = text.empty() ? 0 : 1;
            for (std::size_t i = 0; i < text.size();) {
                const auto byte = static_cast<unsigned char>(text[i]);
                if (byte == 0) throw std::runtime_error("NUL byte at offset " + std::to_string(i));
                if (byte == '\n' && i + 1 < text.size()) ++lines;
                if (byte >= 0x80) ascii = false;
                const auto length = utf8_length(text, i);
                if (length == 0) { utf8 = false; break; }
                i += length;
            }
            std::string encoding = ascii ? "ascii" : utf8 ? "utf-8" : "cp1254";
            if (!utf8) {
                for (std::size_t i = 0; i < text.size(); ++i) {
                    const auto byte = static_cast<unsigned char>(text[i]);
                    if (byte == 0) throw std::runtime_error("NUL byte at offset " + std::to_string(i));
                    if (cp1254(byte) == 0xfffd) {
                        char hex[8];
                        std::snprintf(hex, sizeof hex, "0x%02x", byte);
                        throw std::runtime_error(std::string("byte ") + hex + " at offset " +
                                                 std::to_string(i) + " is invalid in UTF-8 and CP1254");
                    }
                }
            }
            result.fact("encoding", std::move(encoding));
            result.fact("lines", lines);
        } else if (kind == "archive") {
            result.decoder = "c4::assets::list_resources";
            const auto entries = assets::list_resources(path);
            std::uint64_t packed = 0, unpacked = 0;
            for (const auto& entry : entries) { packed += entry.packed_size; unpacked += entry.size; }
            result.fact("members", std::uint64_t(entries.size()));
            result.fact("packed_bytes", packed);
            result.fact("unpacked_bytes", unpacked);
        } else if (kind == "mesh") {
            result.decoder = "c4::assets::load_mesh";
            const auto mesh = assets::load_mesh(path);
            result.fact("vertices", std::uint64_t(mesh.vertices.size()));
            result.fact("triangles", std::uint64_t(mesh.indices.size() / 3));
        } else if (kind == "gamma") {
            result.decoder = "c4::rendering::decode_original_gamma";
            const auto bytes = assets::read_resource(path);
            (void)rendering::decode_original_gamma(bytes, 0);
            result.fact("lut_bytes_used", std::uint64_t{1024});
        } else if (kind == "ghost") {
            result.decoder = "c4::game::parse_ghost";
            const auto bytes = assets::read_resource(path);
            const auto track = game::parse_ghost(
                std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
            result.fact("name", track.name);
            result.fact("records", std::uint64_t(track.records.size()));
            result.fact("record_seconds", double(track.record_ticks.to_float()) / 16.0);
        } else {
            return unsupported("no native decoder for this file type");
        }
        result.status = Status::Loaded;
    } catch (const std::exception& error) {
        // Decoders state explicitly when valid input uses a feature they do not
        // implement; that is a decoder limitation, not a malformed original file.
        result.message = error.what();
        result.status = result.message.find("unsupported") != std::string::npos ? Status::Unsupported
                                                                                : Status::Malformed;
        result.facts.clear();
    }
    return result;
}

void write_fact(Json& json, const Fact& fact) {
    std::visit([&](const auto& value) {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, std::vector<std::string>>) {
            json.begin_inline_array();
            for (const auto& item : value) json.value(item);
            json.end_array();
        } else {
            json.value(value);
        }
    }, fact);
}

// ---------------------------------------------------------------- inventory

struct LooseFile {
    std::string relative; // generic, relative to game_dir
    fs::path path;
    std::uint64_t size{};
    std::array<char, 5> prefix{};
};

std::vector<LooseFile> loose_files(const fs::path& root) {
    std::vector<LooseFile> files;
    for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
        if (!it->is_regular_file()) continue;
        LooseFile file;
        file.path = it->path();
        // Lexical: symlinked files keep their in-tree path instead of their target's.
        file.relative = file.path.lexically_relative(root).generic_string();
        file.size = it->file_size();
        file.prefix = loose_prefix(file.path);
        files.push_back(std::move(file));
    }
    std::sort(files.begin(), files.end(),
              [](const LooseFile& a, const LooseFile& b) { return a.relative < b.relative; });
    return files;
}

fs::path member_path(const fs::path& archive, std::string_view member) {
    return fs::path(archive.string() + "::" + std::string(member));
}

// Resolves PATH or ARCHIVE::MEMBER relative to the game directory.
fs::path resolve_asset(const fs::path& root, const fs::path& requested) {
    const auto text = requested.string();
    const auto separator = text.find("::");
    const fs::path container = root / text.substr(0, separator);
    if (!fs::is_regular_file(container)) throw std::runtime_error("asset not found: " + requested.string());
    return separator == std::string::npos ? container : member_path(container, text.substr(separator + 2));
}

std::string display(const fs::path& root, const fs::path& path) {
    const auto text = path.string();
    const auto prefix = root.string() + "/";
    return text.starts_with(prefix) ? text.substr(prefix.size()) : text;
}

double seconds_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// ---------------------------------------------------------------- tools

int list_assets(const Settings& settings, Json& json) {
    const auto& root = settings.game_dir;
    const auto files = loose_files(root);
    struct Listed { const LooseFile* file; std::vector<assets::Entry> entries; std::string error; };
    std::vector<Listed> archives;
    std::size_t members = 0;
    for (const auto& file : files) {
        if (kind_of(file.relative, file.prefix) != "archive") continue;
        Listed listed{&file, {}, {}};
        try { listed.entries = assets::list_resources(file.path); }
        catch (const std::exception& error) { listed.error = error.what(); }
        members += listed.entries.size();
        archives.push_back(std::move(listed));
    }
    bool failed = false;
    json.begin_object();
    json.field("tool", "list-assets");
    json.field("game_dir", root.string());
    json.key("counts");
    json.begin_inline_object();
    json.field("loose_files", std::uint64_t(files.size()));
    json.field("archives", std::uint64_t(archives.size()));
    json.field("archive_members", std::uint64_t(members));
    json.end_object();
    json.key("loose_files");
    json.begin_array();
    for (const auto& file : files) {
        json.begin_inline_object();
        json.field("path", file.relative);
        json.field("size", file.size);
        json.field("kind", kind_of(file.relative, file.prefix));
        json.end_object();
    }
    json.end_array();
    json.key("archives");
    json.begin_array();
    for (const auto& archive : archives) {
        json.begin_inline_object();
        json.field("path", archive.file->relative);
        json.field("members", std::uint64_t(archive.entries.size()));
        if (!archive.error.empty()) { json.field("error", archive.error); failed = true; }
        json.end_object();
    }
    json.end_array();
    json.key("archive_members");
    json.begin_array();
    for (const auto& archive : archives) {
        for (const auto& entry : archive.entries) {
            std::span<const char> prefix;
            std::vector<std::uint8_t> bytes;
            const auto extension = extension_of(entry.name);
            if (extension == "rc4" || extension == "wrs") {
                // Member .rc4 payloads are identified by signature, as for loose files.
                bytes = assets::read_resource(member_path(archive.file->path, entry.name));
                prefix = std::span(reinterpret_cast<const char*>(bytes.data()), std::min<std::size_t>(bytes.size(), 5));
            }
            json.begin_inline_object();
            json.field("archive", archive.file->relative);
            json.field("name", entry.name);
            json.field("size", entry.size);
            json.field("packed_size", entry.packed_size);
            json.field("kind", kind_of(entry.name, prefix));
            json.end_object();
        }
    }
    json.end_array();
    json.end_object();
    return failed ? 1 : 0;
}

struct ManifestCheck {
    bool found{};
    fs::path path;
    std::vector<std::string> searched;
    std::string error;
    std::uint64_t expected{}, verified{};
    std::vector<std::string> missing;
    struct Mismatch { std::string path, expected, actual; };
    std::vector<Mismatch> size_mismatch, hash_mismatch;
    std::vector<std::string> unexpected;
    bool passed() const {
        return found && error.empty() && missing.empty() && size_mismatch.empty() && hash_mismatch.empty();
    }
};

// Installed layout: <prefix>/bin/citroen-c4-robot reads
// <prefix>/share/citroen-c4-robot/tools/original-assets.json (CMake install rule).
// Build trees fall back to the source-tree manifest baked in by CMake.
std::vector<fs::path> manifest_candidates() {
    std::vector<fs::path> candidates;
    std::error_code error;
    const auto executable = fs::read_symlink("/proc/self/exe", error);
    if (!error)
        candidates.push_back(executable.parent_path().parent_path() / "share" / "citroen-c4-robot" /
                             "tools" / "original-assets.json");
#ifdef C4_SOURCE_ASSET_MANIFEST
    candidates.emplace_back(C4_SOURCE_ASSET_MANIFEST);
#endif
    return candidates;
}

ManifestCheck check_manifest(const std::vector<LooseFile>& files) {
    ManifestCheck check;
    for (const auto& candidate : manifest_candidates()) {
        check.searched.push_back(candidate.string());
        if (!check.found && fs::is_regular_file(candidate)) { check.found = true; check.path = candidate; }
    }
    if (!check.found) return check;
    try {
        std::ifstream input(check.path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        if (!input.eof() && input.fail()) throw std::runtime_error("cannot read manifest");
        const auto document = JsonReader(text).document();
        const auto* list = document.find("files");
        if (!list || list->type != JsonValue::Type::Array) throw std::runtime_error("manifest has no files array");
        std::map<std::string, const LooseFile*> present;
        for (const auto& file : files) present.emplace(file.relative, &file);
        std::map<std::string, bool> listed;
        for (const auto& item : list->items) {
            const auto* path = item.find("path");
            const auto* size = item.find("size");
            const auto* sha = item.find("sha256");
            if (!path || path->type != JsonValue::Type::String || !path->text.starts_with("app/") ||
                !size || size->type != JsonValue::Type::Number || !sha || sha->type != JsonValue::Type::String)
                throw std::runtime_error("manifest file record is malformed");
            const auto relative = path->text.substr(4);
            listed[relative] = true;
            ++check.expected;
            const auto found = present.find(relative);
            if (found == present.end()) { check.missing.push_back(relative); continue; }
            const auto expected_size = static_cast<std::uint64_t>(size->number);
            if (found->second->size != expected_size) {
                check.size_mismatch.push_back({relative, std::to_string(expected_size),
                                               std::to_string(found->second->size)});
            }
            const auto actual = file_sha256(found->second->path);
            if (actual != sha->text) check.hash_mismatch.push_back({relative, sha->text, actual});
            else if (found->second->size == expected_size) ++check.verified;
        }
        for (const auto& file : files) if (!listed.contains(file.relative)) check.unexpected.push_back(file.relative);
    } catch (const std::exception& error) {
        check.error = error.what();
    }
    return check;
}

int validate_assets(const Settings& settings, Json& json) {
    const auto start = std::chrono::steady_clock::now();
    const auto& root = settings.game_dir;
    const auto files = loose_files(root);
    const auto manifest = check_manifest(files);
    const double manifest_seconds = seconds_since(start);

    struct Item { std::string path; Examination exam; };
    std::vector<Item> items;
    for (const auto& file : files) {
        items.push_back({file.relative, examine(file.path, file.relative, file.prefix, true)});
        if (items.back().exam.kind != "archive" || items.back().exam.status != Status::Loaded) continue;
        for (const auto& entry : assets::list_resources(file.path)) {
            const auto member = member_path(file.path, entry.name);
            std::vector<std::uint8_t> bytes;
            std::span<const char> prefix;
            const auto extension = extension_of(entry.name);
            if (extension == "rc4" || extension == "wrs") {
                try { bytes = assets::read_resource(member); } catch (const std::exception&) {}
                prefix = std::span(reinterpret_cast<const char*>(bytes.data()), std::min<std::size_t>(bytes.size(), 5));
            }
            items.push_back({file.relative + "::" + entry.name, examine(member, entry.name, prefix, false)});
        }
    }
    const double decode_seconds = seconds_since(start) - manifest_seconds;

    struct Counts { std::uint64_t loaded{}, unsupported{}, malformed{}; };
    std::map<std::string, Counts> summary;
    Counts total;
    for (const auto& item : items) {
        auto& counts = summary[item.exam.kind];
        switch (item.exam.status) {
        case Status::Loaded: ++counts.loaded; ++total.loaded; break;
        case Status::Unsupported: ++counts.unsupported; ++total.unsupported; break;
        case Status::Malformed: ++counts.malformed; ++total.malformed; break;
        }
    }
    const bool passed = manifest.passed() && total.malformed == 0;

    json.begin_object();
    json.field("tool", "validate-assets");
    json.field("game_dir", root.string());
    json.field("passed", passed);
    json.field("missing", std::uint64_t(manifest.missing.size()));
    json.field("malformed", total.malformed);
    json.key("manifest");
    json.begin_object();
    json.field("passed", manifest.passed());
    json.field("found", manifest.found);
    json.path_field("path", manifest.path.string());
    json.key("searched");
    json.begin_array();
    for (const auto& path : manifest.searched) json.value(path);
    json.end_array();
    if (!manifest.found) json.field("reason", "original-assets.json manifest not found; hashes not checked");
    if (!manifest.error.empty()) json.field("reason", manifest.error);
    json.field("expected_files", manifest.expected);
    json.field("verified_files", manifest.verified);
    json.key("missing");
    json.begin_array();
    for (const auto& path : manifest.missing) json.value(path);
    json.end_array();
    for (const auto& [name, list] : {std::pair{"size_mismatch", &manifest.size_mismatch},
                                     std::pair{"hash_mismatch", &manifest.hash_mismatch}}) {
        json.key(name);
        json.begin_array();
        for (const auto& mismatch : *list) {
            json.begin_inline_object();
            json.field("path", mismatch.path);
            json.field("expected", mismatch.expected);
            json.field("actual", mismatch.actual);
            json.end_object();
        }
        json.end_array();
    }
    json.key("unexpected");
    json.begin_array();
    for (const auto& path : manifest.unexpected) json.value(path);
    json.end_array();
    json.field("seconds", manifest_seconds);
    json.end_object();

    json.key("decode");
    json.begin_object();
    json.key("totals");
    json.begin_inline_object();
    json.field("assets", std::uint64_t(items.size()));
    json.field("loaded", total.loaded);
    json.field("unsupported", total.unsupported);
    json.field("malformed", total.malformed);
    json.end_object();
    json.key("by_kind");
    json.begin_object();
    for (const auto& [kind, counts] : summary) {
        json.key(kind);
        json.begin_inline_object();
        json.field("loaded", counts.loaded);
        json.field("unsupported", counts.unsupported);
        json.field("malformed", counts.malformed);
        json.end_object();
    }
    json.end_object();
    json.key("items");
    json.begin_array();
    for (const auto& item : items) {
        json.begin_inline_object();
        json.field("path", item.path);
        json.field("kind", item.exam.kind);
        json.field("status", status_name(item.exam.status));
        if (!item.exam.decoder.empty()) json.field("decoder", item.exam.decoder);
        if (!item.exam.message.empty()) json.field(item.exam.status == Status::Malformed ? "error" : "reason",
                                                   item.exam.message);
        json.end_object();
    }
    json.end_array();
    json.field("seconds", decode_seconds);
    json.end_object();
    json.field("seconds", seconds_since(start));
    json.end_object();
    return passed ? 0 : 1;
}

int inspect_asset(const Settings& settings, Json& json) {
    const auto& root = settings.game_dir;
    const auto path = resolve_asset(root, settings.asset_tool_path);
    const auto text = path.string();
    const bool loose = text.find("::") == std::string::npos;
    const auto bytes = assets::read_resource(path);
    Sha256 hash;
    hash.update(bytes);
    const auto name = loose ? text : text.substr(text.find("::") + 2);
    const std::span<const char> prefix(reinterpret_cast<const char*>(bytes.data()), std::min<std::size_t>(bytes.size(), 5));
    const auto exam = examine(path, name, prefix, loose);
    json.begin_object();
    json.field("tool", "inspect-asset");
    json.field("path", display(root, path));
    json.field("kind", exam.kind);
    json.field("size", std::uint64_t(bytes.size()));
    if (!loose) {
        const auto archive = fs::path(text.substr(0, text.find("::")));
        for (const auto& entry : assets::list_resources(archive))
            if (entry.name == name) json.field("packed_size", entry.packed_size);
    }
    json.field("sha256", hash.hex());
    json.field("status", status_name(exam.status));
    if (!exam.decoder.empty()) json.field("decoder", exam.decoder);
    if (!exam.message.empty()) json.field(exam.status == Status::Malformed ? "error" : "reason", exam.message);
    json.key("facts");
    json.begin_object();
    for (const auto& [fact_name, fact] : exam.facts) { json.key(fact_name); write_fact(json, fact); }
    json.end_object();
    json.end_object();
    return exam.status == Status::Malformed ? 1 : 0;
}

fs::path world_path(const Settings& settings) {
    return member_path(settings.game_dir / "kaynak_kap.rc4", "bogazici.wmb");
}

void source_profile(Json& json, const assets::SourceProfile& profile) {
    json.key("source_profile");
    json.begin_inline_object();
    json.field("atq", unsigned(profile.atq));
    json.field("mtq", unsigned(profile.mtq));
    json.field("stq", unsigned(profile.stq));
    json.field("cgm", unsigned(profile.cgm));
    json.field("shq", unsigned(profile.shq));
    json.field("ano", unsigned(profile.ano));
    json.field("bloom", unsigned(profile.bloom));
    json.end_object();
}

int dump_scene(const Settings& settings, Json& json) {
    const auto& root = settings.game_dir;
    const auto path = world_path(settings);
    const auto scene = assets::load_world(path);
    json.begin_object();
    json.field("tool", "dump-scene");
    json.field("world", display(root, path));
    source_profile(json, scene.source_profile);
    json.field("object_count", scene.object_count);
    json.field("compiler_version", scene.compiler_version);
    json.field("info_flags", scene.info_flags);
    json.field("sun_color", scene.sun_color);
    json.field("ambient_color", scene.ambient_color);
    json.field("sun_azimuth", scene.sun_azimuth);
    json.field("sun_elevation", scene.sun_elevation);
    json.key("fog_colors");
    json.numbers(scene.fog_colors);
    json.field("gamma", unsigned(scene.gamma));
    json.field("lightmap_size_code", unsigned(scene.lightmap_size_code));
    json.field("has_palette", scene.has_palette);
    json.key("entities");
    json.begin_array();
    for (std::size_t i = 0; i < scene.entities.size(); ++i) {
        const auto& entity = scene.entities[i];
        json.begin_inline_object();
        json.field("index", std::uint64_t(i));
        json.field("object_index", entity.object_index);
        json.field("name", entity.name);
        json.field("resource", entity.resource);
        json.field("action", entity.action);
        json.field("material", entity.material);
        json.field("string1", entity.string1);
        json.field("string2", entity.string2);
        json.key("position"); json.numbers(entity.position);
        json.key("angles"); json.numbers(entity.angles);
        json.key("scale"); json.numbers(entity.scale);
        json.field("flags", entity.flags);
        json.field("source_flags_set", entity.source_flags_set);
        json.field("source_flags_clear", entity.source_flags_clear);
        json.field("ambient", entity.ambient);
        json.field("albedo", entity.albedo);
        json.field("alpha_percent", entity.alpha_percent);
        json.field("path", entity.path);
        json.field("attached_entity", entity.attached_entity);
        json.field("old_record", entity.old_record);
        json.key("skills"); json.numbers(entity.skills);
        json.key("model_index");
        if (entity.model_index == assets::no_world_model) json.null(); else json.value(entity.model_index);
        json.end_object();
    }
    json.end_array();
    json.key("models");
    json.begin_array();
    for (std::size_t i = 0; i < scene.models.size(); ++i) {
        const auto& model = scene.models[i];
        json.begin_inline_object();
        json.field("index", std::uint64_t(i));
        json.path_field("resource", display(root, model.resource));
        json.path_field("morphed_resource", display(root, model.morphed_resource));
        json.path_field("imported_resource", display(root, model.imported_resource));
        json.path_field("texture_resource", display(root, model.texture_resource));
        json.field("material", model.material);
        json.path_field("effect", display(root, model.effect_resource));
        json.key("material_skins");
        json.begin_array();
        for (const auto& skin : model.material_skin_resources) {
            if (skin.empty()) json.null(); else json.value(display(root, skin));
        }
        json.end_array();
        json.key("geometry");
        if (model.model) {
            std::uint64_t vertices = 0, triangles = 0, frames = 0, clips = 0;
            for (const auto& group : model.model->groups) {
                vertices += group.mesh.vertices.size();
                triangles += group.mesh.indices.size() / 3;
                frames += group.frames.size();
                clips += group.clips.size();
            }
            json.begin_object();
            json.field("groups", std::uint64_t(model.model->groups.size()));
            json.field("vertices", vertices);
            json.field("triangles", triangles);
            json.field("frames", frames);
            json.field("clips", clips);
            json.end_object();
        } else {
            json.null();
        }
        json.key("imported_mesh_vertices");
        json.value(std::uint64_t(model.imported_mesh.vertices.size()));
        json.key("sprite");
        if (!model.sprite.rgba.empty()) {
            json.begin_object();
            json.field("width", model.sprite.width);
            json.field("height", model.sprite.height);
            json.end_object();
        } else {
            json.null();
        }
        json.end_object();
    }
    json.end_array();
    json.key("unresolved_actions");
    json.begin_array();
    for (const auto& action : scene.unresolved_actions) json.value(action);
    json.end_array();
    json.key("unresolved_materials");
    json.begin_array();
    for (const auto& material : scene.unresolved_materials) json.value(material);
    json.end_array();
    json.end_object();
    return 0;
}

constexpr std::string_view technique_names[] = {
    "FixedFunction", "NormalOptim", "NormalTileOptim", "NormalTileSpec", "NormalMix",
    "NormalTOptShadow", "NormalTSpecShadow", "CubeNormalOptim", "CubeNormalCar",
    "CubeNormalMix", "EnvCubeMix", "EnvCubeAlpha", "ShadowMap",
    "Terrain4A", "Terrain4B", "Terrain4C", "Terrain5A", "Terrain5B", "Terrain5C", "Water", "Unknown"};
static_assert(std::size(technique_names) == std::size_t(rendering::MaterialTechnique::Unknown) + 1);

struct RegisteredMaterial { std::string_view name; unsigned bloom_mask; };
constexpr RegisteredMaterial registered_materials[] = {
#define WORLD_REGISTERED_MATERIAL(name, bloom) {name, bloom},
#define WORLD_MATERIAL_RESOURCE(name)
#include "assets/WorldMaterialRegistry.inc"
#undef WORLD_REGISTERED_MATERIAL
#undef WORLD_MATERIAL_RESOURCE
};
// Materials whose skin/effect bindings were recovered; only these can be resolved.
constexpr std::string_view bound_materials[] = {
#define WORLD_MATERIAL(name, skin1, skin2, skin3, skin4, effect) name,
#include "assets/WorldMaterialBindings.inc"
#undef WORLD_MATERIAL
};

void material_skins(Json& json, const fs::path& root, const std::array<fs::path, 4>& skins,
                    unsigned known_mask, unsigned cube_mask) {
    json.key("skins");
    json.begin_array();
    for (unsigned slot = 0; slot < skins.size(); ++slot) {
        json.begin_inline_object();
        json.field("slot", slot + 1);
        json.field("known", (known_mask >> slot & 1u) != 0);
        json.field("cube", (cube_mask >> slot & 1u) != 0);
        json.path_field("resource", display(root, skins[slot]));
        json.end_object();
    }
    json.end_array();
}

int dump_materials(const Settings& settings, Json& json) {
    const auto& root = settings.game_dir;
    const auto path = world_path(settings);
    const auto scene = assets::load_world(path);
    const auto bound = [](std::string_view name) {
        return std::find(std::begin(bound_materials), std::end(bound_materials), name) != std::end(bound_materials);
    };
    const auto registered = [](std::string_view name) -> const RegisteredMaterial* {
        for (const auto& material : registered_materials) if (material.name == name) return &material;
        return nullptr;
    };
    // Registered engine materials first, then recovered bindings without a registration.
    std::vector<std::string_view> names, bound_names;
    for (const auto& material : registered_materials) names.push_back(material.name);
    for (const auto name : bound_materials)
        if (!registered(name) && std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    for (const auto name : names) if (bound(name)) bound_names.push_back(name);
    const auto resolved_list = assets::resolve_material_resources(path, bound_names, scene.source_profile);
    std::map<std::string_view, const assets::WorldMaterialResources*> resolved;
    for (std::size_t i = 0; i < bound_names.size(); ++i) resolved.emplace(bound_names[i], &resolved_list[i]);
    std::map<std::string, std::uint64_t> entity_uses;
    for (const auto& entity : scene.entities) if (!entity.material.empty()) ++entity_uses[entity.material];

    json.begin_object();
    json.field("tool", "dump-materials");
    json.field("world", display(root, path));
    source_profile(json, scene.source_profile);
    json.key("materials");
    json.begin_array();
    for (const auto name : names) {
        json.begin_object();
        json.field("name", name);
        const auto* registration = registered(name);
        json.field("registered", registration != nullptr);
        json.key("bloom_mask");
        if (registration) json.value(registration->bloom_mask); else json.null();
        const auto found = resolved.find(name);
        json.field("binding_recovered", found != resolved.end());
        if (found != resolved.end()) {
            const auto& material = *found->second;
            json.field("definition_known", material.definition_known);
            json.path_field("effect", display(root, material.effect));
            json.field("technique", technique_names[std::size_t(
                rendering::material_from_effect(material.effect.filename().string()))]);
            material_skins(json, root, material.skins, material.material_skins_known_mask,
                           material.material_skin_cube_mask);
        }
        const auto uses = entity_uses.find(std::string(name));
        json.field("entity_uses", uses == entity_uses.end() ? std::uint64_t{0} : uses->second);
        rendering::NativeMaterialState state;
        json.key("builtin_constants");
        if (rendering::initialize_builtin_material_state(state, name)) {
            json.begin_object();
            json.field("color_known_mask", unsigned(state.color_known_mask));
            json.key("ambient"); json.numbers(state.ambient);
            json.key("diffuse"); json.numbers(state.diffuse);
            json.key("specular"); json.numbers(state.specular);
            json.key("emissive"); json.numbers(state.emissive);
            json.key("power");
            if (state.power_known) json.value(state.power); else json.null();
            json.key("albedo_percent");
            if (state.material_albedo_known) json.value(state.material_albedo_percent); else json.null();
            json.key("texture_factor");
            if (state.texture_factor_known) json.value(state.texture_factor); else json.null();
            json.key("environment_reflection_percent");
            if (state.environment_reflection_known) json.value(state.environment_reflection_percent);
            else json.null();
            json.field("source_flags", state.source_flags);
            json.field("source_flags_known_mask", state.source_flags_known_mask);
            json.end_object();
        } else {
            json.null();
        }
        json.end_object();
    }
    json.end_array();
    json.key("model_bindings");
    json.begin_array();
    for (std::size_t i = 0; i < scene.models.size(); ++i) {
        const auto& model = scene.models[i];
        if (model.material.empty() && model.effect_resource.empty() && !model.material_skins_known_mask) continue;
        json.begin_object();
        json.field("model_index", std::uint64_t(i));
        json.path_field("resource", display(root, model.resource));
        json.field("material", model.material);
        json.path_field("effect", display(root, model.effect_resource));
        material_skins(json, root, model.material_skin_resources, model.material_skins_known_mask,
                       model.material_skin_cube_mask);
        json.end_object();
    }
    json.end_array();
    json.key("unregistered_entity_materials");
    json.begin_array();
    for (const auto& [name, count] : entity_uses) {
        if (std::any_of(std::begin(registered_materials), std::end(registered_materials),
                        [&](const RegisteredMaterial& m) { return m.name == name; })) continue;
        json.begin_inline_object();
        json.field("name", name);
        json.field("entity_uses", count);
        json.end_object();
    }
    json.end_array();
    json.key("unresolved_materials");
    json.begin_array();
    for (const auto& material : scene.unresolved_materials) json.value(material);
    json.end_array();
    json.end_object();
    return 0;
}

int dump_skeleton(const Settings& settings, Json& json) {
    const auto& root = settings.game_dir;
    const auto path = resolve_asset(root, settings.asset_tool_path);
    const auto bytes = assets::read_resource(path);
    const auto model = assets::decode_model(bytes);
    json.begin_object();
    json.field("tool", "dump-skeleton");
    json.field("path", display(root, path));
    json.field("format", model_format(bytes));
    json.field("skeletal", false);
    json.field("bone_count", 0);
    json.field("animation", "per-frame vertex edits (Acknex vertex animation)");
    json.field("note", "decode_model rejects bone tables and bone-driven frames, so this model has no bones; "
                       "groups and frames below are the only hierarchy present in the file");
    json.field("entity_data_bytes", std::uint64_t(model.entity_data.size()));
    json.field("editor_data_bytes", std::uint64_t(model.editor_data.size()));
    json.key("groups");
    json.begin_array();
    for (std::size_t g = 0; g < model.groups.size(); ++g) {
        const auto& group = model.groups[g];
        json.begin_object();
        json.field("index", std::uint64_t(g));
        json.field("name", group.name);
        json.field("vertices", std::uint64_t(group.mesh.vertices.size()));
        json.field("source_vertices", std::uint64_t(group.source_vertices.size()));
        json.field("triangles", std::uint64_t(group.mesh.indices.size() / 3));
        json.key("skins");
        json.begin_array();
        for (std::size_t s = 0; s < group.skins.size(); ++s) {
            const auto& skin = group.skins[s];
            json.begin_inline_object();
            json.field("index", std::uint64_t(s));
            json.field("name", skin.name);
            json.field("format", unsigned(skin.format));
            json.field("flags", unsigned(skin.flags));
            json.field("width", skin.width);
            json.field("height", skin.height);
            json.field("external_texture", skin.external_texture);
            json.field("effect", skin.effect);
            json.key("material"); json.numbers(std::span<const float>(skin.material));
            json.end_object();
        }
        json.end_array();
        json.key("frames");
        json.begin_array();
        for (std::size_t f = 0; f < group.frames.size(); ++f) {
            json.begin_inline_object();
            json.field("index", std::uint64_t(f));
            json.field("name", group.frames[f].name);
            json.field("vertex_edits", std::uint64_t(group.frames[f].edits.size()));
            json.end_object();
        }
        json.end_array();
        json.field("clips", std::uint64_t(group.clips.size()));
        json.end_object();
    }
    json.end_array();
    json.end_object();
    return 0;
}

int dump_animations(const Settings& settings, Json& json) {
    const auto& root = settings.game_dir;
    const auto path = resolve_asset(root, settings.asset_tool_path);
    const auto bytes = assets::read_resource(path);
    const auto model = assets::decode_model(bytes);
    json.begin_object();
    json.field("tool", "dump-animations");
    json.field("path", display(root, path));
    json.field("format", model_format(bytes));
    json.key("groups");
    json.begin_array();
    for (const auto& group : model.groups) {
        json.begin_object();
        json.field("name", group.name);
        json.field("frame_count", std::uint64_t(group.frames.size()));
        json.key("clips");
        json.begin_array();
        for (const auto& clip : group.clips) {
            json.begin_inline_object();
            json.field("name", clip.name);
            json.field("first_frame", clip.first_frame);
            json.field("frame_count", clip.frame_count);
            json.end_object();
        }
        json.end_array();
        json.key("frames");
        json.begin_array();
        for (std::uint32_t f = 0; f < group.frames.size(); ++f) {
            // Bounds of the sampled original pose (vec_for_vertex recipe, blend zero).
            const assets::AnimationSample pose{f, f, 0};
            std::array<float, 3> low{}, high{};
            for (std::uint32_t v = 0; v < group.source_vertices.size(); ++v) {
                const auto vertex = assets::sample_source_vertex(group, pose, v);
                const std::array<float, 3> p{vertex.x, vertex.y, vertex.z};
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = v ? std::min(low[axis], p[axis]) : p[axis];
                    high[axis] = v ? std::max(high[axis], p[axis]) : p[axis];
                }
            }
            json.begin_inline_object();
            json.field("index", f);
            json.field("name", group.frames[f].name);
            json.field("vertex_edits", std::uint64_t(group.frames[f].edits.size()));
            if (group.source_vertices.empty()) {
                json.key("min"); json.null();
                json.key("max"); json.null();
            } else {
                json.key("min"); json.numbers(low);
                json.key("max"); json.numbers(high);
            }
            json.end_object();
        }
        json.end_array();
        json.end_object();
    }
    json.end_array();
    json.end_object();
    return 0;
}

} // namespace

int run_asset_tool(const Settings& input, std::ostream& out) {
    // Same root rule as the game (game_session.cpp original_app_root): an imported
    // root holding app/ but no top-level kaynak_kap.rc4/bogazici.wmb uses app/.
    Settings settings = input;
    const auto& root = settings.game_dir;
    if (!fs::is_regular_file(root / "kaynak_kap.rc4") && !fs::is_regular_file(root / "bogazici.wmb") &&
        fs::is_directory(root / "app"))
        settings.game_dir = fs::canonical(root / "app");
    Json json(out);
    const auto& tool = settings.asset_tool;
    int status;
    if (tool == "list-assets") status = list_assets(settings, json);
    else if (tool == "validate-assets") status = validate_assets(settings, json);
    else if (tool == "inspect-asset") status = inspect_asset(settings, json);
    else if (tool == "dump-scene") status = dump_scene(settings, json);
    else if (tool == "dump-materials") status = dump_materials(settings, json);
    else if (tool == "dump-skeleton") status = dump_skeleton(settings, json);
    else if (tool == "dump-animations") status = dump_animations(settings, json);
    else throw std::runtime_error("unknown asset tool --" + tool);
    out.flush();
    if (!out) throw std::runtime_error("cannot write asset tool output");
    return status;
}

} // namespace c4
