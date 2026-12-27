// SPDX-License-Identifier: GPL-2.0-only
#include "tray/assist_dialog.h"
#include "settings/user_settings.h"

#include <commdlg.h>
#include <string>

namespace g25 {
namespace {
constexpr int id_list = 1001;
constexpr int id_add = 1002;
constexpr int id_remove = 1003;
constexpr int id_close = 1004;
constexpr wchar_t dialog_class[] = L"G25AssistGamesDialog";

struct DialogState {
    UserSettings settings;
    HWND list{};
};

void refresh_list(DialogState& state) {
    SendMessageW(state.list, LB_RESETCONTENT, 0, 0);
    for (const auto& game : state.settings.assist_games)
        SendMessageW(state.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(game.c_str()));
}

void save(DialogState& state) {
    (void)write_user_settings(state.settings);
}

void add_game(HWND dialog, DialogState& state) {
    wchar_t file[MAX_PATH]{};
    OPENFILENAMEW open{};
    open.lStructSize = sizeof(open);
    open.hwndOwner = dialog;
    open.lpstrFilter = L"Programs (*.exe)\0*.exe\0All files\0*.*\0";
    open.lpstrFile = file;
    open.nMaxFile = MAX_PATH;
    open.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    open.lpstrTitle = L"Add a game";
    if (!GetOpenFileNameW(&open)) return;
    auto name = normalize_game_name(file);
    if (name.empty()) return;
    if (!assist_game_matches(name, state.settings.assist_games))
        state.settings.assist_games.push_back(std::move(name));
    save(state);
    refresh_list(state);
}

void remove_game(DialogState& state) {
    const auto index = static_cast<int>(SendMessageW(state.list, LB_GETCURSEL, 0, 0));
    if (index < 0 || index >= static_cast<int>(state.settings.assist_games.size())) return;
    state.settings.assist_games.erase(state.settings.assist_games.begin() + index);
    save(state);
    refresh_list(state);
}

LRESULT CALLBACK dialog_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
    case WM_CREATE: {
        auto* created = reinterpret_cast<DialogState*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created));
        CreateWindowW(L"STATIC", L"Games that keep the wheel centered and limit self-steering:",
                      WS_CHILD | WS_VISIBLE, 12, 12, 340, 32, window, nullptr, nullptr, nullptr);
        created->list = CreateWindowW(L"LISTBOX", nullptr,
                                      WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
                                      12, 48, 340, 160, window, reinterpret_cast<HMENU>(id_list), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Add...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      12, 220, 90, 28, window, reinterpret_cast<HMENU>(id_add), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Remove", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      112, 220, 90, 28, window, reinterpret_cast<HMENU>(id_remove), nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                      262, 220, 90, 28, window, reinterpret_cast<HMENU>(id_close), nullptr, nullptr);
        refresh_list(*created);
        return 0;
    }
    case WM_COMMAND:
        if (!state) return 0;
        switch (LOWORD(wparam)) {
        case id_add: add_game(window, *state); return 0;
        case id_remove: remove_game(*state); return 0;
        case id_close: DestroyWindow(window); return 0;
        default: return 0;
        }
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}
}

void show_assist_games_dialog(HWND owner) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = dialog_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = dialog_class;
    RegisterClassExW(&wc);

    DialogState state;
    state.settings = read_user_settings();
    const HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, dialog_class, L"Assisted centering games",
                                        WS_CAPTION | WS_SYSMENU | WS_POPUP,
                                        CW_USEDEFAULT, CW_USEDEFAULT, 380, 300,
                                        owner, nullptr, wc.hInstance, &state);
    if (!dialog) return;
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    MSG message{};
    while (IsWindow(dialog) && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}
}
