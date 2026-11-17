#include "services/BrightnessSteps.h"

#include <cstdio>
#include <cstdlib>

namespace
{
int failures{0};

void check(bool ok, const char *what)
{
    if (ok)
    {
        return;
    }
    std::fprintf(stderr, "FAIL %s\n", what);
    ++failures;
}

void printStep(const char *action, uint8_t before, uint8_t after)
{
    const unsigned beforePulse{BrightnessSteps::pulse(before)};
    const unsigned afterPulse{BrightnessSteps::pulse(after)};
    const unsigned remainPct{beforePulse == 0U ? 0U : (afterPulse * 100U) / beforePulse};
    std::printf("  %-8s  L%u %2u/16  ->  L%u %2u/16   剩餘 %3u%%   指令 0x%02X\n",
                action,
                static_cast<unsigned>(BrightnessSteps::level(before)),
                beforePulse,
                static_cast<unsigned>(BrightnessSteps::level(after)),
                afterPulse,
                remainPct,
                static_cast<unsigned>(after));
}

uint8_t oldStepDown(uint8_t duty)
{
    if (duty <= BrightnessSteps::duty1)
    {
        return BrightnessSteps::duty1;
    }
    return static_cast<uint8_t>(duty - 1U);
}
} // namespace

int main()
{
    std::puts("新 5 級，由最亮按 DOWN：");
    uint8_t duty{BrightnessSteps::duty14};
    uint8_t previous{duty};
    for (int press{1}; press <= 6; ++press)
    {
        const uint8_t next{BrightnessSteps::stepDown(duty)};
        char label[16];
        std::snprintf(label, sizeof(label), "DOWN %d", press);
        printStep(label, duty, next);
        if (press <= 4)
        {
            check(BrightnessSteps::pulse(next) * 4U <= BrightnessSteps::pulse(duty) * 3U, "down step stays visible");
            check(next != duty, "down still has a step");
        }
        else
        {
            check(next == duty, "down clamps at dimmest");
        }
        previous = duty;
        duty = next;
    }
    check(duty == BrightnessSteps::duty1, "ended on 1/16");
    check(previous == BrightnessSteps::duty1, "fifth press already at 1/16");

    std::puts("\n由最暗按 UP：");
    duty = BrightnessSteps::duty1;
    for (int press{1}; press <= 6; ++press)
    {
        const uint8_t next{BrightnessSteps::stepUp(duty)};
        char label[16];
        std::snprintf(label, sizeof(label), "UP %d", press);
        printStep(label, duty, next);
        if (press <= 4)
        {
            check(next != duty, "up still has a step");
        }
        else
        {
            check(next == BrightnessSteps::duty14, "up clamps at brightest");
        }
        duty = next;
    }
    check(duty == BrightnessSteps::duty14, "ended on 14/16");

    std::puts("\n舊 ±1，由最亮按 DOWN（頭幾下）：");
    duty = BrightnessSteps::duty14;
    for (int press{1}; press <= 4; ++press)
    {
        const uint8_t next{oldStepDown(duty)};
        char label[16];
        std::snprintf(label, sizeof(label), "OLD %d", press);
        printStep(label, duty, next);
        check(BrightnessSteps::pulse(next) + 1U == BrightnessSteps::pulse(duty), "old path drops one grid");
        check(BrightnessSteps::pulse(next) * 4U > BrightnessSteps::pulse(duty) * 3U, "old path stays hard to see");
        duty = next;
    }

    std::puts("\n開機把舊存檔靠去 5 級：");
    const uint8_t legacy[]{BrightnessSteps::duty11, BrightnessSteps::duty12, BrightnessSteps::duty13,
                           BrightnessSteps::duty1, BrightnessSteps::duty14, 0x00U, 0xFFU};
    const uint8_t expect[]{BrightnessSteps::duty10, BrightnessSteps::duty14, BrightnessSteps::duty14,
                           BrightnessSteps::duty1, BrightnessSteps::duty14, BrightnessSteps::duty14,
                           BrightnessSteps::duty14};
    for (std::size_t index{0U}; index < sizeof(legacy); ++index)
    {
        const uint8_t snapped{BrightnessSteps::snap(legacy[index])};
        std::printf("  存檔 0x%02X (%2u/16) -> 0x%02X (%2u/16)  對外級數 %u\n",
                    static_cast<unsigned>(legacy[index]),
                    static_cast<unsigned>(BrightnessSteps::pulse(legacy[index])),
                    static_cast<unsigned>(snapped),
                    static_cast<unsigned>(BrightnessSteps::pulse(snapped)),
                    static_cast<unsigned>(BrightnessSteps::level(snapped)));
        check(snapped == expect[index], "snap target");
    }

    std::puts("\nWebSocket 級數 1–5：");
    for (uint8_t userLevel{0U}; userLevel <= 8U; ++userLevel)
    {
        uint8_t decoded{0U};
        const bool accepted{BrightnessSteps::fromLevel(userLevel, decoded)};
        if (userLevel >= 1U && userLevel <= 5U)
        {
            std::printf("  brightness %u -> %2u/16\n", static_cast<unsigned>(userLevel),
                        static_cast<unsigned>(BrightnessSteps::pulse(decoded)));
            check(accepted, "level accepted");
            check(BrightnessSteps::level(decoded) == userLevel, "level round trip");
        }
        else
        {
            std::printf("  brightness %u -> 拒絕\n", static_cast<unsigned>(userLevel));
            check(!accepted, "level rejected");
        }
    }

    if (failures != 0)
    {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return EXIT_FAILURE;
    }
    std::puts("\n全部檢查通過");
    return EXIT_SUCCESS;
}
