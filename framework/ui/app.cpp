// SPDX-License-Identifier: MIT
#include "app.hpp"

#include <algorithm>
#include <cstdio>

#include "imgui_internal.h"
#include "ffsm/platform.h"
#include "widgets.hpp"

using namespace layout;

namespace {
constexpr float kRepeatDelay = 0.35f, kRepeatRate = 0.08f;
// pseudo keys reported to ImGui: D-pad, A, PageUp (L/ZL), PageDown (R/ZR)
enum Fed { F_UP, F_DOWN, F_LEFT, F_RIGHT, F_A, F_PGUP, F_PGDN, F_COUNT };
const ImGuiKey kFedKey[F_COUNT] = {ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft,
                                   ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadFaceDown, ImGuiKey_PageUp, ImGuiKey_PageDown};
}  // namespace

App::App() { ui::set_app(this); }

void App::set_tabs(std::vector<TabDef> tabs) {
    tabs_ = std::move(tabs);
    stack_.clear();
    stack_.push_back(nullptr);
    sidebar_ = true;
    if (!tabs_.empty()) select_tab(0);
}

void App::select_tab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    tab_ = index;
    // destroy the old tab first: tabs unregister their Model listeners in the destructor
    stack_[0].reset();
    std::shared_ptr<Screen> s(tabs_[index].make());
    s->serial = next_serial_++;
    stack_[0] = s;
}

// ---- stack ----

void App::push(std::unique_ptr<Screen> s) {
    std::shared_ptr<Screen> sp(std::move(s));
    sp->serial = next_serial_++;
    defer([this, sp]() { stack_.push_back(sp); });
}

void App::pop(int n) {
    defer([this, n]() {
        bool popped = false;
        for (int i = 0; i < n && stack_.size() > 1; ++i) { stack_.pop_back(); popped = true; }
        if (popped && top()) top()->on_resume(*this);
    });
}

void App::pop_to_root() { pop(1 << 20); }

// ---- dialogs ----

void App::dialog(std::string text, std::vector<DialogButton> buttons, bool cancelable, std::function<void()> on_cancel) {
    Dialog d;
    d.id = next_dialog_++;
    d.text = std::move(text);
    d.buttons = std::move(buttons);
    d.cancelable = cancelable;
    d.on_cancel = std::move(on_cancel);
    dialogs_.push_back(std::move(d));
}

void App::busy(std::string text, std::function<void()> fn) {
    Dialog d;
    d.id = next_dialog_++;
    d.text = std::move(text);
    d.busy = true;
    d.busy_fn = std::move(fn);
    dialogs_.push_back(std::move(d));
}

void App::ask_number(NumberRequest rq) {
    if (native_number) {  // Switch: the system numpad, run between two frames (it is a blocking library applet)
        defer([this, rq]() {
            int64_t v = 0;
            if (native_number(rq, v) && rq.done) rq.done(v);
        });
        return;
    }
    Dialog d;
    d.id = next_dialog_++;
    d.number = true;
    d.rq = std::move(rq);
    dialogs_.push_back(std::move(d));
}

void App::ask_text(TextRequest rq) {
    if (native_text) {  // Switch: the system keyboard, run between two frames (it is a blocking library applet)
        defer([this, rq]() {
            std::string v = rq.initial;
            if (native_text(rq, v) && rq.done) rq.done(v);
        });
        return;
    }
    Dialog d;
    d.id = next_dialog_++;
    d.text_entry = true;
    d.trq = std::move(rq);
    dialogs_.push_back(std::move(d));
}

void App::close_dialog(std::function<void()> then) {
    ImGui::CloseCurrentPopup();
    defer([this, then]() {
        if (!dialogs_.empty()) dialogs_.pop_front();
        if (then) then();
    });
}

// ---- quit ----

bool App::launch(const std::string& rel) {
    if (!ffsm::platform::set_next_launch(rel)) return false;
    quit_requested = true;
    return true;
}

void App::request_quit() {
    if (background_jobs() > 0) {
        message("A network request (Diagnostics) is still running. Quit again when it has finished.");
        return;
    }
    for (const auto& s : stack_)
        if (s && s->unsaved()) {
            dialog("Quit without writing?\n\nThe open save has pending changes that are not written yet. They are lost if you quit now.",
                   {{"Keep editing", {}}, {"Quit", [this]() { quit_requested = true; }}}, true);
            return;
        }
    quit_requested = true;
}

// ---- input ----

