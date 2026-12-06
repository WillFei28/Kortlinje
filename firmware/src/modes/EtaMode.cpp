#include "modes/EtaMode.h"

#include "constants/HomeAssistant.h"
#include "extensions/EtaPickerExtension.h"
#include "extensions/MqttExtension.h"
#include "fonts/KortlinjeFont.h"
#include "handlers/ConfigHandler.h"
#include "services/DeviceService.h"
#include "services/DisplayService.h"
#include "services/EtaService.h"
#include "services/FontsService.h"
#include "services/ModesService.h"

#include <algorithm>
#include <meta>
#include <string>
#include <utility>

void EtaMode::begin()
{
    std::string fontName{};
    if (ConfigHandler::get(name, "font", fontName) && std::ranges::contains(FontsService::getCollection(), fontName))
    {
        font = FontsService::getFont(fontName);
    }
    if (font == nullptr)
    {
        font = FontsService::getFont(KortlinjeFont::name);
    }
    seenDisplaySeq = EtaService::displayVersion();
    message = EtaService::displayTextCopy();
    if (message.empty())
    {
        message = "ETA";
    }
    pending = true;
    static_cast<void>(ModesService::addTimer(-static_cast<int64_t>((0b1U << 17U) * 2U / 3U), &onTimer));
}

void EtaMode::handle()
{
    const uint32_t currentSeq{EtaService::displayVersion()};
    if (currentSeq != seenDisplaySeq)
    {
        seenDisplaySeq = currentSeq;
        message = EtaService::displayTextCopy();
        if (message.empty())
        {
            message = "ETA";
        }
        pending = true;
    }
    if (pending)
    {
        pending = false;
        text.emplace(message, *font);
        const size_t spacePos{message.find(' ')};
        const std::string_view firstToken{spacePos == std::string::npos
                                              ? std::string_view{message}
                                              : std::string_view{message}.substr(0U, spacePos)};
        const uint16_t tokenWidth{TextHandler{firstToken, *font}.getWidth()};
        const uint16_t targetX{tokenWidth < Display::grid::columns
                                   ? static_cast<uint16_t>((Display::grid::columns - tokenWidth) / 2U)
                                   : uint16_t{0U}};
        step = static_cast<uint16_t>(Display::grid::columns - targetX);
        tick = true;
        transmit();
    }
    if (tick && text)
    {
        tick = false;
        if (step >= Display::grid::columns + text->getWidth())
        {
            step = 0U;
        }
        DisplayService::fillFrame(false);
        text->drawMarquee(step);
        ++step;
    }
}

void EtaMode::onHomeAssistant(JsonDocument &discovery, std::string_view unique)
{
    constexpr std::string_view stateTopic{std::define_static_string(std::string{MqttExtension::topicPrefix} + name)};
    constexpr std::string_view id{std::define_static_string(std::string{name} + "_text")};
    JsonObject component{discovery[HomeAssistant::Abbreviations::components][id].to<JsonObject>()};
    component[HomeAssistant::Abbreviations::entity_category].set("diagnostic");
    component[HomeAssistant::Abbreviations::icon].set("mdi:bus-clock");
    component[HomeAssistant::Abbreviations::name].set("ETA");
    component[HomeAssistant::Abbreviations::platform].set("sensor");
    component[HomeAssistant::Abbreviations::state_topic].set(stateTopic);
    component[HomeAssistant::Abbreviations::unique_id].set(std::string{unique} + id);
    component[HomeAssistant::Abbreviations::value_template].set("{{value_json.text}}");
}

void EtaMode::onReceive(JsonObjectConst payload, std::string_view source)
{
    static_cast<void>(source);
    if (payload["font"].is<std::string_view>())
    {
        setFont(payload["font"].as<std::string_view>());
    }
    if (payload["stop"].is<JsonObjectConst>())
    {
        std::string serialized{};
        serializeJson(payload["stop"], serialized);
        if (EtaService::setStopJson(serialized))
        {
            EtaPickerExtension::requestRefresh();
            EtaPickerExtension::broadcastState();
        }
    }
    else if (payload["stop"].is<std::string_view>())
    {
        const std::string_view sv{payload["stop"].as<std::string_view>()};
        if (EtaService::setStopJson(sv))
        {
            if (!sv.empty())
            {
                EtaPickerExtension::requestRefresh();
            }
            EtaPickerExtension::broadcastState();
        }
    }
    else if (!payload["stop"].isUnbound() && payload["stop"].isNull())
    {
        EtaService::setStopJson({});
        EtaPickerExtension::broadcastState();
    }
    if (payload["refresh"].is<bool>() && payload["refresh"].as<bool>())
    {
        EtaPickerExtension::requestRefresh();
    }
}

bool __time_critical_func(EtaMode::onTimer)(repeating_timer *rt)
{
    static_cast<EtaMode *>(rt->user_data)->tick = true;
    return true;
}

void EtaMode::setFont(std::string_view fontName)
{
    if ((!font || font->name != fontName) && std::ranges::contains(FontsService::getCollection(), fontName))
    {
        font = FontsService::getFont(fontName);
        ConfigHandler::set(name, "font", fontName);
        pending = true;
    }
}

void EtaMode::transmit()
{
    JsonDocument doc{};
    doc["font"].set(font != nullptr ? font->name : KortlinjeFont::name);
    doc["text"].set(message);
    const std::string raw{EtaService::stopJsonCopy()};
    if (!raw.empty())
    {
        JsonDocument stopDoc{};
        if (deserializeJson(stopDoc, raw) == DeserializationError::Code::Ok && stopDoc.is<JsonObjectConst>())
        {
            doc["stop"].set(stopDoc.as<JsonObjectConst>());
        }
    }
    else
    {
        doc["stop"].set(nullptr);
    }
    DeviceService::transmit(doc.as<JsonObjectConst>(), name);
}
