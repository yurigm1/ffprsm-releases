// SPDX-License-Identifier: MIT
#include "widgets.hpp"

#include <algorithm>
#include <cstdio>

#include "imgui_internal.h"
#include "logic/ui_logic.hpp"

namespace ui {

namespace {
App* g_app = nullptr;
ImFont* g_font = nullptr;
ImFont* font() { return g_font ? g_font : ImGui::GetFont(); }
}  // namespace

App& app() { return *g_app; }
void set_app(App* a) { g_app = a; }

void apply_style() {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 10;
    s.WindowBorderSize = 0;
    s.PopupRounding = 10;
    s.PopupBorderSize = 0;
    s.FrameRounding = 6;
    s.ItemSpacing = ImVec2(8, 4);
    s.CellPadding = ImVec2(5, 2);
    s.ScrollbarSize = 6;
    s.ScrollbarRounding = 3;
    s.FontSizeBase = kFontText;
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = ImColor(col::kText);
    c[ImGuiCol_PopupBg] = ImColor(IM_COL32(60, 60, 60, 255));
    c[ImGuiCol_ModalWindowDimBg] = ImColor(col::kBackdrop);
    c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);  // our own focus frame is drawn instead
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImColor(IM_COL32(110, 110, 110, 255));
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(0, 0, 0, 0);
    ImGuiIO& io = ImGui::GetIO();
    io.KeyRepeatDelay = 0.30f;
    io.KeyRepeatRate = 0.07f;
    io.ConfigNavCursorVisibleAlways = true;
    io.ConfigNavEscapeClearFocusItem = false;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = 0;  // no Ctrl+Tab / hold-X window switcher
    ImGui::GetCurrentContext()->ConfigNavWindowingKeyPrev = 0;
}

void load_font_memory(void* data, int size) {
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    g_font = ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, size, kFontText, &cfg);
}

bool load_font_file(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    std::fclose(f);
    g_font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path, kFontText);
    return g_font != nullptr;
}

float text_width(const std::string& t, float size) { return font()->CalcTextSizeA(size, FLT_MAX, 0, t.c_str(), t.c_str() + t.size()).x; }

void text_clipped(ImDrawList* dl, ImVec2 pos, float x1, const std::string& t, ImU32 color, float size) {
    const char* b = t.c_str();
    const char* e = b + t.size();
    const float avail = x1 - pos.x;
    if (avail <= 0) return;
    const float w = font()->CalcTextSizeA(size, FLT_MAX, 0, b, e).x;
    if (w <= avail) {
        dl->AddText(font(), size, pos, color, b, e);
        return;
    }
    const float dots = font()->CalcTextSizeA(size, FLT_MAX, 0, "...").x;
    const char* cut = nullptr;
    font()->CalcTextSizeA(size, std::max(0.0f, avail - dots), 0, b, e, &cut);
    const float used = font()->CalcTextSizeA(size, FLT_MAX, 0, b, cut).x;
    dl->AddText(font(), size, pos, color, b, cut);
    dl->AddText(font(), size, ImVec2(pos.x + used, pos.y), color, "...");
}

void focus_frame(ImDrawList* dl, ImVec2 a, ImVec2 b) {
    dl->AddRectFilled(a, b, col::kFocusBg, 6);
    dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), col::kFocus1, 7.0f, 5.0f);
    dl->AddRect(ImVec2(a.x + 1, a.y + 1), ImVec2(b.x - 1, b.y - 1), col::kFocus2, 6.0f, 2.0f);
}

float button_glyph(ImDrawList* dl, ImVec2 cl, Btn b, float size) {
    static const char* names[BTN_COUNT] = {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "^", "v", "<", ">", "+", "-"};
    const char* n = names[b];
    const float fs = size * 0.8f;
    const float tw = font()->CalcTextSizeA(fs, FLT_MAX, 0, n).x;
    const bool shoulder = b == BTN_L || b == BTN_R || b == BTN_ZL || b == BTN_ZR;
    const float r = size * 0.55f;
    float w;
    if (shoulder) {
        w = std::max(tw + 14, 2 * r + 6);
        dl->AddRectFilled(ImVec2(cl.x, cl.y - r), ImVec2(cl.x + w, cl.y + r), IM_COL32(230, 230, 230, 255), r * 0.6f);
    } else {
        w = 2 * r;
        dl->AddCircleFilled(ImVec2(cl.x + r, cl.y), r, IM_COL32(230, 230, 230, 255), 24);
    }
    dl->AddText(font(), fs, ImVec2(cl.x + (w - tw) / 2, cl.y - fs / 2 - 1), IM_COL32(45, 45, 45, 255), n);
    return w;
}

