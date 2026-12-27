// SPDX-License-Identifier: GPL-2.0-only
#include "device/g25_device.h"
#include "settings/user_settings.h"
#include "protocol/logitech_protocol.h"
#include "tray/assist_dialog.h"
#include "tray/virtual_g29.h"
#include "tray/resource.h"

#include <algorithm>
#include <shellapi.h>
#include <string>

namespace {
using namespace g25;
constexpr UINT tray_callback = WM_APP + 1;
constexpr UINT timer_id = 1;
constexpr UINT icon_id = 1;
constexpr UINT cmd_rotation_base = 100;
constexpr UINT cmd_strength_base = 200;
constexpr UINT cmd_weight_base = 220;
constexpr UINT cmd_exit = 301;
constexpr UINT cmd_vg29_toggle = 302;
constexpr UINT cmd_assist_games = 303;
constexpr int rotations[]{180, 360, 540, 900};
constexpr int strengths[]{100, 80, 60, 40, 20};
constexpr int weights[]{100, 80, 60, 40, 20, 15, 10, 5};
UINT taskbar_created{};
NOTIFYICONDATAW icon{};
UserSettings settings;
std::wstring status = L"Starting...";
std::wstring applied_path;
std::wstring pending_path;
int applied_rotation{};
bool g25_present{};   // a physical G25 was enumerable at the last check (hidden by HidHide in G29 mode)
enum class ApplyResult { complete, retry, retry_slow };

void add_icon(HWND window) {
    icon = {};
    icon.cbSize = sizeof(icon);
    icon.hWnd = window;
    icon.uID = icon_id;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    icon.uCallbackMessage = tray_callback;
    icon.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_G25_CONTROL));
    wcscpy_s(icon.szTip, L"G25 Control");
    Shell_NotifyIconW(NIM_ADD, &icon);
    icon.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &icon);
}

ApplyResult apply_to_wheel() {
    try {
        const auto devices = enumerate_wheels();
        const auto found = std::find_if(devices.begin(), devices.end(), [](const DeviceInfo& info) {
            return info.vid == logitech_vid && identify_model(info.pid, info.revision) == Model::g25;
        });
        g25_present = found != devices.end();
        if (found == devices.end()) {
            // While G29 mode is on, the bridge hides the physical G25 from other
            // processes (HidHide), so not seeing it here is normally expected -
            // unless the bridge itself reports the wheel stopped responding.
            status = L"G25 not connected";
            if (vg29::presence() == vg29::Presence::installed) {
                const auto vs = vg29::status();
                const bool up = vs.run == vg29::RunState::running || vs.run == vg29::RunState::starting;
                if (up) {
                    if (vs.wheel_lost) status = L"G29 mode - G25 disconnected";
                    else status = L"G29 mode active - " + std::to_wstring(settings.rotation) + L" deg";
                }
            }
            applied_path.clear();
            pending_path.clear();
            applied_rotation = 0;
            return ApplyResult::complete;
        }
        if (found->pid != g25_pid) {
            require_g25_writer(*found, true);
            WriterLock lock;
            HidTransport transport(*found, Access::write);
            transport.send(stop_all());
            transport.send(disable_autocenter());
            transport.send(native_mode());
            status = L"Switching to G25 mode...";
            applied_path.clear();
            pending_path.clear();
            return ApplyResult::retry;
        }
        if (applied_path == found->path && applied_rotation == settings.rotation) {
            status = L"G25 ready - " + std::to_wstring(settings.rotation) + L" deg";
            pending_path.clear();
            return ApplyResult::complete;
        }
        // A game (its g25ff.dll) or the bridge holds the wheel. Do NOT write from
        // here - sending SET_RANGE / STOP_ALL / F5 mid-session yanks the wheel
        // off centre. The holder watches HKCU\Software\g25-driver and applies the
        // new range live (SET_RANGE only); we just reconcile once the game exits.
        if (!WriterLock::available()) {
            status = L"G25 in use - " + std::to_wstring(settings.rotation) + L" deg";
            pending_path.clear();
            return ApplyResult::retry_slow;
        }
        if (pending_path != found->path) {
            pending_path = found->path;
            status = L"Waiting for G25 calibration...";
            return ApplyResult::retry;
        }
        require_g25_writer(*found, false);
        WriterLock lock;
        HidTransport transport(*found, Access::write);
        transport.send(set_range(settings.rotation));
        transport.send(stop_all());
        transport.send(disable_autocenter());
        applied_path = found->path;
        pending_path.clear();
        applied_rotation = settings.rotation;
        status = L"G25 ready - " + std::to_wstring(settings.rotation) + L" deg";
        return ApplyResult::complete;
    } catch (...) {
        status = L"G25 busy - retrying";
        return ApplyResult::retry_slow;
    }
}

void apply_or_retry(HWND window) {
    switch (apply_to_wheel()) {
    case ApplyResult::retry:      SetTimer(window, timer_id, 1000, nullptr); break;
    case ApplyResult::retry_slow: SetTimer(window, timer_id, 4000, nullptr); break; // e.g. wheel held by a game
    case ApplyResult::complete:   KillTimer(window, timer_id); break;
    }
}

