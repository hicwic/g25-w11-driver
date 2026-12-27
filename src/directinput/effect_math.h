// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <cstddef>
#include <cstdint>

namespace g25::directinput {
enum class Waveform { square, sine, triangle, sawtooth_up, sawtooth_down };

// DirectInput periods are microseconds and phases are hundredths of a degree.
double periodic_wave(Waveform waveform, std::uint64_t elapsed_us,
                     std::uint32_t period_us, std::uint32_t phase_hundredths);
std::int64_t ramp_level(std::int32_t start, std::int32_t end,
                        std::uint64_t elapsed_us, std::uint32_t duration_us);
std::size_t custom_sample_index(std::uint64_t elapsed_us,
                                std::uint32_t sample_period_us, std::size_t samples);

// DirectInput effect drivers receive one axis from classic games and two axes
// from Windows.Gaming.Input / ffbroker (X and Z). The G25 has a single motor
// on the wheel, so a two-axis effect is projected onto that motor.
// axis_ids_are_object_ids is true when DIEFF_OBJECTIDS is set; otherwise the
// values are joystick offsets and DIJOFS_X (0) is treated as the wheel.
unsigned wheel_axis_index(bool axis_ids_are_object_ids, unsigned axis_count,
                          const unsigned* axes);
double wheel_axis_scale(unsigned coordinate_flags, unsigned axis_count,
                        unsigned wheel_index, const long* directions);
}
