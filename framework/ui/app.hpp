// SPDX-License-Identifier: MIT
// Dear ImGui UI: application loop pieces shared by the PC and Switch front ends.
// One loop: input -> NewFrame -> chrome + top screen (+ dialog) -> Render/present -> deferred actions.
// Everything that changes the screen stack, opens a dialog or blocks (swkbd, SD I/O) is queued during the frame and run
// after it (App::defer), so no screen is ever destroyed while it is being drawn.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "imgui.h"

enum Btn : int { BTN_A, BTN_B, BTN_X, BTN_Y, BTN_L, BTN_R, BTN_ZL, BTN_ZR, BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_PLUS, BTN_MINUS, BTN_COUNT };
constexpr uint32_t btn_bit(Btn b) { return 1u << b; }

// What a front end delivers each frame.
struct RawInput {
    uint32_t held = 0;        // Btn bits currently down
    std::string typed;        // PC only: digits typed this frame (number entry)
    int backspaces = 0;       // PC only
};

struct Hint {
    Btn btn;
    std::string text;
};

class App;

class Screen {
  public:
    virtual ~Screen() = default;
    virtual std::string title() const = 0;
    virtual void draw(App& app) = 0;               // inside the content window
    virtual bool on_back(App&) { return true; }    // B: true = pop this screen
    virtual void on_resume(App&) {}                // top of the stack again after a pop
    virtual bool page_keys() const { return true; }  // L/R (and ZL/ZR) page up/down
    virtual void hints(std::vector<Hint>&) const {}
    // True when the screen reads Minus itself (App::pressed(BTN_MINUS)): then Minus does not toggle the frame-time readout.
    virtual bool uses_minus() const { return false; }
    virtual bool unsaved() const { return false; }  // holds edits that quitting would lose (asks before quitting)
    int serial = 0;  // unique: the ImGui window of this screen is "##scr<serial>"
};

// A sidebar tab of the root screen. Created fresh every time the tab gets the cursor (like the Borealis UI).
struct TabDef {
    std::string name;
    std::function<std::unique_ptr<Screen>()> make;
    bool separator_before = false;
    bool bottom = false;                   // drawn at the bottom of the sidebar (Quit)
    std::function<void(App&)> activate;    // A on the sidebar entry runs this instead of entering the content
};

// Background worker threads still running (network calls, screen_tabs.cpp). Quitting waits until there are none.
int background_jobs();
void join_workers();  // joins every network worker thread (call once before the app exits)
// Runs fn on a joinable worker thread with a 2 MiB stack (libcurl + TLS need it). Never use a detached thread. The thread
// must not touch the UI: share state through a shared_ptr and a mutex, like the Diagnostics tab.
void run_worker(std::function<void()> fn);
// Runs fn once when the app exits normally, after the workers are joined (both mains call run_exit_hooks()). For work that must
// not happen while the NRO runs (FFSM Hub swaps its own updated NRO in here).
void add_exit_hook(std::function<void()> fn);
void run_exit_hooks();

struct DialogButton {
    std::string label;
    std::function<void()> action;
};

class App {
  public:
    App();
    std::string app_title;  // "<app name> <version>"
    void set_tabs(std::vector<TabDef> tabs);

    // ---- screen stack (deferred) ----
    void push(std::unique_ptr<Screen> s);
    void pop(int n = 1);
    void pop_to_root();
    size_t depth() const { return stack_.size(); }

    // ---- dialogs (queued; one shown at a time) ----
    void dialog(std::string text, std::vector<DialogButton> buttons, bool cancelable, std::function<void()> on_cancel = {});
    void message(std::string text) { dialog(std::move(text), {{"OK", {}}}, true); }
    // Non-cancelable "Cancel" / `button` confirmation (bulk actions, writes).
    void confirm(std::string text, std::string button, std::function<void()> go) {
        dialog(std::move(text), {{"Cancel", {}}, {std::move(button), std::move(go)}}, false);
    }
    // Shows `text` for a frame, then runs `fn` (blocking I/O) after that frame.
    void busy(std::string text, std::function<void()> fn);
    bool dialog_open() const { return !dialogs_.empty(); }

    // ---- number entry: Switch = system numpad (swkbd), PC = an in-app numpad dialog ----
    struct NumberRequest {
        std::string title, hint;
        int64_t initial = 0;
        int digits = 6;
        std::function<void(int64_t)> done;
    };
    void ask_number(NumberRequest rq);
    // Set by the Switch front end: blocking swkbd numpad; returns false on cancel.
    std::function<bool(const NumberRequest&, int64_t&)> native_number;