void show_menu(HWND window) {
    settings = read_user_settings();
    apply_or_retry(window);   // refresh the status line (G25 / G29 mode) on open
    HMENU menu = CreatePopupMenu();
    HMENU rotation_menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, status.c_str());

    const bool vg29_installed = vg29::presence() == vg29::Presence::installed;
    bool vg29_on = false;
    if (vg29_installed) {
        const auto vg29_status = vg29::status();
        vg29_on = vg29_status.run == vg29::RunState::running ||
                  vg29_status.run == vg29::RunState::starting;
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    for (UINT i = 0; i < std::size(rotations); ++i) {
        const auto text = std::to_wstring(rotations[i]) + L" deg";
        AppendMenuW(rotation_menu, MF_STRING | (settings.rotation == rotations[i] ? MF_CHECKED : 0),
                    cmd_rotation_base + i, text.c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(rotation_menu), L"Maximum rotation");

    HMENU strength_menu = CreatePopupMenu();
    for (UINT i = 0; i < std::size(strengths); ++i) {
        const auto text = std::to_wstring(strengths[i]) + L"%";
        AppendMenuW(strength_menu, MF_STRING | (settings.assist_strength == strengths[i] ? MF_CHECKED : 0),
                    cmd_strength_base + i, text.c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(strength_menu), L"Centering strength");

    HMENU weight_menu = CreatePopupMenu();
    for (UINT i = 0; i < std::size(weights); ++i) {
        const auto text = std::to_wstring(weights[i]) + L"%";
        AppendMenuW(weight_menu, MF_STRING | (settings.assist_weight == weights[i] ? MF_CHECKED : 0),
                    cmd_weight_base + i, text.c_str());
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(weight_menu), L"Steering weight");
    AppendMenuW(menu, MF_STRING, cmd_assist_games, L"Assisted centering games...");

    if (vg29_installed) {
        // Starting G29 mode without a G25 just churns the service (worker can't
        // find the wheel, gives up after retries). Block it until one is plugged.
        const bool blocked = !vg29_on && !g25_present;
        AppendMenuW(menu, MF_STRING | (vg29_on ? MF_CHECKED : 0) | (blocked ? MF_GRAYED : 0),
                    cmd_vg29_toggle, blocked ? L"G29 Mode (connect the G25 first)" : L"G29 Mode");
    }

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, cmd_exit, L"Exit");
    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(window);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, point.x, point.y, 0, window, nullptr);
    DestroyMenu(menu);
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == taskbar_created) { add_icon(window); return 0; }
    switch (message) {
    case WM_CREATE:
        settings = read_user_settings();
        add_icon(window);
        PostMessageW(window, WM_TIMER, timer_id, 0);
        return 0;
    case WM_TIMER:
        if (wparam == timer_id) apply_or_retry(window);
        return 0;
    case WM_DEVICECHANGE:
        applied_path.clear();
        pending_path.clear();
        applied_rotation = 0;
        SetTimer(window, timer_id, 500, nullptr);
        return 0;
    case tray_callback:
        if (LOWORD(lparam) == WM_CONTEXTMENU || LOWORD(lparam) == WM_RBUTTONUP ||
            LOWORD(lparam) == NIN_SELECT || LOWORD(lparam) == NIN_KEYSELECT)
            show_menu(window);
        return 0;
    case WM_COMMAND: {
        const UINT command = LOWORD(wparam);
        if (command >= cmd_rotation_base && command < cmd_rotation_base + std::size(rotations)) {
            settings.rotation = rotations[command - cmd_rotation_base];
            applied_rotation = 0;
            pending_path = applied_path;
            (void)write_user_settings(settings);
            apply_or_retry(window);
            // When a game holds the wheel we don't (and mustn't) write here: the
            // holder - g25ff.dll locally, or the bridge worker in G29 mode -
            // watches this registry value and applies SET_RANGE live. Do NOT
            // bounce the g25vg29 service; that drops the virtual G29 mid-game.
        } else if (command >= cmd_strength_base && command < cmd_strength_base + std::size(strengths)) {
            settings.assist_strength = strengths[command - cmd_strength_base];
            (void)write_user_settings(settings);
        } else if (command >= cmd_weight_base && command < cmd_weight_base + std::size(weights)) {
            settings.assist_weight = weights[command - cmd_weight_base];
            (void)write_user_settings(settings);
        } else if (command == cmd_assist_games) {
            show_assist_games_dialog(window);
            settings = read_user_settings();
        } else if (command == cmd_vg29_toggle) {
            const auto st = vg29::status();
            if (st.run == vg29::RunState::running || st.run == vg29::RunState::starting)
                vg29::stop();
            else if (g25_present)
                vg29::start();
            else
                status = L"Connect the G25 before enabling G29 mode";
            // The wheel comes and goes as the bridge cloaks/uncloaks it; refresh
            // the status line even if no device broadcast arrives.
            SetTimer(window, timer_id, 2000, nullptr);
        } else if (command == cmd_exit) {
            DestroyWindow(window);
        }
        return 0;
    }
    case WM_DESTROY:
        KillTimer(window, timer_id);
        Shell_NotifyIconW(NIM_DELETE, &icon);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(window, message, wparam, lparam);
    }
}
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int) {
    const HANDLE instance_lock = CreateMutexW(nullptr, FALSE, L"Local\\g25-control-tray-v1");
    if (!instance_lock) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) { CloseHandle(instance_lock); return 0; }
    const wchar_t class_name[] = L"G25ControlTrayWindow";
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.lpszClassName = class_name;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_G25_CONTROL));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassExW(&wc)) { CloseHandle(instance_lock); return 1; }
    const HWND window = CreateWindowExW(0, class_name, L"G25 Control", WS_OVERLAPPED,
                                        0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!window) { CloseHandle(instance_lock); return 1; }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    CloseHandle(instance_lock);
    return static_cast<int>(message.wParam);
}