bool App::content_focused() const { return !dialog_open() && !(at_root() && sidebar_); }
bool App::pressed(Btn b) const { return content_focused() && (pressed_ & btn_bit(b)); }
bool App::repeated(Btn b) const { return content_focused() && (repeat_ & btn_bit(b)); }

void App::note_focus(const ImVec2& min, const ImVec2& max) {
    focus_known_ = true;
    focus_min_ = min;
    focus_max_ = max;
}

void App::frame_begin(const RawInput& in, float dt) {
    ++frame_;
    typed_ = in.typed;
    backspaces_ = in.backspaces;
    if (suppress_next_) { suppressed_ |= in.held; suppress_next_ = false; }
    suppressed_ &= in.held;  // a released button is usable again
    prev_held_ = held_;
    held_ = in.held & ~suppressed_;
    pressed_ = held_ & ~prev_held_;
    repeat_ = pressed_;
    for (int b = 0; b < BTN_COUNT; ++b) {
        if (!(held_ & (1u << b))) { held_time_[b] = 0; continue; }
        const float before = held_time_[b];
        held_time_[b] += dt;
        if (held_time_[b] >= kRepeatDelay) {
            const int n0 = before < kRepeatDelay ? -1 : static_cast<int>((before - kRepeatDelay) / kRepeatRate);
            const int n1 = static_cast<int>((held_time_[b] - kRepeatDelay) / kRepeatRate);
            if (n1 != n0) repeat_ |= 1u << b;
        }
    }
    // frame time readout (for checking performance), unless the screen uses Minus for itself (info / delete / help)
    if ((pressed_ & btn_bit(BTN_MINUS)) && !(top() && !dialog_open() && top()->uses_minus())) show_perf_ = !show_perf_;
    auto consume = [this](uint32_t bits) {
        suppressed_ |= held_ & bits;
        held_ &= ~bits;
        pressed_ &= ~bits;
        repeat_ &= ~bits;
    };

    if (!dialog_open() && top() && (pressed_ & btn_bit(BTN_PLUS))) {  // Plus quits from any screen
        consume(btn_bit(BTN_PLUS));
        request_quit();
    }
    if (!dialog_open() && top()) {
        if (at_root() && sidebar_) {
            int step = (repeat_ & btn_bit(BTN_DOWN)) ? 1 : (repeat_ & btn_bit(BTN_UP)) ? -1 : 0;
            if (step) {
                const int n = static_cast<int>(tabs_.size());
                const int next = tab_ + step;
                if (next >= 0 && next < n) { select_tab(next); last_top_serial_ = 0; }
            }
            if ((pressed_ & btn_bit(BTN_A)) && tab_ >= 0 && tabs_[tab_].activate) {
                tabs_[tab_].activate(*this);
            } else if ((pressed_ & (btn_bit(BTN_RIGHT) | btn_bit(BTN_A))) && focusables_last_ > 0) {
                sidebar_ = false;
                consume(held_);
            }
            consume(held_);  // nothing else reacts while the sidebar has the cursor
        } else if (at_root()) {
            const bool at_left_edge = !focus_known_ || focus_min_.x <= content_left_ + 24;
            if ((pressed_ & btn_bit(BTN_B)) || ((pressed_ & btn_bit(BTN_LEFT)) && at_left_edge)) {
                sidebar_ = true;
                consume(held_);
            }
        } else if (pressed_ & btn_bit(BTN_B)) {
            consume(btn_bit(BTN_B));
            if (top()->on_back(*this)) pop();
        }
    }

    // what ImGui may see: nothing while the sidebar has the cursor; L/R as PageUp/PageDown where the screen allows
    uint32_t allowed = 0;
    // A is not sent: widgets read it themselves (IsItemFocused + App::pressed), so activation never depends on ImGui timing
    const uint32_t nav = btn_bit(BTN_UP) | btn_bit(BTN_DOWN) | btn_bit(BTN_LEFT) | btn_bit(BTN_RIGHT);
    if (dialog_open()) allowed = nav;
    else if (!(at_root() && sidebar_)) allowed = nav | ((top() && top()->page_keys()) ? btn_bit(BTN_L) | btn_bit(BTN_R) | btn_bit(BTN_ZL) | btn_bit(BTN_ZR) : 0);
    feed_imgui(held_ & allowed);
}

