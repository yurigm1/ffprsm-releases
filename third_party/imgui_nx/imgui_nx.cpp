// ftpd is a server implementation based on the following:
// - RFC  959 (https://tools.ietf.org/html/rfc959)
// - RFC 3659 (https://tools.ietf.org/html/rfc3659)
// - suggested implementation details from https://cr.yp.to/ftp/filesystem.html
// - Deflate transmission mode for FTP
//   (https://tools.ietf.org/html/draft-preston-ftpext-deflate-04)
//
// The MIT License (MIT)
//
// Copyright (C) 2026 Michael Theall
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

//
// ffxsm: trimmed copy of ftpd's source/switch/imgui_nx.cpp (see NOTICE). Removed: touch-to-mouse, mouse, USB keyboard,
// right-stick mouse, ZL/ZR as mouse buttons, the swkbd text bridge, font loading, the 1080p switch (the app always lays
// out and renders at 1280x720; the console scales it when docked). Input is fed by the application.

#include "imgui_nx.h"

#include <imgui.h>

#include <switch.h>

#include <chrono>

namespace
{
/// \brief Whether application is focused
bool s_focused = true;

/// \brief Applet hook cookie
AppletHookCookie s_appletHookCookie;

/// \brief Handle applet hook
void handleAppletHook (AppletHookType const hook_, void *const param_)
{
	(void)param_;
	if (hook_ == AppletHookType_OnFocusState)
		s_focused = (appletGetFocusState () == AppletFocusState_InFocus);
}
}

bool imgui::nx::init ()
{
	auto &io = ImGui::GetIO ();

	appletHook (&s_appletHookCookie, handleAppletHook, nullptr);
	handleAppletHook (AppletHookType_OnFocusState, nullptr);

	// disable imgui.ini file
	io.IniFilename = nullptr;
	io.LogFilename = nullptr;

	// gamepad navigation only; keyboard navigation is enabled for PageUp/PageDown (sent for L/R)
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad | ImGuiConfigFlags_NavEnableKeyboard |
	                  ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoMouseCursorChange;
	io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
	io.BackendPlatformName = "Switch (ffxsm)";
	io.MouseDrawCursor     = false;
	return true;
}

void imgui::nx::newFrame ()
{
	auto &io = ImGui::GetIO ();

	io.DisplaySize             = ImVec2 (1280.0f, 720.0f);
	io.DisplayFramebufferScale = ImVec2 (1.0f, 1.0f);

	static auto prev = std::chrono::steady_clock::now ();
	auto const now   = std::chrono::steady_clock::now ();
	io.DeltaTime     = std::chrono::duration<float> (now - prev).count ();
	if (io.DeltaTime <= 0.0f)
		io.DeltaTime = 1.0f / 60.0f;
	prev = now;
}

bool imgui::nx::focused ()
{
	return s_focused;
}

void imgui::nx::exit ()
{
	appletUnhook (&s_appletHookCookie);
}
