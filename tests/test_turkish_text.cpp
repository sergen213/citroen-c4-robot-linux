// Turkish letters through the production bitmap TEXT path, against the real
// original assets. Original WDL literals are Windows-1254 bytes and the Acknex
// Time_beyaz font is a 32x8 sheet indexed by that byte; native strings are
// UTF-8 and must select exactly the same cells.
#include "MenuPanel.hpp"
#include "assets/Resources.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <vector>

namespace {
using Bytes = std::string; // Original single-byte text.

// Microsoft Windows-1254 0x80..0x9F; 0 = undefined byte. 0xA0..0xFF is
// ISO-8859-1 except the six Turkish replacements in cp1254_decode().
constexpr std::array<char32_t,32> cp1254_high{
    0x20ac,0,0x201a,0x0192,0x201e,0x2026,0x2020,0x2021,0x02c6,0x2030,0x0160,0x2039,0x0152,0,0,0,
    0,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,0x02dc,0x2122,0x0161,0x203a,0x0153,0,0,0x0178};
char32_t cp1254_decode(unsigned char byte) {
    if (byte < 0x80) return byte;
    if (byte < 0xa0) return cp1254_high[byte - 0x80];
    switch (byte) {
    case 0xd0: return 0x011e; case 0xdd: return 0x0130; case 0xde: return 0x015e;
    case 0xf0: return 0x011f; case 0xfd: return 0x0131; case 0xfe: return 0x015f;
    default: return byte;
    }
}
std::string utf8(char32_t c) {
    std::string out;
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xc0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3f)); }
    else { out += static_cast<char>(0xe0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
           out += static_cast<char>(0x80 | (c & 0x3f)); }
    return out;
}
std::string utf8_from_cp1254(const Bytes& bytes) {
    std::string out;
    for (const unsigned char b : bytes) {
        const char32_t c = cp1254_decode(b);
        if (!c) throw std::runtime_error("Original literal uses an undefined Windows-1254 byte");
        out += utf8(c);
    }
    return out;
}
bool valid_utf8(const Bytes& bytes) {
    for (std::size_t i = 0; i < bytes.size();) {
        const auto b = static_cast<unsigned char>(bytes[i]);
        const std::size_t n = b < 0x80 ? 0 : b >= 0xc2 && b < 0xe0 ? 1 : b >= 0xe0 && b < 0xf0 ? 2
            : b >= 0xf0 && b < 0xf5 ? 3 : 9;
        if (n == 9 || i + n >= bytes.size() + (n ? 0 : 1)) return false;
        for (std::size_t k = 1; k <= n; ++k)
            if ((static_cast<unsigned char>(bytes[i + k]) & 0xc0) != 0x80) return false;
        i += n + 1;
    }
    return true;
}
Bytes without_newlines(Bytes text) { std::erase(text, '\n'); return text; }

struct Literal { std::string file; int line; Bytes bytes; };
// Code string literals (comments skipped); WDL "\n" is a TEXT line break.
std::vector<Literal> literals(const std::string& file, const std::vector<std::uint8_t>& data) {
    std::vector<Literal> out;
    int line = 1;
    for (std::size_t i = 0; i < data.size(); ++i) {
        const char c = static_cast<char>(data[i]);
        const char next = i + 1 < data.size() ? static_cast<char>(data[i + 1]) : 0;
        if (c == '\n') ++line;
        else if (c == '/' && next == '/') { while (i < data.size() && data[i] != '\n') ++i; --i; }
        else if (c == '/' && next == '*') {
            for (i += 2; i + 1 < data.size() && !(data[i] == '*' && data[i + 1] == '/'); ++i)
                if (data[i] == '\n') ++line;
            ++i;
        } else if (c == '"') {
            Literal literal{file, line, {}};
            for (++i; i < data.size() && data[i] != '"'; ++i) {
                if (data[i] == '\\' && i + 1 < data.size()) {
                    ++i;
                    literal.bytes += data[i] == 'n' ? '\n' : static_cast<char>(data[i]);
                } else literal.bytes += static_cast<char>(data[i]);
            }
            out.push_back(std::move(literal));
        }
    }
    return out;
}

