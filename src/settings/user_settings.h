// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <string>
#include <vector>

namespace g25 {
struct UserSettings {
    int rotation = 900;
    int assist_strength = 100;
    int assist_weight = 40;
    std::vector<std::wstring> assist_games;
};

bool supported_rotation(int degrees) noexcept;
bool supported_assist_strength(int strength) noexcept;
bool supported_assist_weight(int weight) noexcept;
std::wstring normalize_game_name(std::wstring name);
bool assist_game_matches(const std::wstring& process_path, const std::vector<std::wstring>& games);
UserSettings read_user_settings() noexcept;
bool write_user_settings(const UserSettings& settings) noexcept;
}
