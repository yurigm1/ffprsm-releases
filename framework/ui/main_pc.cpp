// SPDX-License-Identifier: MIT
// PC front end (preview and scripted tests): GLFW window + OpenGL 3 renderer.
//   Keyboard: arrows = D-pad, Enter = A, Escape = B, [ ] = L R, ; ' = ZL ZR, PageUp/PageDown = L/R, digits/Backspace in
//   the number dialog.
//   FFSM_SCRIPT="wait:30 Right Down A type:123 A shot:out/a.png B quit" drives the app frame by frame with a fixed time
//   step (same result every run): key tokens are pressed for 3 frames and followed by 8 idle frames. Tokens: A B X Y L R
//   ZL ZR Up Down Left Right Plus Minus (xdotool names work too: Return Escape bracketleft bracketright semicolon
//   apostrophe Prior Next), hold:<key>:<frames>, type:<digits>, back (Backspace), wait:<frames>, shot:<png path>, quit.
#include <GLFW/glfw3.h>
#include "ffsm/project.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <sstream>
#include <string>
#include <vector>

#include "app.hpp"
#include "backends/imgui_impl_opengl3.h"
#include "ffsm/platform.h"
#include "imgui.h"
#include "model.hpp"
#include "screens.hpp"
#include "widgets.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace {

// ---- interactive keyboard ----
uint32_t g_keys = 0;
std::string g_typed;
int g_back = 0;

int btn_for_key(int key) {
    switch (key) {
        case GLFW_KEY_UP: return BTN_UP;
        case GLFW_KEY_DOWN: return BTN_DOWN;
        case GLFW_KEY_LEFT: return BTN_LEFT;
        case GLFW_KEY_RIGHT: return BTN_RIGHT;
        case GLFW_KEY_ENTER: case GLFW_KEY_KP_ENTER: return BTN_A;
        case GLFW_KEY_ESCAPE: return BTN_B;
        case GLFW_KEY_LEFT_BRACKET: case GLFW_KEY_PAGE_UP: return BTN_L;
        case GLFW_KEY_RIGHT_BRACKET: case GLFW_KEY_PAGE_DOWN: return BTN_R;
        case GLFW_KEY_SEMICOLON: return BTN_ZL;
        case GLFW_KEY_APOSTROPHE: return BTN_ZR;
        case GLFW_KEY_X: return BTN_X;
        case GLFW_KEY_Y: return BTN_Y;
        case GLFW_KEY_EQUAL: case GLFW_KEY_KP_ADD: return BTN_PLUS;
        case GLFW_KEY_MINUS: case GLFW_KEY_KP_SUBTRACT: return BTN_MINUS;
        default: return -1;
    }
}

void on_key(GLFWwindow*, int key, int, int action, int) {
    if (key == GLFW_KEY_BACKSPACE && action != GLFW_RELEASE) g_back++;
    const int b = btn_for_key(key);
    if (b < 0) return;
    if (action == GLFW_PRESS) g_keys |= 1u << b;
    else if (action == GLFW_RELEASE) g_keys &= ~(1u << b);
}

void on_char(GLFWwindow*, unsigned int c) {
    if (c >= 0x20 && c < 0x7F) g_typed += static_cast<char>(c);  // printable ASCII; the number dialog keeps only the digits
}

// ---- scripted input ----
int btn_for_name(const std::string& n) {
    static const struct { const char* name; int btn; } map[] = {
        {"A", BTN_A}, {"B", BTN_B}, {"X", BTN_X}, {"Y", BTN_Y}, {"L", BTN_L}, {"R", BTN_R}, {"ZL", BTN_ZL}, {"ZR", BTN_ZR},
        {"Up", BTN_UP}, {"Down", BTN_DOWN}, {"Left", BTN_LEFT}, {"Right", BTN_RIGHT}, {"Plus", BTN_PLUS}, {"Minus", BTN_MINUS},
        {"Return", BTN_A}, {"Escape", BTN_B}, {"bracketleft", BTN_L}, {"bracketright", BTN_R}, {"semicolon", BTN_ZL},
        {"apostrophe", BTN_ZR}, {"Prior", BTN_L}, {"Next", BTN_R}, {"Page_Up", BTN_L}, {"Page_Down", BTN_R},
    };
    for (const auto& m : map)
        if (n == m.name) return m.btn;
    return -1;
}

struct Step {
    enum Kind { Hold, Idle, Type, Back, Shot, Quit } kind;
    int btn = -1;
    int frames = 0;
    std::string text;
};

struct Script {
    std::deque<Step> steps;
    bool active = false;
    int left = 0;  // frames left in the current step