struct Font {
    std::uint32_t id;
    int cell_w, cell_h;
    unsigned columns, rows;
};
// Cell index selected by a production quad, from its UV rectangle.
unsigned cell_of(const c4::ui::Resources& resources, const Font& font, const c4::ui::Quad& quad) {
    const auto& sheet = resources.image(font.id);
    const auto col = static_cast<unsigned>(std::lround(quad.uv[0] * static_cast<float>(sheet.width) / static_cast<float>(font.cell_w)));
    const auto row = static_cast<unsigned>(std::lround(quad.uv[1] * static_cast<float>(sheet.height) / static_cast<float>(font.cell_h)));
    assert(col < font.columns && row < font.rows);
    return row * font.columns + col;
}
Bytes render(c4::ui::Resources& resources, const Font& font, std::string_view text) {
    std::vector<c4::ui::Quad> quads;
    c4::ui::Painter painter(resources, quads);
    painter.bitmap_text(font.id, font.cell_w, font.cell_h, text, 0, 0);
    Bytes cells;
    for (const auto& quad : quads) {
        assert(quad.image_index == font.id && !quad.filtered);
        cells += static_cast<char>(cell_of(resources, font, quad));
    }
    return cells;
}
std::vector<std::uint8_t> cell_alpha(const c4::ui::Resources& resources, const Font& font, unsigned cell) {
    const auto& sheet = resources.image(font.id);
    std::vector<std::uint8_t> alpha;
    const unsigned x0 = (cell % font.columns) * static_cast<unsigned>(font.cell_w);
    const unsigned y0 = (cell / font.columns) * static_cast<unsigned>(font.cell_h);
    for (unsigned y = 0; y < static_cast<unsigned>(font.cell_h); ++y)
        for (unsigned x = 0; x < static_cast<unsigned>(font.cell_w); ++x)
            alpha.push_back(sheet.rgba[((y0 + y) * sheet.width + x0 + x) * 4 + 3]);
    return alpha;
}
std::size_t ink(const std::vector<std::uint8_t>& alpha) {
    std::size_t count = 0;
    for (const auto a : alpha) count += a != 0;
    return count;
}

struct TemporaryDirectory {
    std::filesystem::path path;
    TemporaryDirectory() {
        auto pattern = (std::filesystem::temp_directory_path() / "c4-turkish-text-XXXXXX").string();
        if (!::mkdtemp(pattern.data())) throw std::system_error(errno, std::generic_category(), "mkdtemp");
        path = pattern;
    }
    ~TemporaryDirectory() { std::error_code e; std::filesystem::remove_all(path, e); }
};

constexpr std::array<int,4> widths{640,800,1024,1280}, heights{480,600,768,1024};
constexpr std::array<int,4> time_w{5,7,9,11}, time_h{10,14,19,23}; // C4.wdl:180-183

// The twelve Turkish letters and their ASCII lookalikes.
constexpr std::array<std::pair<char32_t,char>,12> turkish{{
    {U'ç','c'},{U'Ç','C'},{U'ğ','g'},{U'Ğ','G'},{U'ı','i'},{U'İ','I'},
    {U'ö','o'},{U'Ö','O'},{U'ş','s'},{U'Ş','S'},{U'ü','u'},{U'Ü','U'}}};
unsigned cp1254_encode(char32_t c) {
    for (unsigned b = 0; b < 256; ++b) if (cp1254_decode(static_cast<unsigned char>(b)) == c) return b;
    return 256;
}

void check_font_cells(c4::ui::Resources& resources, const Font& font, int tier) {
    // Every defined Windows-1254 character selects the cell of its own byte.
    for (unsigned b = 0x20; b < 256; ++b) {
        const char32_t c = cp1254_decode(static_cast<unsigned char>(b));
        if (!c || b == 0x7f) continue;
        const auto cells = render(resources, font, utf8(c));
        assert(cells.size() == 1 && static_cast<unsigned char>(cells[0]) == b);
    }
    // Latin-1 letters that Windows-1254 replaced must not draw a Turkish glyph,
    // and C1 controls must not borrow the 0x80..0x9F punctuation cells.
    for (const char32_t c : {U'\u00d0', U'\u00dd', U'\u00de', U'\u00f0', U'\u00fd', U'\u00fe', U'\u0085', U'\u0092'}) {
        const auto cells = render(resources, font, utf8(c));
        assert(cells == "?");
    }
    std::set<std::vector<std::uint8_t>> distinct;
    for (const auto& [letter, ascii] : turkish) {
        const unsigned byte = cp1254_encode(letter);
        assert(byte >= 0xc0 && byte < 256);
        const auto cells = render(resources, font, utf8(letter));
        assert(cells.size() == 1 && static_cast<unsigned char>(cells[0]) == byte);
        const auto glyph = cell_alpha(resources, font, byte);
        const auto lookalike = cell_alpha(resources, font, static_cast<unsigned char>(ascii));
        assert(ink(glyph) > 0);
        assert(glyph != lookalike); // Original sheet draws a real Turkish letter, not its ASCII base.
        assert(glyph != cell_alpha(resources, font, '?') && glyph != cell_alpha(resources, font, 0));
        distinct.insert(glyph);
        if (tier == 3)
            std::cout << "tier3 U+" << std::hex << static_cast<unsigned>(letter) << " -> cell 0x" << byte
                      << std::dec << " ink=" << ink(glyph) << " lookalike '" << ascii << "' ink="
                      << ink(lookalike) << '\n';
    }
    assert(distinct.size() == turkish.size());
}

