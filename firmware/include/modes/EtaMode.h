#pragma once

#include "handlers/TextHandler.h"
#include "modules/FontModule.h"
#include "modules/ModeModule.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <pico/time.h>
#include <string>
#include <string_view>

/**
 * Independent HK Transit ETA marquee mode (runs purely on core1).
 * All HTTPS fetching, CSV caching, and LittleFS writes live on core0 in EtaService + EtaPickerExtension.
 */
class EtaMode final : public ModeModule
{
private:
    volatile bool pending{false};
    volatile bool tick{false};

    uint16_t step{0U};
    uint32_t seenDisplaySeq{0U};

    std::string message{"ETA"};
    std::unique_ptr<const FontModule> font{};
    std::optional<TextHandler> text{};

    void setFont(std::string_view fontName);
    void transmit();

    [[nodiscard]] static bool onTimer(repeating_timer *rt);

public:
    static constexpr std::string_view name{"ETA"};

    explicit EtaMode() : ModeModule(name) {};

    void begin() override;
    void handle() override;
    void onHomeAssistant(JsonDocument &discovery, std::string_view unique) override;
    void onReceive(JsonObjectConst payload, std::string_view source) override;
};
