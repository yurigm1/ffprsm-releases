// SPDX-License-Identifier: MIT
// GAME FILE: the Gil mod area of FFPR (mod area 1, docs/MODS_ROADMAP_FFPR.md). One entry in the save detail's Mods grid: "Gil" (A types the amount,
// clamped to 0..9.999.999; there is no quick set any more). Patterns: framework/docs/UI_STANDARDS.md. The value lives in userData.owendGil in all
// six games (ffpr::set_gil).
#include <algorithm>

#include "game/ffpr_format.h"
#include "logic/ui_logic.hpp"
#include "screens.hpp"
#include "widgets.hpp"

using namespace ffsm;

namespace {

int64_t current_gil(const EditCtx& c) {
    int64_t g = 0;
    return ffpr::get_gil(c.cur, g) ? g : -1;
}

// Writes `v` (already inside 0..kGilMax) and refreshes the pending list; says so when the slot has no Gil.
void put_gil(App& app, const Ctx& ctx, int64_t v) {
    if (!ffpr::set_gil(ctx->cur, v)) { app.message("This save has no Gil value that can be set."); return; }
    ctx->touched();
}

void ask_gil(App& app, Ctx ctx) {
    App::NumberRequest rq;
    rq.title = "Gil";
    rq.hint = "0 to " + ffpr::group_digits(ffpr::kGilMax);
    rq.initial = std::max<int64_t>(0, current_gil(*ctx));
    rq.digits = uilogic::number_digits(static_cast<uint32_t>(ffpr::kGilMax));  // 9.999.999 -> 7 digits
    App* a = &app;
    rq.done = [ctx, a](int64_t v) { put_gil(*a, ctx, std::clamp<int64_t>(v, 0, ffpr::kGilMax)); };
    app.ask_number(std::move(rq));
}

ModEntryRegistrar gil_entry({10, "Gil",
                             [](const EditCtx& c) {
                                 const int64_t g = current_gil(c);
                                 return g < 0 ? std::string("?") : ffpr::group_digits(g);
                             },
                             [](App& a, Ctx c) { ask_gil(a, std::move(c)); },
                             [](const EditCtx& c) { return current_gil(c) >= 0; }});

}  // namespace