void App::feed_imgui(uint32_t h) {
    ImGuiIO& io = ImGui::GetIO();
    uint32_t want = 0;
    if (h & btn_bit(BTN_UP)) want |= 1u << F_UP;
    if (h & btn_bit(BTN_DOWN)) want |= 1u << F_DOWN;
    if (h & btn_bit(BTN_LEFT)) want |= 1u << F_LEFT;
    if (h & btn_bit(BTN_RIGHT)) want |= 1u << F_RIGHT;
    if (h & btn_bit(BTN_A)) want |= 1u << F_A;
    if (h & (btn_bit(BTN_L) | btn_bit(BTN_ZL))) want |= 1u << F_PGUP;
    if (h & (btn_bit(BTN_R) | btn_bit(BTN_ZR))) want |= 1u << F_PGDN;
    for (int k = 0; k < F_COUNT; ++k) {
        const bool on = want & (1u << k), was = fed_ & (1u << k);
        if (on != was) io.AddKeyEvent(kFedKey[k], on);
    }
    fed_ = want;
}

// ---- drawing ----

void App::draw() {
    focusables_last_ = focusables_;
    focusables_ = 0;
    focus_known_ = false;
    Screen* t = top();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    bg->AddRectFilled(ImVec2(0, 0), ImVec2(kWidth, kHeight), ui::col::kBackground);
    if (!t) return;
    const bool root = at_root();
    if (root) draw_sidebar();

    const float x0 = root ? kSidebarW : 0;
    ImGui::SetNextWindowPos(ImVec2(x0, kTitleH));
    ImGui::SetNextWindowSize(ImVec2(kWidth - x0, kHeight - kTitleH - kHintH));
    const std::string name = "##scr" + std::to_string(t->serial);
    // A new top screen, or a dialog just closed (its screen may have been popped meanwhile): give the screen the focus.
    // ImGui re-initialises the cursor of a root window that gets the focus (first item), so a screen we come back to
    // gets its own last focused item back (and keeps its scroll position).
    ImGuiID restore = 0;
    if (!dialog_open() && (t->serial != last_top_serial_ || dialog_was_open_)) {
        ImGui::SetNextWindowFocus();
        if (ImGuiWindow* w = ImGui::FindWindowByName(name.c_str())) restore = w->NavLastIds[0];
        last_top_serial_ = t->serial;
    }
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(root ? 24.0f : 40.0f, 12.0f));
    ImGui::Begin(name.c_str(), nullptr, flags);
    ImGui::PopStyleVar();
    if (restore) {
        ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGui::SetFocusID(restore, ImGui::GetCurrentWindow());
        g.NavInitRequest = false;
        g.NavInitResult.ID = 0;
    }
    content_left_ = ImGui::GetCursorScreenPos().x;
    t->draw(*this);
    ImGui::Dummy(ImVec2(1, 16));  // breathing room under the last row
    ImGui::End();
    draw_chrome(t, root);
    draw_dialog();
    dialog_was_open_ = dialog_open();
}

void App::draw_sidebar() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    dl->AddRectFilled(ImVec2(0, kTitleH), ImVec2(kSidebarW, kHeight - kHintH), ui::col::kSidebar);
    float y = kTitleH + 16;
    for (int i = 0; i < static_cast<int>(tabs_.size()); ++i) {
        if (tabs_[i].bottom) y = std::max(y, kHeight - kHintH - 16 - 52 - 16);
        if (tabs_[i].separator_before || tabs_[i].bottom) {
            dl->AddLine(ImVec2(24, y + 8), ImVec2(kSidebarW - 24, y + 8), IM_COL32(81, 81, 81, 255));
            y += 16;
        }
        const ImVec2 a(16, y), b(kSidebarW - 16, y + 52);
        const bool cur = i == tab_;
        if (cur && sidebar_ && !dialog_open()) ui::focus_frame(dl, a, b);
        if (cur) dl->AddRectFilled(ImVec2(a.x + 8, a.y + 12), ImVec2(a.x + 12, b.y - 12), ui::col::kAccent);
        ui::text_clipped(dl, ImVec2(a.x + 24, a.y + (52 - ui::kFontText) / 2), b.x - 8, tabs_[i].name, cur ? ui::col::kAccent : ui::col::kText,
                         ui::kFontText);
        y += 56;
    }
}

