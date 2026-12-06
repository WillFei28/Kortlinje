#include "extensions/EtaPickerExtension.h"

#include "handlers/CertificateHandler.h"
#include "modes/EtaMode.h"
#include "services/DeviceService.h"
#include "services/EtaService.h"
#include "services/HangTrace.h"
#include "services/WebServerService.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <RP2040Support.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

void EtaPickerExtension::pathFor(const char *file, char *out, size_t outLen)
{
    std::snprintf(out, outLen, "/catalog/%s", file);
}

void EtaPickerExtension::stampPathFor(const char *file, char *out, size_t outLen)
{
    std::snprintf(out, outLen, "/catalog/%s.ts", file);
}

bool EtaPickerExtension::catalogFresh(const char *file)
{
    char path[64]{};
    char stamp[72]{};
    pathFor(file, path, sizeof(path));
    stampPathFor(file, stamp, sizeof(stamp));
    if (!LittleFS.exists(path) || !LittleFS.exists(stamp))
    {
        return false;
    }
    File f{LittleFS.open(stamp, "r")};
    if (!f)
    {
        return false;
    }
    const String raw{f.readString()};
    f.close();
    const long fetched{std::strtol(raw.c_str(), nullptr, 10)};
    if (fetched <= 0)
    {
        return false;
    }
    const time_t now{time(nullptr)};
    if (now < 1'700'000'000L)
    {
        return true;
    }
    return (now - static_cast<time_t>(fetched)) <= catalogMaxAgeSec;
}

bool EtaPickerExtension::downloadOne(const Catalog &cat)
{
    if (!WiFi.connected() || !WiFi.localIP().isSet())
    {
        return false;
    }
    LittleFS.mkdir("/catalog");
    char path[64]{};
    char stamp[72]{};
    char tmp[72]{};
    pathFor(cat.file, path, sizeof(path));
    stampPathFor(cat.file, stamp, sizeof(stamp));
    std::snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    BearSSL::WiFiClientSecure secure{};
    secure.setTrustAnchors(&CertificateHandler::list());
    secure.setBufferSizes(4096, 1024);

    HTTPClient http{};
    http.setTimeout(6000);
    http.setReuse(false);
    http.setUserAgent("Kortlinje-Catalog/2.0");

    HangTrace::mark(HangTrace::Stage::Catalog);
    if (!http.begin(secure, cat.url))
    {
        Serial.printf("[eta] catalog begin fail %s\n", cat.file);
        return false;
    }
    http.addHeader("Accept-Encoding", "identity");

    const int code{http.GET()};
    if (code != HTTP_CODE_OK)
    {
        Serial.printf("[eta] catalog HTTP %d %s\n", code, cat.file);
        http.end();
        return false;
    }

    File out{LittleFS.open(tmp, "w")};
    if (!out)
    {
        http.end();
        return false;
    }

    // Strictly bounded streaming read: 14s total cap, 4s idle cap, 256KB size cap.
    // Never feeds watchdog blindly, so a wedged socket cannot mask a real hang.
    WiFiClient *stream{http.getStreamPtr()};
    const int contentLen{http.getSize()};
    constexpr size_t kMaxCsvBytes{256U * 1024U};
    uint8_t buf[512]{};
    size_t written{0U};
    const unsigned long started{millis()};
    unsigned long lastDataMs{started};
    bool ok{true};

    while (http.connected())
    {
        const unsigned long now{millis()};
        if ((now - started) >= 14'000UL || (now - lastDataMs) >= 4'000UL)
        {
            Serial.printf("[eta] catalog timeout %s (%u bytes)\n", cat.file, static_cast<unsigned>(written));
            ok = false;
            break;
        }
        if (contentLen > 0 && static_cast<int>(written) >= contentLen)
        {
            break;
        }
        const size_t avail{stream != nullptr ? stream->available() : 0U};
        if (avail == 0U)
        {
            if (written > 0U && contentLen < 0 && (now - lastDataMs) > 600UL)
            {
                break;
            }
            delay(1);
            continue;
        }
        const size_t toRead{avail > sizeof(buf) ? sizeof(buf) : avail};
        const size_t got{stream->readBytes(buf, toRead)};
        if (got == 0U)
        {
            break;
        }
        lastDataMs = millis();
        if (written + got > kMaxCsvBytes)
        {
            Serial.printf("[eta] catalog size cap %s\n", cat.file);
            ok = false;
            break;
        }
        if (out.write(buf, got) != got)
        {
            ok = false;
            break;
        }
        written += got;
    }

    out.close();
    http.end();

    if (!ok || written < 64U || (contentLen > 0 && static_cast<int>(written) < contentLen))
    {
        LittleFS.remove(tmp);
        return false;
    }

    LittleFS.remove(path);
    if (!LittleFS.rename(tmp, path))
    {
        LittleFS.remove(tmp);
        return false;
    }

    File sf{LittleFS.open(stamp, "w")};
    if (sf)
    {
        const time_t now{time(nullptr)};
        sf.printf("%ld\n", static_cast<long>(now > 0 ? now : 1'700'000'000L));
        sf.close();
    }
    Serial.printf("[eta] catalog saved %s (%u bytes)\n", cat.file, static_cast<unsigned>(written));
    return true;
}

void EtaPickerExtension::serveCsv(const char *file)
{
    char path[64]{};
    pathFor(file, path, sizeof(path));
    if (!LittleFS.exists(path))
    {
        requestCatalogDownload();
        WebServerService::http.sendHeader("Retry-After", "3", false);
        WebServerService::http.send(t_http_codes::HTTP_CODE_SERVICE_UNAVAILABLE, "text/plain", "Catalog downloading");
        return;
    }
    if (!catalogFresh(file))
    {
        requestCatalogDownload();
    }
    File f{LittleFS.open(path, "r")};
    if (!f)
    {
        WebServerService::http.send(t_http_codes::HTTP_CODE_SERVICE_UNAVAILABLE, "text/plain", "Catalog unreadable");
        return;
    }
    WebServerService::http.sendHeader("Cache-Control", "public, max-age=3600", false);
    WebServerService::http.streamFile(f, "text/csv; charset=utf-8");
    f.close();
}

void EtaPickerExtension::onGetCsvMtr() { serveCsv(catalogs[0].file); }
void EtaPickerExtension::onGetCsvLrt() { serveCsv(catalogs[1].file); }
void EtaPickerExtension::onGetCsvMtrBusRoutes() { serveCsv(catalogs[2].file); }
void EtaPickerExtension::onGetCsvMtrBusStops() { serveCsv(catalogs[3].file); }

void EtaPickerExtension::onGetStop()
{
    HangTrace::mark(HangTrace::Stage::HttpStopGet);
    const std::string &raw{EtaService::stopJson()};
    if (raw.empty())
    {
        WebServerService::http.send(t_http_codes::HTTP_CODE_OK, "application/json", "{}");
        return;
    }
    WebServerService::http.send_P(t_http_codes::HTTP_CODE_OK, "application/json", raw.data(), raw.size());
}

void EtaPickerExtension::onPostStop()
{
    HangTrace::mark(HangTrace::Stage::HttpStopPost);
    const String &body{WebServerService::http.arg("plain")};
    std::string_view view{body.c_str(), body.length()};
    if (view.empty() || view == "{}" || view == "null")
    {
        EtaService::setStopJson({});
        broadcastState();
        WebServerService::http.send(t_http_codes::HTTP_CODE_OK, "application/json", R"({"ok":true,"cleared":true})");
        return;
    }
    JsonDocument doc{};
    if (deserializeJson(doc, view.data(), view.size()) != DeserializationError::Code::Ok || !doc.is<JsonObjectConst>())
    {
        WebServerService::http.send(t_http_codes::HTTP_CODE_BAD_REQUEST, "application/json", R"({"ok":false})");
        return;
    }
    if (!EtaService::setStopJson(view))
    {
        WebServerService::http.send(t_http_codes::HTTP_CODE_INTERNAL_SERVER_ERROR, "application/json",
                                    R"({"ok":false})");
        return;
    }
    requestRefresh();
    broadcastState();
    WebServerService::http.send(t_http_codes::HTTP_CODE_OK, "application/json", R"({"ok":true})");
}

void EtaPickerExtension::onGetStats()
{
    HangTrace::mark(HangTrace::Stage::HttpStats);
    const EtaService::Stats s{EtaService::getStats()};
    JsonDocument doc{};
    doc["uptime_ms"].set(millis());
    doc["free_heap"].set(rp2040.getFreeHeap());
    doc["reset_reason"].set(static_cast<uint32_t>(rp2040.getResetReason()));
    doc["last_reset_watchdog"].set(HangTrace::lastWasWatchdog);
    doc["last_hang_stage"].set(HangTrace::lastStage);
    doc["last_hang_ms"].set(HangTrace::lastStageMs);
    doc["wifi_connected"].set(WiFi.connected() && WiFi.localIP().isSet());
    doc["eta_has_stop"].set(EtaService::hasStop());
    doc["eta_text"].set(EtaService::displayTextCopy());
    doc["eta_attempts"].set(s.attempts);
    doc["eta_successes"].set(s.successes);
    doc["eta_failures"].set(s.failures);
    doc["eta_last_http"].set(s.lastHttpCode);
    doc["eta_last_fetch_ms"].set(s.lastFetchMs);
    doc["eta_last_ok_ms"].set(s.lastOkMs);
    std::string out{};
    out.reserve(measureJson(doc));
    serializeJson(doc, out);
    WebServerService::http.send_P(t_http_codes::HTTP_CODE_OK, "application/json", out.data(), out.size());
}

void EtaPickerExtension::requestRefresh() { forceRefresh.store(true, std::memory_order_release); }

void EtaPickerExtension::requestCatalogDownload()
{
    if (!demandFetch)
    {
        demandFetch = true;
        fetchIndex = 0U;
    }
}

void EtaPickerExtension::broadcastState()
{
    JsonDocument doc{};
    doc["text"].set(EtaService::displayTextCopy());
    const std::string &raw{EtaService::stopJson()};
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
    DeviceService::transmit(doc.as<JsonObjectConst>(), EtaMode::name);
}

void EtaPickerExtension::begin()
{
    EtaService::loadFromFs();
    seenStopSeq = EtaService::stopVersion();

    WebServerService::http.on("/data/mtr_lines_and_stations.csv", http_method::HTTP_GET, &onGetCsvMtr);
    WebServerService::http.on("/data/light_rail_routes_and_stops.csv", http_method::HTTP_GET, &onGetCsvLrt);
    WebServerService::http.on("/data/mtr_bus_routes.csv", http_method::HTTP_GET, &onGetCsvMtrBusRoutes);
    WebServerService::http.on("/data/mtr_bus_stops.csv", http_method::HTTP_GET, &onGetCsvMtrBusStops);
    WebServerService::http.on("/api/eta/stop", http_method::HTTP_GET, &onGetStop);
    WebServerService::http.on("/api/eta/stop", http_method::HTTP_POST, &onPostStop);
    WebServerService::http.on("/api/eta/stats", http_method::HTTP_GET, &onGetStats);

    if (EtaService::hasStop())
    {
        EtaService::setDisplayText("...");
        nextEtaFetchMs = millis() + bootGraceMs;
    }
    else
    {
        EtaService::setDisplayText("ETA");
    }
    broadcastState();
}

void EtaPickerExtension::pollCatalog()
{
    if (!demandFetch || EtaService::httpActive())
    {
        return;
    }
    if (!WiFi.connected() || !WiFi.localIP().isSet())
    {
        return;
    }
    const unsigned long now{millis()};
    if (lastDownloadMs != 0UL && (now - lastDownloadMs) < downloadGapMs)
    {
        return;
    }
    while (fetchIndex < 4U && catalogFresh(catalogs[fetchIndex].file))
    {
        ++fetchIndex;
    }
    if (fetchIndex >= 4U)
    {
        demandFetch = false;
        fetchIndex = 0U;
        return;
    }
    EtaService::enterHttp();
    static_cast<void>(downloadOne(catalogs[fetchIndex]));
    EtaService::leaveHttp();
    lastDownloadMs = millis();
    ++fetchIndex;
    if (fetchIndex >= 4U)
    {
        demandFetch = false;
        fetchIndex = 0U;
    }
}

void EtaPickerExtension::pollEta()
{
    const uint32_t currentStopSeq{EtaService::stopVersion()};
    if (currentStopSeq != seenStopSeq)
    {
        seenStopSeq = currentStopSeq;
        lastRenderedMinute = 0;
        if (EtaService::hasStop())
        {
            nextEtaFetchMs = millis();
        }
        else
        {
            nextEtaFetchMs = 0UL;
            broadcastState();
        }
    }

    if (!EtaService::hasStop())
    {
        forceRefresh.store(false, std::memory_order_relaxed);
        return;
    }

    const unsigned long now{millis()};
    // Minute-by-minute cache re-render (no HTTP).
    const time_t curMin{EtaService::clockMinute()};
    if (curMin != 0 && curMin != lastRenderedMinute)
    {
        std::string rerendered{};
        if (EtaService::render(rerendered))
        {
            lastRenderedMinute = curMin;
            EtaService::setDisplayText(rerendered);
            broadcastState();
        }
    }

    const bool manual{forceRefresh.exchange(false, std::memory_order_acquire)};
    if (!manual && (nextEtaFetchMs == 0UL || static_cast<long>(now - nextEtaFetchMs) < 0L))
    {
        return;
    }
    if (lastEtaFetchMs != 0UL && (now - lastEtaFetchMs) < EtaService::minGapMs && !manual)
    {
        return;
    }
    if (!WiFi.connected() || !WiFi.localIP().isSet())
    {
        std::string cached{};
        if (!EtaService::render(cached))
        {
            EtaService::setDisplayText("No WiFi");
            broadcastState();
        }
        nextEtaFetchMs = now + 10'000UL;
        return;
    }

    HangTrace::mark(HangTrace::Stage::EtaPoll);
    lastEtaFetchMs = now;
    std::string msg{};
    const bool ok{EtaService::refresh(msg)};
    if (!msg.empty())
    {
        EtaService::setDisplayText(msg);
        lastRenderedMinute = EtaService::clockMinute();
        broadcastState();
    }
    nextEtaFetchMs = millis() + (ok ? EtaService::refreshMs : EtaService::retryMs);
    HangTrace::mark(HangTrace::Stage::Loop);
}

void EtaPickerExtension::handle()
{
    EtaService::pollIdle();
    const unsigned long now{millis()};
    if ((now - lastPollMs) < pollIntervalMs)
    {
        return;
    }
    lastPollMs = now;
    pollCatalog();
    pollEta();
}