struct OriginalText {
    std::vector<Literal> turkish_literals;
    Bytes restart_question, menu_question, result_prefix, credits;
};
OriginalText original_text(const std::filesystem::path& root) {
    OriginalText text;
    std::set<char32_t> letters;
    std::map<std::string, std::vector<Literal>> by_file;
    for (const std::string file : {"ana_menu.wdl", "game_over.wdl", "game_start.wdl", "ingame_panels.wdl", "C4.wdl"}) {
        const auto data = c4::assets::read_resource(root.string() + "/C4.wrs::" + file);
        by_file[file] = literals(file, data);
        for (const auto& literal : by_file[file]) {
            if (std::none_of(literal.bytes.begin(), literal.bytes.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; }))
                continue;
            // Encoding evidence: high bytes are single-byte Windows-1254, never UTF-8.
            assert(!valid_utf8(literal.bytes));
            for (const unsigned char b : literal.bytes) if (b >= 0x80) letters.insert(cp1254_decode(b));
            text.turkish_literals.push_back(literal);
        }
    }
    for (const auto& [letter, ascii] : turkish) assert(letters.contains(letter));
    const auto find = [&](const std::string& file, std::string_view prefix) {
        for (const auto& literal : by_file.at(file))
            if (literal.bytes.starts_with(prefix)) return literal.bytes;
        throw std::runtime_error("Original literal not found");
    };
    text.restart_question = find("game_over.wdl", "OYUNU TEKRAR");
    text.menu_question = find("game_over.wdl", "OYUNU KAPATIP");
    text.result_prefix = find("game_over.wdl", "Yar\xfd\xfe\xfd tamamlama");
    // ana_menu.wdl Credits_Text strings STR_Credits0..8.
    const auto data = c4::assets::read_resource(root.string() + "/C4.wrs::ana_menu.wdl");
    const std::string source(data.begin(), data.end());
    for (int i = 0; i < 9; ++i) {
        const auto at = source.find("STR_Credits" + std::to_string(i) + "=");
        assert(at != std::string::npos);
        const auto literal = literals("ana_menu.wdl", std::vector<std::uint8_t>(data.begin() + static_cast<std::ptrdiff_t>(at),
                                                                              data.end())).front();
        text.credits += literal.bytes;
    }
    return text;
}

