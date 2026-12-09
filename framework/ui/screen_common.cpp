// SPDX-License-Identifier: MIT
// Picker, summary list and the shared edit context.
#include <algorithm>

#include "ffsm/changes.h"
#include "logic/ui_logic.hpp"
#include "screens.hpp"
#include "widgets.hpp"

namespace {
std::vector<ModEntry>& mod_entries() {
    static std::vector<ModEntry> v;
    return v;
}
}  // namespace
void register_mod_entry(ModEntry e) { mod_entries().push_back(std::move(e)); }
std::vector<ModEntry> registered_mod_entries() {
    auto v = mod_entries();
    std::stable_sort(v.begin(), v.end(), [](const ModEntry& a, const ModEntry& b) { return a.order < b.order; });
    return v;
}

void EditCtx::changed() {
    auto ch = ffsm::describe_changes(base, cur);
    pending = ffsm::pending_summary(ch);
    pending_count = 0;
    for (const auto& c : ch) pending_count += static_cast<size_t>(c.count > 0 ? c.count : 1);
    ++version;
}

void EditCtx::touched() {
    ffsm::game::doc_after_edit(cur);
    changed();
}

namespace {

class PickerScreen : public Screen {
  public:
    PickerScreen(std::string title, std::vector<PickOption> opts, uint32_t current, std::function<bool(uint32_t)> choose,
                 std::function<std::string(uint32_t)> note)
        : title_(std::move(title)), opts_(std::move(opts)), current_(current), choose_(std::move(choose)), note_(std::move(note)) {
        for (size_t i = 0; i < opts_.size(); ++i)
            if (opts_[i].value == current_) { cur_index_ = static_cast<int>(i); break; }
    }
    std::string title() const override { return title_; }
    void set_info(std::function<std::string(uint32_t)> f) { info_ = std::move(f); }
    bool uses_minus() const override { return static_cast<bool>(info_); }
    void hints(std::vector<Hint>& h) const override { if (info_) h.push_back({BTN_MINUS, "Info"}); }
    void draw(App& app) override {
        const bool long_list = opts_.size() > 20;
        ui::header(title_ + " (" + std::to_string(opts_.size()) + " options, B cancels" + (long_list ? ", L/R page" : "") + ")");
        ui::grid("##pick", static_cast<int>(opts_.size()), long_list ? 3 : 1, [&](int i) {
            const auto& o = opts_[i];
            const bool act = ui::row("o", o.label, o.value == current_ ? "current" : o.detail);
            if (info_ && ImGui::IsItemFocused() && app.pressed(BTN_MINUS)) {
                const std::string text = info_(o.value);
                app.message(text.empty() ? o.label + "\n\nNo description is known for this one." : text);
                return;
            }
            if (!act) return;
            const uint32_t v = o.value;
            if (!choose_(v)) return;  // stay: the callback showed why
            const std::string text = note_ ? note_(v) : std::string();
            app.pop();
            if (!text.empty()) app.message(text);
        }, cur_index_);
    }

  private:
    std::string title_;
    std::vector<PickOption> opts_;
    uint32_t current_;
    std::function<bool(uint32_t)> choose_;
    std::function<std::string(uint32_t)> note_;
    std::function<std::string(uint32_t)> info_;
    int cur_index_ = 0;
};

class SummaryScreen : public Screen {
  public:
    SummaryScreen(std::string title, std::vector<SummaryRow> rows) : title_(std::move(title)), rows_(std::move(rows)) {}
    std::string title() const override { return title_; }
    void draw(App&) override {
        // every line has the same height (headers included), so the clipper can skip what is off screen
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(rows_.size()));
        while (clip.Step()) {
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& r = rows_[i];
                ImGui::PushID(i);
                if (r.header) {
                    const float w = ImGui::GetContentRegionAvail().x;
                    ImGui::Dummy(ImVec2(w, ui::kRowH));
                    const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                    ImDrawList* dl = ImGui::GetWindowDrawList();
                    dl->AddRectFilled(ImVec2(mn.x + 4, mx.y - 30), ImVec2(mn.x + 8, mx.y - 8), ui::col::kHeaderBar);
                    ui::text_clipped(dl, ImVec2(mn.x + 18, mx.y - 31), mx.x, r.label, ui::col::kText, ui::kFontHeader);
                    dl->AddLine(ImVec2(mn.x, mx.y - 1), ImVec2(mx.x, mx.y - 1), ui::col::kLine);
                } else if (ui::row("r", r.label, r.value) && r.action) {
                    r.action();
                }
                ImGui::PopID();
            }
        }
    }

  private:
    std::string title_;
    std::vector<SummaryRow> rows_;
};

}  // namespace

void push_picker(App& app, const std::string& title, std::vector<PickOption> options, uint32_t current,
                 std::function<bool(uint32_t)> choose, std::function<std::string(uint32_t)> note,
                 std::function<std::string(uint32_t)> info) {
    auto p = std::make_unique<PickerScreen>(title, std::move(options), current, std::move(choose), std::move(note));
    p->set_info(std::move(info));
    app.push(std::move(p));
}

void push_summary(App& app, const std::string& title, std::vector<SummaryRow> rows) {
    app.push(std::make_unique<SummaryScreen>(title, std::move(rows)));
}