    void parse(const std::string& s) {
        std::istringstream in(s);
        std::string tok;
        while (in >> tok) {
            if (tok.compare(0, 5, "wait:") == 0) steps.push_back({Step::Idle, -1, std::atoi(tok.c_str() + 5)});
            else if (tok.compare(0, 5, "type:") == 0) { steps.push_back({Step::Type, -1, 1, tok.substr(5)}); steps.push_back({Step::Idle, -1, 4}); }
            else if (tok == "back") { steps.push_back({Step::Back, -1, 1}); steps.push_back({Step::Idle, -1, 4}); }
            else if (tok.compare(0, 5, "shot:") == 0) steps.push_back({Step::Shot, -1, 1, tok.substr(5)});
            else if (tok == "quit") steps.push_back({Step::Quit});
            else if (tok.compare(0, 5, "hold:") == 0) {
                const std::string rest = tok.substr(5);
                const size_t c = rest.find(':');
                const int b = btn_for_name(rest.substr(0, c));
                if (b >= 0) { steps.push_back({Step::Hold, b, c == std::string::npos ? 30 : std::atoi(rest.c_str() + c + 1)}); steps.push_back({Step::Idle, -1, 8}); }
            } else {
                const int b = btn_for_name(tok);
                if (b < 0) { std::fprintf(stderr, "script: unknown token %s\n", tok.c_str()); continue; }
                steps.push_back({Step::Hold, b, 3});
                steps.push_back({Step::Idle, -1, 8});
            }
        }
        active = true;
    }
    // One frame of input. Sets `shot` to a path when a screenshot is due after this frame.
    void next(RawInput& in, std::string& shot, bool& quit) {
        while (!steps.empty()) {
            Step& st = steps.front();
            if (st.kind == Step::Shot) { shot = st.text; steps.pop_front(); return; }
            if (st.kind == Step::Quit) { quit = true; return; }
            if (left == 0) left = st.frames > 0 ? st.frames : 1;
            if (st.kind == Step::Hold) in.held |= 1u << st.btn;
            if (st.kind == Step::Type && left == 1) in.typed += st.text;
            if (st.kind == Step::Back && left == 1) in.backspaces++;
            if (--left == 0) steps.pop_front();
            return;
        }
        quit = true;  // script finished
    }
};

void save_png(const std::string& path, int w, int h) {
    std::vector<unsigned char> px(static_cast<size_t>(w) * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    std::vector<unsigned char> flipped(px.size());
    for (int y = 0; y < h; ++y) std::memcpy(&flipped[static_cast<size_t>(y) * w * 4], &px[static_cast<size_t>(h - 1 - y) * w * 4], static_cast<size_t>(w) * 4);
    for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 255;
    if (!stbi_write_png(path.c_str(), w, h, 4, flipped.data(), w * 4)) std::fprintf(stderr, "screenshot: cannot write %s\n", path.c_str());
    else std::printf("screenshot %s\n", path.c_str());
}

}  // namespace

int main(int, char**) {
    if (!glfwInit()) { std::fprintf(stderr, "glfwInit failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    GLFWwindow* win = glfwCreateWindow(1280, 720, ffsm::project::kAppName, nullptr, nullptr);
    if (!win) { std::fprintf(stderr, "glfwCreateWindow failed\n"); return 1; }
    glfwMakeContextCurrent(win);
    Script script;
    if (const char* s = std::getenv("FFSM_SCRIPT"); s && *s) script.parse(s);
    glfwSwapInterval(script.active ? 0 : 1);
    glfwSetKeyCallback(win, on_key);
    glfwSetCharCallback(win, on_char);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NoMouse |
                      ImGuiConfigFlags_NoMouseCursorChange;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    ui::apply_style();
    const char* font_env = std::getenv("FFSM_FONT");
    if (!(font_env && ui::load_font_file(font_env)) && !ui::load_font_file("resources/font/ui_font.ttf"))
        std::fprintf(stderr, "no TTF font found: using ImGui's built-in font\n");
    ImGui_ImplOpenGL3_Init("#version 130");

    Model::get().reload_config();
    ffsm::platform::log(std::string("start ") + ffsm::platform::app_version() + " (imgui pc)");
    App app;
    app.app_title = std::string(ffsm::project::kAppName) + " " + ffsm::platform::app_version();
    app.set_tabs(root_tabs());

    double last = glfwGetTime();
    while (!glfwWindowShouldClose(win) && !app.quit_requested) {
        glfwPollEvents();
        RawInput in;
        std::string shot;
        bool quit = false;
        float dt;
        if (script.active) {
            script.next(in, shot, quit);
            dt = 1.0f / 60.0f;
        } else {
            in.held = g_keys;
            in.typed = g_typed;
            in.backspaces = g_back;
            g_typed.clear();
            g_back = 0;
            const double now = glfwGetTime();
            dt = static_cast<float>(now - last);
            if (dt <= 0) dt = 1.0f / 60.0f;
            last = now;
        }
        if (quit) break;
        int fw, fh;
        glfwGetFramebufferSize(win, &fw, &fh);
        io.DisplaySize = ImVec2(layout::kWidth, layout::kHeight);
        io.DisplayFramebufferScale = ImVec2(fw / layout::kWidth, fh / layout::kHeight);
        io.DeltaTime = dt;
        app.frame_begin(in, dt);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        app.draw();
        ImGui::Render();
        glViewport(0, 0, fw, fh);
        glClearColor(45 / 255.0f, 45 / 255.0f, 45 / 255.0f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!shot.empty()) save_png(shot, fw, fh);
        glfwSwapBuffers(win);
        app.frame_end();
    }
    join_workers();  // first: no thread may outlive the renderer or the process (framework/docs/LESSONS.md, detached threads)
    run_exit_hooks();
    ffsm::platform::http_shutdown();  // libcurl global cleanup, once, after every network thread is done
    ImGui_ImplOpenGL3_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