    // ---- text entry (e.g. the optional contact e-mail): Switch = system software keyboard (swkbd), PC = an in-app text dialog ----
    struct TextRequest {
        std::string title, hint, initial;
        int max_len = 60;
        std::function<void(const std::string&)> done;  // called with the entered text (may be empty = cleared); not called on cancel
    };
    void ask_text(TextRequest rq);
    // Set by the Switch front end: blocking swkbd; returns false on cancel.
    std::function<bool(const TextRequest&, std::string&)> native_text;

    void defer(std::function<void()> fn) { deferred_.push_back(std::move(fn)); }

    // ---- input for screens (false while a dialog is open or the sidebar has the cursor) ----
    bool pressed(Btn b) const;
    bool repeated(Btn b) const;  // pressed, or held long enough to repeat

    // ---- widget hooks ----
    bool content_focused() const;           // the cursor is in the screen (not the sidebar, no dialog)
    void note_focus(const ImVec2& min, const ImVec2& max);  // the focused item's rectangle (for Left -> sidebar)
    void note_focusable() { focusables_++; }

    // ---- frame ----
    void frame_begin(const RawInput& in, float dt);  // before ImGui::NewFrame: feeds ImGui's gamepad/nav keys
    void draw();                                     // between NewFrame and Render
    void frame_end();                                // after present: runs the deferred actions
    // Plus / sidebar "Quit": asks first when a screen has unsaved edits, refuses while a background job runs; then sets
    // quit_requested and the front end leaves its main loop (normal cleanup, return from main).
    void request_quit();
    // Ends the app and has the homebrew loader start the NRO `rel` (SD-relative) next. False (nothing happens) when that is impossible.
    bool launch(const std::string& rel);
    bool quit_requested = false;
    uint64_t frame_no() const { return frame_; }

  private:
    struct Dialog {
        int id = 0;
        std::string text;
        std::vector<DialogButton> buttons;
        bool cancelable = false;
        std::function<void()> on_cancel;
        bool opened = false;
        bool busy = false;  // no buttons; `busy_fn` runs once the dialog has been shown
        std::function<void()> busy_fn;
        uint64_t shown_frame = 0;
        bool number = false;  // PC numpad
        NumberRequest rq;
        std::string digits;
        bool text_entry = false;  // PC text entry
        TextRequest trq;
        std::string entered;
        bool entered_init = false;
    };
    void feed_imgui(uint32_t allowed_held);
    void draw_chrome(Screen* top, bool root);
    void draw_sidebar();
    void draw_dialog();
    void close_dialog(std::function<void()> then);
    void select_tab(int index);
    void suppress_held() { suppress_next_ = true; }
    Screen* top() const { return stack_.empty() ? nullptr : stack_.back().get(); }
    bool at_root() const { return stack_.size() == 1; }

    std::vector<std::shared_ptr<Screen>> stack_;  // [0] = root (sidebar + current tab)
    std::vector<TabDef> tabs_;
    int tab_ = -1;
    bool sidebar_ = true;  // root: the cursor is in the sidebar
    std::deque<Dialog> dialogs_;
    std::vector<std::function<void()>> deferred_;
    int next_serial_ = 1;
    int next_dialog_ = 1;
    int last_top_serial_ = 0;
    bool dialog_was_open_ = false;
    bool show_perf_ = false;  // Minus toggles a frame-time readout in the title bar

    // input state
    uint32_t held_ = 0, prev_held_ = 0, suppressed_ = 0, pressed_ = 0, repeat_ = 0;
    float held_time_[BTN_COUNT] = {};
    bool suppress_next_ = false;
    uint32_t fed_ = 0;  // ImGui keys currently reported down (as Btn bits; PageUp = L, PageDown = R)
    std::string typed_;
    int backspaces_ = 0;
    // focus tracking (from the previous frame)
    bool focus_known_ = false;
    ImVec2 focus_min_{}, focus_max_{};
    float content_left_ = 0;
    int focusables_ = 0, focusables_last_ = 0;
    uint64_t frame_ = 0;
};

// Layout constants (1280x720).
namespace layout {
constexpr float kWidth = 1280, kHeight = 720;
constexpr float kTitleH = 72, kHintH = 56;
constexpr float kSidebarW = 300;
}  // namespace layout