namespace {
// Shared body of the row widgets: an invisible navigable button the size of a cell, drawn by hand.
bool cell_item(const char* id, float height, bool focusable, ImVec2& mn, ImVec2& mx, bool& focused) {
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(id);
    bool act = false;
    if (focusable) {
        ImGui::InvisibleButton("##cell", ImVec2(w, height), ImGuiButtonFlags_EnableNav);
        app().note_focusable();
        focused = ImGui::IsItemFocused() && app().content_focused();
        if (ImGui::IsItemFocused()) app().note_focus(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        act = ImGui::IsItemFocused() && app().pressed(BTN_A);
    } else {
        ImGui::Dummy(ImVec2(w, height));
        focused = false;
    }
    ImGui::PopID();
    mn = ImGui::GetItemRectMin();
    mx = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(mn.x + 4, mx.y), ImVec2(mx.x - 4, mx.y), col::kLine);
    if (focused) focus_frame(dl, ImVec2(mn.x, mn.y + 1), ImVec2(mx.x, mx.y - 1));
    return act;
}
}  // namespace

bool row(const char* id, const std::string& label, const std::string& detail, const RowOpts& o) {
    ImVec2 mn, mx;
    bool focused;
    const float h = o.two_line ? kRowH + 18 : kRowH;
    const bool act = cell_item(id, h, o.focusable, mn, mx, focused);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float pad = 14;
    const ImU32 lc = !o.focusable ? col::kTextDim : o.warning ? col::kWarning : col::kText;
    if (o.two_line) {
        text_clipped(dl, ImVec2(mn.x + pad, mn.y + 9), mx.x - pad, label, lc, kFontText);
        text_clipped(dl, ImVec2(mn.x + pad, mn.y + 9 + kFontText + 8), mx.x - pad, detail, o.detail_color, kFontSmall);
        return act;
    }
    const float cw = mx.x - mn.x - 2 * pad;
    float dw = detail.empty() ? 0 : std::min(text_width(detail, kFontText), cw * 0.55f);
    const float ty = mn.y + (h - kFontText) / 2;
    if (!detail.empty()) text_clipped(dl, ImVec2(mx.x - pad - dw, ty), mx.x - pad + 1, detail, o.detail_color, kFontText);
    text_clipped(dl, ImVec2(mn.x + pad, ty), mx.x - pad - dw - (dw > 0 ? 14 : 0), label, lc, kFontText);
    return act;
}

bool toggle_row(const char* id, const std::string& label, bool on) {
    RowOpts o;
    o.detail_color = on ? col::kAccent : col::kTextDim;
    return row(id, label, on ? "On" : "Off", o);
}

void info_row(const std::string& label, const std::string& detail) {
    RowOpts o;
    o.focusable = false;
    row(label.c_str(), label, detail, o);
}

void header(const std::string& title) {
    ImGui::Dummy(ImVec2(1, 10));
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(w, 34));
    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(mn.x + 4, mn.y + 6), ImVec2(mn.x + 8, mx.y - 8), col::kHeaderBar);
    text_clipped(dl, ImVec2(mn.x + 18, mn.y + (34 - kFontHeader) / 2 - 1), mx.x, title, col::kText, kFontHeader);
    dl->AddLine(ImVec2(mn.x, mx.y), ImVec2(mx.x, mx.y), col::kLine);
}

void text(const std::string& t, ImU32 color, float size) {
    ImGui::PushFont(nullptr, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(t.c_str(), t.c_str() + t.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void spacer(float h) { ImGui::Dummy(ImVec2(1, h)); }

void focus_last_item() {
    ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
    ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleCenterY);
}

namespace {
void grid_cols(const char* id, int count, int n, const std::function<void(int)>& cell, int focus_index, bool focus_now) {
    if (count <= 0) return;
    const int lines = (count + n - 1) / n;
    const ImGuiTableFlags tf = ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoPadOuterX;
    if (!ImGui::BeginTable(id, n, tf)) return;
    const bool appearing = ImGui::IsWindowAppearing();
    if (focus_index < 0 || focus_index >= count) focus_now = false;
    ImGuiListClipper clip;
    clip.Begin(lines);
    if ((appearing || focus_now) && focus_index >= 0 && focus_index < count) clip.IncludeItemByIndex(focus_index / n);
    while (clip.Step()) {
        for (int l = clip.DisplayStart; l < clip.DisplayEnd; ++l) {
            ImGui::TableNextRow();
            for (int c = 0; c < n; ++c) {
                const int i = l * n + c;
                ImGui::TableSetColumnIndex(c);
                if (i >= count) continue;  // the last line keeps the column widths (empty cells)
                ImGui::PushID(i);
                cell(i);
                if (focus_now && i == focus_index) {
                    focus_last_item();
                } else if (appearing && i == focus_index) {
                    ImGui::SetItemDefaultFocus();
                    ImGui::ScrollToItem(ImGuiScrollFlags_KeepVisibleCenterY);
                }
                ImGui::PopID();
            }
        }
    }
    ImGui::EndTable();
}
}  // namespace

void grid(const char* id, int count, int per_line, const std::function<void(int)>& cell, int focus_index, bool focus_now) {
    grid_cols(id, count, uilogic::effective_columns(static_cast<size_t>(count), per_line), cell, focus_index, focus_now);
}

void grid_fixed(const char* id, int count, int per_line, const std::function<void(int)>& cell) {
    grid_cols(id, count, per_line, cell, -1, false);
}

}  // namespace ui
