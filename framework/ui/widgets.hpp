// SPDX-License-Identifier: MIT
// Switch-like dark theme and the few widgets the screens are built from (framework/docs/UI_STANDARDS.md).
#pragma once
#include <functional>
#include <string>

#include "app.hpp"
#include "imgui.h"

namespace ui {

// Colours (Borealis dark theme values).
namespace col {
constexpr ImU32 kBackground = IM_COL32(45, 45, 45, 255);
constexpr ImU32 kSidebar = IM_COL32(50, 50, 50, 255);
constexpr ImU32 kText = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kTextDim = IM_COL32(163, 163, 163, 255);
constexpr ImU32 kDisabled = IM_COL32(110, 110, 110, 255);
constexpr ImU32 kAccent = IM_COL32(0, 255, 204, 255);
constexpr ImU32 kValue = IM_COL32(88, 195, 169, 255);
constexpr ImU32 kLine = IM_COL32(78, 78, 78, 255);
constexpr ImU32 kHeaderBar = IM_COL32(160, 160, 160, 255);
constexpr ImU32 kFocusBg = IM_COL32(31, 34, 39, 255);
constexpr ImU32 kFocus1 = IM_COL32(25, 138, 198, 255);
constexpr ImU32 kFocus2 = IM_COL32(137, 241, 242, 255);
constexpr ImU32 kWarning = IM_COL32(255, 120, 100, 255);
constexpr ImU32 kBackdrop = IM_COL32(0, 0, 0, 178);
}  // namespace col

// Font sizes (pixels at 1280x720).
constexpr float kFontText = 20, kFontSmall = 17, kFontTitle = 24, kFontHeader = 19;
constexpr float kRowH = 54;  // one selectable row / grid cell

void apply_style();
// Loads the UI font from memory (Switch shared font) or a TTF file (PC); falls back to ImGui's built-in font.
void load_font_memory(void* data, int size);
bool load_font_file(const char* path);

// Draws the focus frame around [min,max] (rounded cyan border on a dark fill).
void focus_frame(ImDrawList* dl, ImVec2 min, ImVec2 max);
// Text clipped to [x0,x1] with an ellipsis; returns its width.
void text_clipped(ImDrawList* dl, ImVec2 pos, float x1, const std::string& text, ImU32 color, float size);
float text_width(const std::string& text, float size);
// A gamepad button glyph (circle or rounded box with the letter), returns the width used.
float button_glyph(ImDrawList* dl, ImVec2 center_left, Btn b, float size);

struct RowOpts {
    bool focusable = true;
    ImU32 detail_color = col::kValue;
    bool two_line = false;  // label on top, detail below (long restore/history rows)
    bool warning = false;   // label in the warning colour
};
// Label left, detail right. Returns true when activated with A.
bool row(const char* id, const std::string& label, const std::string& detail, const RowOpts& o = {});
bool toggle_row(const char* id, const std::string& label, bool on);  // returns true on A (caller flips)
void info_row(const std::string& label, const std::string& detail);  // read-only, not focusable
void header(const std::string& title);
void text(const std::string& t, ImU32 color = col::kText, float size = kFontText);  // wrapped paragraph
void spacer(float h);

// `count` cells, `per_line` per line (1 when fewer than 8), every cell the same width; only visible lines are drawn
// (ImGuiListClipper). `focus_index` >= 0: that cell gets the cursor and is scrolled into view when the screen appears,
// or on this frame when `focus_now` is true (jump to a cell of a long list).
void grid(const char* id, int count, int per_line, const std::function<void(int)>& cell, int focus_index = -1, bool focus_now = false);
// The same with exactly `per_line` columns even for fewer than 8 cells (a compact row of short actions, Items screen).
void grid_fixed(const char* id, int count, int per_line, const std::function<void(int)>& cell);
// Gives the cursor to the item just drawn (a row) and scrolls it into view.
void focus_last_item();

App& app();  // the running App (widgets report focus to it)
void set_app(App* a);

}  // namespace ui