void App::draw_chrome(Screen* t, bool root) {
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    // title bar
    const std::string title = root ? app_title : t->title();
    ui::text_clipped(dl, ImVec2(40, (kTitleH - ui::kFontTitle) / 2), kWidth - 40, title, ui::col::kText, ui::kFontTitle);
    dl->AddLine(ImVec2(30, kTitleH - 1), ImVec2(kWidth - 30, kTitleH - 1), IM_COL32(255, 255, 255, 255));
    if (show_perf_) {
        char perf[64];
        const ImGuiIO& io = ImGui::GetIO();
        std::snprintf(perf, sizeof(perf), "%.1f ms  %.0f fps  %d vtx", 1000.0f / std::max(io.Framerate, 1.0f), io.Framerate, io.MetricsRenderVertices);
        const float w = ui::text_width(perf, ui::kFontSmall);
        dl->AddRectFilled(ImVec2(kWidth - 50 - w, 20), ImVec2(kWidth - 30, 50), IM_COL32(0, 0, 0, 200), 4);
        ui::text_clipped(dl, ImVec2(kWidth - 40 - w, 26), kWidth, perf, ui::col::kAccent, ui::kFontSmall);
    }
    // hint bar
    const float hy = kHeight - kHintH;
    dl->AddLine(ImVec2(30, hy), ImVec2(kWidth - 30, hy), IM_COL32(255, 255, 255, 255));
    std::vector<Hint> hints;
    if (dialog_open()) {
        const Dialog& d = dialogs_.front();
        if (d.number || d.text_entry) hints = {{BTN_A, "OK"}, {BTN_B, "Cancel"}};
        else if (!d.busy) {
            hints.push_back({BTN_A, "OK"});
            if (d.cancelable) hints.push_back({BTN_B, "Cancel"});
        }
    } else if (root && sidebar_) {
        if (tab_ >= 0 && tabs_[tab_].activate) hints.push_back({BTN_A, tabs_[tab_].name});
        else if (focusables_last_ > 0) hints.push_back({BTN_A, "Open"});
        hints.push_back({BTN_PLUS, "Quit"});
    } else {
        hints.push_back({BTN_A, "OK"});
        hints.push_back({BTN_B, "Back"});
        t->hints(hints);
        if (t->page_keys()) { hints.push_back({BTN_L, ""}); hints.push_back({BTN_R, "Page"}); }
        if (root) hints.push_back({BTN_PLUS, "Quit"});
    }
    // right-aligned, in order
    float total = 0;
    std::vector<float> widths;
    for (const auto& h : hints) {
        float w = ui::kFontText + 6 + (h.text.empty() ? 0 : ui::text_width(h.text, ui::kFontText) + 26);
        if (h.btn == BTN_ZL || h.btn == BTN_ZR || h.btn == BTN_L || h.btn == BTN_R) w += 10;
        widths.push_back(w);
        total += w;
    }
    float x = kWidth - 50 - total;
    const float cy = hy + kHintH / 2;
    for (size_t i = 0; i < hints.size(); ++i) {
        float gw = ui::button_glyph(dl, ImVec2(x, cy), hints[i].btn, ui::kFontText);
        if (!hints[i].text.empty())
            ui::text_clipped(dl, ImVec2(x + gw + 6, cy - ui::kFontText / 2), kWidth, hints[i].text, ui::col::kText, ui::kFontText);
        x += widths[i];
    }
}

