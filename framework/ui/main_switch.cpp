// SPDX-License-Identifier: MIT
// Switch front end: deko3d renderer (third_party/imgui_nx, from ftpd), gamepad only (touch is never read), the system
// shared font, numbers through the system numpad (swkbd) between two frames. Always renders 1280x720.
#include <switch.h>
#include "ffsm/project.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <deko3d.hpp>
#include <string>

#include "app.hpp"
#include "ffsm/platform.h"
#include "imgui.h"
#include "imgui_deko3d.h"
#include "imgui_nx.h"
#include "model.hpp"
#include "screens.hpp"
#include "widgets.hpp"

extern "C" void userAppInit(void) {
    // network for the diagnostics upload (libcurl); fewer sessions in applet mode (small memory budget)
    SocketInitConfig cfg = *socketGetDefaultInitConfig();
    const AppletType at = appletGetAppletType();
    const bool app_mode = at == AppletType_Application || at == AppletType_SystemApplication;
    cfg.num_bsd_sessions = app_mode ? 12 : 2;
    cfg.sb_efficiency = app_mode ? 8 : 1;
    socketInitialize(&cfg);
    romfsInit();
    plInitialize(PlServiceType_User);
    setsysInitialize();
    setInitialize();
}

extern "C" void userAppExit(void) {
    ffsm::platform::log("exit: closing services");
    setExit();
    setsysExit();
    plExit();
    romfsExit();
    socketExit();
}

namespace {

constexpr unsigned kFbNum = 2;
constexpr unsigned kWidth = 1280, kHeight = 720;
constexpr unsigned kCmdBufSize = 1024 * 1024;

struct Gfx {
    dk::UniqueDevice device;
    dk::UniqueMemBlock fb_mem;
    dk::Image fbs[kFbNum];
    dk::UniqueMemBlock cmd_mem[kFbNum];
    dk::UniqueCmdBuf cmd[kFbNum];
    dk::UniqueQueue queue;
    dk::UniqueSwapchain swapchain;

    void init() {
        device = dk::DeviceMaker{}.create();
        dk::ImageLayout layout;
        dk::ImageLayoutMaker{device}
            .setFlags(DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression)
            .setFormat(DkImageFormat_RGBA8_Unorm)
            .setDimensions(kWidth, kHeight)
            .initialize(layout);
        const uint32_t align = layout.getAlignment();
        const uint64_t size = layout.getSize();
        fb_mem = dk::MemBlockMaker{device, imgui::deko3d::align(kFbNum * size, std::max<unsigned>(align, DK_MEMBLOCK_ALIGNMENT))}
                     .setFlags(DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image)
                     .create();
        std::array<DkImage const*, kFbNum> images;
        for (unsigned i = 0; i < kFbNum; ++i) {
            fbs[i].initialize(layout, fb_mem, i * size);
            images[i] = &fbs[i];
        }
        swapchain = dk::SwapchainMaker{device, nwindowGetDefault(), images}.create();
        for (unsigned i = 0; i < kFbNum; ++i) {
            cmd_mem[i] = dk::MemBlockMaker{device, imgui::deko3d::align(kCmdBufSize, DK_MEMBLOCK_ALIGNMENT)}
                             .setFlags(DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached)
                             .create();
            cmd[i] = dk::CmdBufMaker{device}.create();
            cmd[i].addMemory(cmd_mem[i], 0, cmd_mem[i].getSize());
        }
        queue = dk::QueueMaker{device}.setFlags(DkQueueFlags_Graphics).create();
    }

    void render() {
        const int slot = queue.acquireImage(swapchain);
        auto& cb = cmd[slot];
        cb.clear();
        dk::ImageView color{fbs[slot]};
        cb.bindRenderTargets(&color);
        cb.clearColor(0, DkColorMask_RGBA, 45 / 255.0f, 45 / 255.0f, 45 / 255.0f, 1.0f);
        queue.submitCommands(cb.finishList());
        imgui::deko3d::render(device, queue, cb, slot);
        queue.presentImage(swapchain, slot);
    }

