// SPDX-License-Identifier: GPL-2.0-only
#include "settings/user_settings.h"
#include <windows.h>
#include <algorithm>
#include <cwctype>

namespace g25 {
namespace {
constexpr wchar_t settings_path[] = L"Software\\g25-driver";

int read_dword(HKEY key, const wchar_t* name, int fallback) noexcept {
    DWORD value{};
    DWORD size = sizeof(value);
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return fallback;
    return static_cast<int>(value);
}

std::vector<std::wstring> read_games(HKEY key) {
    DWORD type = 0;
    DWORD size = 0;
    const auto query = RegGetValueW(key, nullptr, L"AssistGames", RRF_RT_REG_MULTI_SZ, &type, nullptr, &size);
    if (query == ERROR_FILE_NOT_FOUND) return {};
    if (query != ERROR_SUCCESS || size < sizeof(wchar_t)) return {};
    std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
    if (RegGetValueW(key, nullptr, L"AssistGames", RRF_RT_REG_MULTI_SZ, &type, buffer.data(), &size) != ERROR_SUCCESS)
        return {};
    std::vector<std::wstring> games;
    for (const wchar_t* cursor = buffer.data(); *cursor; cursor += std::wcslen(cursor) + 1) {
        auto name = normalize_game_name(cursor);
        if (name.empty()) continue;
        if (std::find(games.begin(), games.end(), name) == games.end()) games.push_back(std::move(name));
    }
    return games;
}

std::vector<wchar_t> pack_games(const std::vector<std::wstring>& games) {
    std::vector<wchar_t> packed;
    for (const auto& game : games) {
        const auto name = normalize_game_name(game);
        if (name.empty()) continue;
        packed.insert(packed.end(), name.begin(), name.end());
        packed.push_back(L'\0');
    }
    packed.push_back(L'\0');
    if (packed.size() == 1) packed.push_back(L'\0');
    return packed;
}
}

bool supported_rotation(int degrees) noexcept {
    return degrees == 180 || degrees == 360 || degrees == 540 || degrees == 900;
}

bool supported_assist_strength(int strength) noexcept {
    return strength >= 10 && strength <= 100;
}

bool supported_assist_weight(int weight) noexcept {
    return weight >= 5 && weight <= 100;
}

std::wstring normalize_game_name(std::wstring name) {
    const auto slash = name.find_last_of(L"\\/");
    if (slash != std::wstring::npos) name.erase(0, slash + 1);
    while (!name.empty() && iswspace(name.front())) name.erase(name.begin());
    while (!name.empty() && iswspace(name.back())) name.pop_back();
    for (auto& ch : name) ch = static_cast<wchar_t>(towlower(ch));
    if (name.empty() || name == L"." || name == L"..") return {};
    if (name.find(L'.') == std::wstring::npos) name += L".exe";
    return name;
}

bool assist_game_matches(const std::wstring& process_path, const std::vector<std::wstring>& games) {
    const auto process = normalize_game_name(process_path);
    if (process.empty()) return false;
    return std::any_of(games.begin(), games.end(), [&](const std::wstring& game) {
        return normalize_game_name(game) == process;
    });
}

UserSettings read_user_settings() noexcept {
    UserSettings result;
    try {
        HKEY key{};
        if (RegOpenKeyExW(HKEY_CURRENT_USER, settings_path, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
            return result;
        const int rotation = read_dword(key, L"Rotation", result.rotation);
        const int strength = read_dword(key, L"AssistStrength", result.assist_strength);
        const int weight = read_dword(key, L"AssistWeight", result.assist_weight);
        result.assist_games = read_games(key);
        RegCloseKey(key);
        if (supported_rotation(rotation)) result.rotation = rotation;
        if (supported_assist_strength(strength)) result.assist_strength = strength;
        if (supported_assist_weight(weight)) result.assist_weight = weight;
        return result;
    } catch (...) {
        return UserSettings{};
    }
}

bool write_user_settings(const UserSettings& settings) noexcept {
    if (!supported_rotation(settings.rotation) || !supported_assist_strength(settings.assist_strength) ||
        !supported_assist_weight(settings.assist_weight))
        return false;
    try {
        HKEY key{};
        if (RegCreateKeyExW(HKEY_CURRENT_USER, settings_path, 0, nullptr, 0, KEY_SET_VALUE,
                            nullptr, &key, nullptr) != ERROR_SUCCESS)
            return false;
        const DWORD rotation = static_cast<DWORD>(settings.rotation);
        const DWORD strength = static_cast<DWORD>(settings.assist_strength);
        const DWORD weight = static_cast<DWORD>(settings.assist_weight);
        const auto games = pack_games(settings.assist_games);
        const auto rotation_ok = RegSetValueExW(key, L"Rotation", 0, REG_DWORD,
                                                reinterpret_cast<const BYTE*>(&rotation), sizeof(rotation));
        const auto strength_ok = RegSetValueExW(key, L"AssistStrength", 0, REG_DWORD,
                                                reinterpret_cast<const BYTE*>(&strength), sizeof(strength));
        const auto weight_ok = RegSetValueExW(key, L"AssistWeight", 0, REG_DWORD,
                                              reinterpret_cast<const BYTE*>(&weight), sizeof(weight));
        const auto games_ok = RegSetValueExW(key, L"AssistGames", 0, REG_MULTI_SZ,
                                             reinterpret_cast<const BYTE*>(games.data()),
                                             static_cast<DWORD>(games.size() * sizeof(wchar_t)));
        RegCloseKey(key);
        return rotation_ok == ERROR_SUCCESS && strength_ok == ERROR_SUCCESS &&
               weight_ok == ERROR_SUCCESS && games_ok == ERROR_SUCCESS;
    } catch (...) {
        return false;
    }
}
}