void App::draw_dialog() {
    if (dialogs_.empty()) return;
    Dialog& d = dialogs_.front();
    const std::string name = "##dlg" + std::to_string(d.id);
    if (!d.opened) {
        ImGui::OpenPopup(name.c_str());
        d.opened = true;
        d.shown_frame = frame_;
    }
    ImGui::SetNextWindowPos(ImVec2(kWidth / 2, kHeight / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(780, 0));
    const ImGuiWindowFlags f = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                               ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36, 30));
    if (!ImGui::BeginPopupModal(name.c_str(), nullptr, f)) {
        ImGui::PopStyleVar();
        return;
    }
    ImGui::PopStyleVar();
    // no input on the frame the dialog appears: the press that opened it must not also answer it
    const bool fresh = d.shown_frame == frame_;
    const bool a = !fresh && (pressed_ & btn_bit(BTN_A)), b = !fresh && (pressed_ & btn_bit(BTN_B));
    if (d.number) {
        ui::text(d.rq.title, ui::col::kText, ui::kFontTitle);
        ui::text(d.rq.hint + "  (type the digits, Backspace deletes)", ui::col::kTextDim, ui::kFontSmall);
        for (char c : typed_)
            if (c >= '0' && c <= '9' && static_cast<int>(d.digits.size()) < d.rq.digits) d.digits += c;
        for (int i = 0; i < backspaces_ && !d.digits.empty(); ++i) d.digits.pop_back();
        ui::spacer(10);
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(p, ImVec2(p.x + w, p.y + 50), ui::col::kFocus2, 4.0f, 2.0f);
        const bool empty = d.digits.empty();
        ui::text_clipped(dl, ImVec2(p.x + 14, p.y + 13), p.x + w - 14, empty ? std::to_string(d.rq.initial) : d.digits,
                         empty ? ui::col::kDisabled : ui::col::kText, ui::kFontTitle);
        ImGui::Dummy(ImVec2(w, 50));
        if (a) {
            NumberRequest rq = d.rq;
            const std::string digits = d.digits;
            close_dialog([rq, digits]() {
                if (!digits.empty() && rq.done) rq.done(std::stoll(digits));
            });
        } else if (b) {
            close_dialog({});
        }
        ImGui::EndPopup();
        return;
    }
    if (d.text_entry) {  // PC only (the Switch uses swkbd): type, Backspace deletes, A (Enter) = OK
        if (!d.entered_init) { d.entered = d.trq.initial; d.entered_init = true; }
        ui::text(d.trq.title, ui::col::kText, ui::kFontTitle);
        ui::text(d.trq.hint + "  (type, Backspace deletes)", ui::col::kTextDim, ui::kFontSmall);
        for (char c : typed_)
            if (c >= 0x20 && c < 0x7F && static_cast<int>(d.entered.size()) < d.trq.max_len) d.entered += c;
        for (int i = 0; i < backspaces_ && !d.entered.empty(); ++i) d.entered.pop_back();
        ui::spacer(10);
        ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRect(p, ImVec2(p.x + w, p.y + 50), ui::col::kFocus2, 4.0f, 2.0f);
        ui::text_clipped(dl, ImVec2(p.x + 14, p.y + 13), p.x + w - 14, d.entered.empty() ? std::string("(empty)") : d.entered,
                         d.entered.empty() ? ui::col::kDisabled : ui::col::kText, ui::kFontTitle);
        ImGui::Dummy(ImVec2(w, 50));
        if (a) {
            TextRequest rq = d.trq;
            const std::string v = d.entered;
            close_dialog([rq, v]() { if (rq.done) rq.done(v); });
        } else if (b) {
            close_dialog({});
        }
        ImGui::EndPopup();
        return;
    }
    ui::text(d.text);
    if (d.busy) {
        if (frame_ > d.shown_frame + 1 && d.busy_fn) {
            auto fn = std::move(d.busy_fn);
            d.busy_fn = nullptr;
            close_dialog([fn]() { fn(); });
        }
        ImGui::EndPopup();
        return;
    }
    ui::spacer(18);
    const int n = static_cast<int>(d.buttons.size());
    const float avail = ImGui::GetContentRegionAvail().x;
    const float gap = 16;
    float bw = (avail - gap * (n - 1)) / std::max(1, n);
    // labels that do not fit side by side: one full-width button per line (Up/Down move between them)
    bool stacked = false;
    for (const auto& btn : d.buttons) stacked = stacked || ui::text_width(btn.label, ui::kFontText) + 24 > bw;
    if (stacked) bw = avail;
    std::function<void()> chosen;
    bool clicked = false;
    for (int i = 0; i < n; ++i) {
        if (i && !stacked) ImGui::SameLine(0, gap);
        if (i && stacked) ImGui::Dummy(ImVec2(1, 2));
        ImGui::PushID(i);
        ImGui::InvisibleButton("##btn", ImVec2(bw, 52), ImGuiButtonFlags_EnableNav);
        const bool act = ImGui::IsItemFocused() && a;
        if (i == 0) ImGui::SetItemDefaultFocus();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        dl->AddRectFilled(mn, mx, IM_COL32(80, 80, 80, 255), 6);
        if (ImGui::IsItemFocused()) ui::focus_frame(dl, mn, mx);
        const float tw = ui::text_width(d.buttons[i].label, ui::kFontText);
        ui::text_clipped(dl, ImVec2(mn.x + std::max(8.0f, (bw - tw) / 2), mn.y + (52 - ui::kFontText) / 2), mx.x - 8, d.buttons[i].label,
                         ImGui::IsItemFocused() ? ui::col::kAccent : ui::col::kText, ui::kFontText);
        ImGui::PopID();
        if (act && !clicked) { clicked = true; chosen = d.buttons[i].action; }
    }
    if (clicked) close_dialog(chosen ? chosen : std::function<void()>());
    else if (b && d.cancelable) close_dialog(d.on_cancel);
    ImGui::EndPopup();
}

void App::frame_end() {
    bool ran = false;
    for (int guard = 0; guard < 64 && !deferred_.empty(); ++guard) {
        auto batch = std::move(deferred_);
        deferred_.clear();
        for (auto& fn : batch) fn();
        ran = true;
    }
    if (ran) suppress_held();
}