    void exit() {
        queue.waitIdle();
        for (unsigned i = 0; i < kFbNum; ++i) {
            cmd[i] = nullptr;
            cmd_mem[i] = nullptr;
        }
        queue = nullptr;
        swapchain = nullptr;
        fb_mem = nullptr;
        device = nullptr;
    }
};

uint32_t read_buttons(PadState& pad) {
    const u64 k = padGetButtons(&pad);
    uint32_t b = 0;
    auto map = [&](u64 mask, Btn btn) {
        if (k & mask) b |= btn_bit(btn);
    };
    map(HidNpadButton_A, BTN_A);
    map(HidNpadButton_B, BTN_B);
    map(HidNpadButton_X, BTN_X);
    map(HidNpadButton_Y, BTN_Y);
    map(HidNpadButton_L, BTN_L);
    map(HidNpadButton_R, BTN_R);
    map(HidNpadButton_ZL, BTN_ZL);
    map(HidNpadButton_ZR, BTN_ZR);
    map(HidNpadButton_AnyUp, BTN_UP);  // D-pad and both sticks
    map(HidNpadButton_AnyDown, BTN_DOWN);
    map(HidNpadButton_AnyLeft, BTN_LEFT);
    map(HidNpadButton_AnyRight, BTN_RIGHT);
    map(HidNpadButton_Plus, BTN_PLUS);
    map(HidNpadButton_Minus, BTN_MINUS);
    return b;
}

// The system number pad. Blocking (a library applet): App runs it between two frames.
bool swkbd_number(const App::NumberRequest& rq, int64_t& out) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_NumPad);
    swkbdConfigSetHeaderText(&kbd, rq.title.c_str());
    swkbdConfigSetSubText(&kbd, rq.hint.c_str());
    swkbdConfigSetStringLenMax(&kbd, rq.digits);
    const std::string initial = std::to_string(rq.initial);
    swkbdConfigSetInitialText(&kbd, initial.c_str());
    swkbdConfigSetBlurBackground(&kbd, true);
    char buf[64] = {0};
    const Result rc = swkbdShow(&kbd, buf, sizeof(buf));
    swkbdClose(&kbd);
    if (R_FAILED(rc) || !buf[0]) return false;
    char* end = nullptr;
    const long long v = std::strtoll(buf, &end, 10);
    if (end == buf) return false;
    out = v;
    return true;
}

// The system software keyboard for free text (the optional contact e-mail). Blocking, like the numpad. Untested on device.
bool swkbd_text(const App::TextRequest& rq, std::string& out) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;
    swkbdConfigMakePresetDefault(&kbd);
    swkbdConfigSetType(&kbd, SwkbdType_Normal);
    swkbdConfigSetHeaderText(&kbd, rq.title.c_str());
    swkbdConfigSetSubText(&kbd, rq.hint.c_str());
    swkbdConfigSetStringLenMax(&kbd, rq.max_len);
    swkbdConfigSetInitialText(&kbd, rq.initial.c_str());
    swkbdConfigSetBlurBackground(&kbd, true);
    char buf[256] = {0};
    const Result rc = swkbdShow(&kbd, buf, sizeof(buf));
    swkbdClose(&kbd);
    if (R_FAILED(rc)) return false;
    out = buf;  // an empty string clears the field
    return true;
}

}  // namespace

int main(int, char**) {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    imgui::nx::init();
    ui::apply_style();
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    PlFontData font;
    if (R_SUCCEEDED(plGetSharedFontByType(&font, PlSharedFontType_Standard))) ui::load_font_memory(font.address, static_cast<int>(font.size));

    Gfx gfx;
    gfx.init();
    imgui::deko3d::init(gfx.device, kFbNum);

    Model::get().reload_config();
    ffsm::platform::log(std::string("start ") + ffsm::platform::app_version() + " (imgui)");
    {
        App app;
        app.app_title = std::string(ffsm::project::kAppName) + " " + ffsm::platform::app_version();
        app.native_number = swkbd_number;
        app.native_text = swkbd_text;
        app.set_tabs(root_tabs());
        while (appletMainLoop() && !app.quit_requested) {
            padUpdate(&pad);
            RawInput in;
            if (imgui::nx::focused()) in.held = read_buttons(pad);
            imgui::nx::newFrame();
            app.frame_begin(in, io.DeltaTime);
            ImGui::NewFrame();
            app.draw();
            ImGui::Render();
            gfx.render();
            app.frame_end();
        }
    }
    join_workers();  // never leave a thread behind: it crashes the next program (framework/docs/LESSONS.md)
    // The NRO's own file stays open for its romfs until romfsExit(): while it is open the file cannot be renamed or replaced (FFSM Hub's
    // self-update failed with "in use" until this). So close it first; nothing after this point reads romfs.
    romfsExit();
    run_exit_hooks();  // e.g. the hub swaps its own updated NRO in now that nothing runs from it any more
    imgui::nx::exit();
    imgui::deko3d::exit(gfx.queue);
    gfx.exit();
    ImGui::DestroyContext();
    ffsm::platform::http_shutdown();  // libcurl's global state, before userAppExit closes the sockets
    ffsm::platform::log("exit: clean shutdown reached the end of main");
    return 0;
}
