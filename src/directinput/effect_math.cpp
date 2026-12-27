// SPDX-License-Identifier: GPL-2.0-only
// Waveform conventions follow new-lg4ff's lg4ff_calculate_periodic.
#include "directinput/effect_math.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace g25::directinput {
double periodic_wave(Waveform waveform, std::uint64_t elapsed_us,
                     std::uint32_t period_us, std::uint32_t phase_hundredths) {
    if (!period_us) throw std::invalid_argument("period must be nonzero");
    constexpr double pi = std::numbers::pi_v<double>;
    constexpr double full_turn = 2.0 * pi;
    const double phase = std::fmod(full_turn * static_cast<double>(elapsed_us % period_us) /
                                   static_cast<double>(period_us) +
                                   full_turn * static_cast<double>(phase_hundredths % 36000u) / 36000.0,
                                   full_turn);
    switch (waveform) {
    case Waveform::sine: return std::sin(phase);
    case Waveform::square: return phase < pi ? 1.0 : -1.0;
    case Waveform::triangle: return 2.0 * std::abs(phase / pi - 1.0) - 1.0;
    case Waveform::sawtooth_up: return phase / pi - 1.0;
    case Waveform::sawtooth_down: return 1.0 - phase / pi;
    }
    return 0;
}
std::int64_t ramp_level(std::int32_t start, std::int32_t end,
                        std::uint64_t elapsed_us, std::uint32_t duration_us) {
    if (!duration_us) throw std::invalid_argument("duration must be nonzero");
    const auto bounded = std::min<std::uint64_t>(elapsed_us, duration_us);
    return start + (static_cast<std::int64_t>(end) - start) *
                   static_cast<std::int64_t>(bounded) / duration_us;
}
std::size_t custom_sample_index(std::uint64_t elapsed_us,
                                std::uint32_t sample_period_us, std::size_t samples) {
    if (!sample_period_us || !samples) throw std::invalid_argument("custom sample timing must be nonzero");
    return static_cast<std::size_t>((elapsed_us / sample_period_us) % samples);
}

unsigned wheel_axis_index(bool axis_ids_are_object_ids, unsigned axis_count,
                          const unsigned* axes) {
    if (!axes || axis_count == 0) return 0;
    if (axis_count == 1) return 0;
    // Windows.Gaming.Input downloads polar effects with object ids but without
    // DIEFF_OBJECTIDS. Joystick offsets stay below 0x10000; object ids do not.
    bool object_ids = axis_ids_are_object_ids;
    if (!object_ids) {
        for (unsigned index = 0; index < axis_count; ++index)
            if (axes[index] > 0xffffu) object_ids = true;
    }
    for (unsigned index = 0; index < axis_count; ++index) {
        if (object_ids) {
            // DIDFT_GETINSTANCE: instance is bits 8..23 of the DirectInput object id.
            if (((axes[index] >> 8) & 0xffffu) == 0) return index;
        } else if (axes[index] == 0) {
            return index;  // DIJOFS_X
        }
    }
    return 0;
}

double wheel_axis_scale(unsigned coordinate_flags, unsigned axis_count,
                        unsigned wheel_index, const long* directions) {
    if (!directions || axis_count == 0) return 1.0;
    constexpr unsigned cartesian = 0x10;  // DIEFF_CARTESIAN
    constexpr unsigned polar = 0x20;      // DIEFF_POLAR
    constexpr unsigned spherical = 0x40;  // DIEFF_SPHERICAL
    if (axis_count == 1) return directions[0] < 0 ? -1.0 : 1.0;
    const unsigned index = wheel_index < axis_count ? wheel_index : 0;
    if (coordinate_flags & cartesian) {
        const double x = static_cast<double>(directions[0]);
        const double y = static_cast<double>(directions[1]);
        const double length = std::hypot(x, y);
        if (length <= 0.0) return 0.0;
        return static_cast<double>(directions[index]) / length;
    }
    constexpr double pi = std::numbers::pi_v<double>;
    const double angle = static_cast<double>(directions[0]) / 100.0 * pi / 180.0;
    if (coordinate_flags & spherical)
        return index == 0 ? std::cos(angle) : std::sin(angle);
    if (coordinate_flags & polar)
        return index == 0 ? std::sin(angle) : -std::cos(angle);
    return directions[index] < 0 ? -1.0 : 1.0;
}
}