void check_menu_screens(const std::filesystem::path& root, int tier, const OriginalText& original) {
    using namespace c4::ui;
    using c4::physics::v;
    using c4::physics::number;
    using Screen = MenuPanel::Screen;
    Resources resources(root, std::nullopt, widths[tier], heights[tier]);
    MenuPanel menu(resources);
    resources.load();
    const Font font{resources.find("time_beyazfont_" + std::to_string(tier) + ".tga"), time_w[tier], time_h[tier],
                    32, 8};
    const auto x = [&](int value) { return static_cast<float>(number(v(value) * v(resources.scale_x()))); };
    const auto y = [&](int value) { return static_cast<float>(number(v(value) * v(resources.scale_y()))); };
    std::vector<Quad> quads;
    Painter painter(resources, quads);
    c4::game::SharedState state;
    c4::game::FrameTiming timing;
    timing.originaltime_step_ticks = v(.5);
    const auto step = [&] {
        while (!menu.take_sound().empty()) {}
        timing.seconds_deadlines += 1. / 32;
        menu.update(state, timing);
        menu.finish_ui_pass(UiPass::AfterWorld);
        quads.clear();
        menu.draw(painter);
    };
    const auto ready = [&](Screen expected) {
        for (int frame = 0; frame < 1000 && !menu.ready(); ++frame) step();
        assert(menu.ready() && menu.screen() == expected);
    };
    const auto click = [&](float px, float py) {
        while (!menu.take_sound().empty()) {}
        MenuInput input;
        input.x = px; input.y = py; input.pointer_inside = input.pointer_enabled = true;
        input.pointer_pressed = input.pointer_down = true;
        menu.input(input);
        menu.finish_ui_pass(UiPass::BeforeWorld);
        menu.input(input);
        menu.finish_ui_pass(UiPass::AfterWorld);
        input.pointer_pressed = input.pointer_down = false;
        input.pointer_released = true;
        menu.input(input);
        menu.finish_ui_pass(UiPass::BeforeWorld);
        menu.input(input);
        menu.finish_ui_pass(UiPass::AfterWorld);
    };
    const auto drawn = [&](std::uint32_t order) {
        Bytes cells;
        for (const auto& quad : quads)
            if (quad.image_index == font.id && quad.source_order == order) cells += static_cast<char>(cell_of(resources, font, quad));
        return cells;
    };

    ready(Screen::main);
    click(x(354) + 5, y(440) + 5);
    ready(Screen::credits);
    // Scrolling Credits_Text: every fully visible line must be an original line.
    std::set<Bytes> expected_lines, seen_lines;
    for (std::size_t begin = 0; begin < original.credits.size();) {
        const auto end = std::min(original.credits.find('\n', begin), original.credits.size());
        if (end > begin) expected_lines.insert(original.credits.substr(begin, end - begin));
        begin = end + 1;
    }
    for (int frame = 0; frame < 6000 && seen_lines.size() < expected_lines.size(); ++frame) {
        step();
        std::map<float, std::map<float, char>> lines;
        for (const auto& quad : quads)
            if (quad.image_index == font.id && quad.source_order == source_ui_order(2, 183)
                && quad.rect[3] == static_cast<float>(font.cell_h))
                lines[quad.rect[1]][quad.rect[0]] = static_cast<char>(cell_of(resources, font, quad));
        for (const auto& [row_y, row] : lines) {
            Bytes line;
            for (const auto& [column_x, cell] : row) line += cell;
            if (line.find_first_not_of(' ') == std::string::npos) continue;
            // A fully visible row can still be clipped at the window edge only by height, so equality holds.
            assert(expected_lines.contains(line));
            seen_lines.insert(line);
        }
    }
    for (const auto& line : expected_lines) {
        if (!seen_lines.contains(line))
            std::cerr << "tier " << tier << " credits line never fully visible: " << utf8_from_cp1254(line) << '\n';
        assert(seen_lines.contains(line));
    }

    state.phase = c4::game::GamePhase::paused;
    step();
    assert(menu.screen() == Screen::pause);
    click(x(442) + 5, y(436) + 5);
    assert(menu.screen() == Screen::confirm_restart);
    quads.clear(); menu.draw(painter);
    assert(drawn(source_ui_order(4, 1660)) == without_newlines(original.restart_question));
    click(x(520) + 5, y(436) + 5);
    assert(menu.screen() == Screen::pause);
    click(x(596) + 5, y(436) + 5);
    assert(menu.screen() == Screen::confirm_menu);
    quads.clear(); menu.draw(painter);
    assert(drawn(source_ui_order(4, 1660)) == without_newlines(original.menu_question));
    click(x(520) + 5, y(436) + 5);
    assert(menu.screen() == Screen::pause);

    state.phase = c4::game::GamePhase::results;
    state.game_over_ok = state.gameover_panel_acik = v(1);
    state.black_visible = state.finish_buttons_visible = true;
    state.black_alpha = v(100);
    state.timepanel_time_str = "ZAMAN 01:23.456";
    step();
    assert(menu.screen() == Screen::results);
    assert(drawn(source_ui_order(4, 1030)) == original.result_prefix + "01:23.456");
    std::cout << "tier " << tier << ": credits lines " << seen_lines.size()
              << ", restart/menu questions and results text match original bytes\n";
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) { std::cerr << "usage: c4_turkish_text_tests ORIGINAL_APP_ROOT\n"; return 2; }
    const std::filesystem::path root = argv[1];
    TemporaryDirectory home;
    ::setenv("HOME", home.path.c_str(), 1);
    ::setenv("XDG_STATE_HOME", (home.path / "state").c_str(), 1);
    ::setenv("XDG_CONFIG_HOME", (home.path / "config").c_str(), 1);

    const auto original = original_text(root);
    std::size_t letters = 0;
    for (int tier = 0; tier < 4; ++tier) {
        c4::ui::Resources resources(root, std::nullopt, widths[tier], heights[tier]);
        const auto id = resources.add("time_beyazfont_" + std::to_string(tier) + ".tga", true, true);
        resources.load();
        const auto& sheet = resources.image(id);
        // Acknex 256-character font: 32 columns x 8 rows of C4.wdl cell size.
        assert(sheet.width == 32u * static_cast<unsigned>(time_w[tier]) && sheet.height == 8u * static_cast<unsigned>(time_h[tier]));
        const Font font{id, time_w[tier], time_h[tier], 32, 8};
        check_font_cells(resources, font, tier);
        // Every original Turkish UI literal renders cell-for-byte from its UTF-8 form.
        for (const auto& literal : original.turkish_literals) {
            const auto cells = render(resources, font, utf8_from_cp1254(literal.bytes));
            if (cells != without_newlines(literal.bytes))
                std::cerr << literal.file << ':' << literal.line << " mismatch\n";
            assert(cells == without_newlines(literal.bytes));
            if (tier == 0) for (const unsigned char b : literal.bytes) letters += b >= 0x80;
        }
        check_menu_screens(root, tier, original);
    }
    std::cout << original.turkish_literals.size() << " original Turkish literals (" << letters
              << " non-ASCII letters) render cell-for-byte in all four tiers\n";
    return 0;
}
