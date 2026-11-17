#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Five user steps. VK1640's 11/16, 12/16 and 13/16 sit too close to 10/16 and 14/16
// to read as a change, so the buttons skip those codes.
namespace BrightnessSteps
{
inline constexpr uint8_t duty1{0b1000'1000U};
inline constexpr uint8_t duty2{0b1000'1001U};
inline constexpr uint8_t duty4{0b1000'1010U};
inline constexpr uint8_t duty10{0b1000'1011U};
inline constexpr uint8_t duty11{0b1000'1100U};
inline constexpr uint8_t duty12{0b1000'1101U};
inline constexpr uint8_t duty13{0b1000'1110U};
inline constexpr uint8_t duty14{0b1000'1111U};

inline constexpr std::array<uint8_t, 5U> steps{duty1, duty2, duty4, duty10, duty14};

inline constexpr uint8_t pulse(uint8_t duty)
{
    switch (duty)
    {
    case duty1:
        return 1U;
    case duty2:
        return 2U;
    case duty4:
        return 4U;
    case duty10:
        return 10U;
    case duty11:
        return 11U;
    case duty12:
        return 12U;
    case duty13:
        return 13U;
    case duty14:
        return 14U;
    default:
        return 0U;
    }
}

inline constexpr uint8_t snap(uint8_t duty)
{
    if (duty == duty11)
    {
        return duty10;
    }
    if (duty == duty12 || duty == duty13)
    {
        return duty14;
    }
    for (const uint8_t step : steps)
    {
        if (duty == step)
        {
            return duty;
        }
    }
    return duty14;
}

inline constexpr std::size_t indexOf(uint8_t duty)
{
    const uint8_t snapped{snap(duty)};
    for (std::size_t index{0U}; index < steps.size(); ++index)
    {
        if (steps[index] == snapped)
        {
            return index;
        }
    }
    return steps.size() - 1U;
}

inline constexpr uint8_t stepDown(uint8_t duty)
{
    const std::size_t index{indexOf(duty)};
    return index == 0U ? steps.front() : steps[index - 1U];
}

inline constexpr uint8_t stepUp(uint8_t duty)
{
    const std::size_t index{indexOf(duty)};
    return index + 1U >= steps.size() ? steps.back() : steps[index + 1U];
}

inline constexpr uint8_t level(uint8_t duty) { return static_cast<uint8_t>(indexOf(duty) + 1U); }

inline constexpr bool fromLevel(uint8_t userLevel, uint8_t &duty)
{
    if (userLevel < 1U || userLevel > steps.size())
    {
        return false;
    }
    duty = steps[static_cast<std::size_t>(userLevel - 1U)];
    return true;
}

static_assert(steps.size() == 5U);
static_assert(pulse(steps[0]) == 1U);
static_assert(pulse(steps[1]) == 2U);
static_assert(pulse(steps[2]) == 4U);
static_assert(pulse(steps[3]) == 10U);
static_assert(pulse(steps[4]) == 14U);
// Each step down keeps at most 3/4 of the previous on-time, so a press is visible.
static_assert(pulse(steps[0]) * 4U <= pulse(steps[1]) * 3U);
static_assert(pulse(steps[1]) * 4U <= pulse(steps[2]) * 3U);
static_assert(pulse(steps[2]) * 4U <= pulse(steps[3]) * 3U);
static_assert(pulse(steps[3]) * 4U <= pulse(steps[4]) * 3U);
static_assert(snap(duty11) == duty10);
static_assert(snap(duty12) == duty14);
static_assert(snap(duty13) == duty14);
static_assert(snap(duty1) == duty1);
static_assert(snap(duty14) == duty14);
} // namespace BrightnessSteps
