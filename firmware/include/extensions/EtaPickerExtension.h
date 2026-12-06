#pragma once

#include "modules/ExtensionModule.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string_view>

/**
 * Core0 extension for HK Transit ETA:
 * - Same-origin CSV proxy for WebUI (MTR opendata has no browser CORS).
 * - Downloads official CSVs on demand into LittleFS with strict timeouts.
 * - Periodic ETA fetcher + minute-by-minute cache re-renderer on core0.
 * - Exposes /api/eta/stop and /api/eta/stats.
 */
class EtaPickerExtension final : public ExtensionModule
{
public:
    static constexpr std::string_view name{"ETA Picker"};

    explicit EtaPickerExtension() : ExtensionModule(name) {};

    void begin() override;
    void handle() override;

    static void requestRefresh();
    static void requestCatalogDownload();
    static void broadcastState();

private:
    static constexpr long catalogMaxAgeSec{7L * 24L * 60L * 60L};
    static constexpr unsigned long bootGraceMs{10'000UL};
    static constexpr unsigned long downloadGapMs{2'000UL};
    static constexpr unsigned long pollIntervalMs{500UL};

    struct Catalog
    {
        const char *file;
        const char *url;
    };

    static constexpr Catalog catalogs[4]{
        {"mtr_lines_and_stations.csv", "https://opendata.mtr.com.hk/data/mtr_lines_and_stations.csv"},
        {"light_rail_routes_and_stops.csv", "https://opendata.mtr.com.hk/data/light_rail_routes_and_stops.csv"},
        {"mtr_bus_routes.csv", "https://opendata.mtr.com.hk/data/mtr_bus_routes.csv"},
        {"mtr_bus_stops.csv", "https://opendata.mtr.com.hk/data/mtr_bus_stops.csv"},
    };

    static inline uint8_t fetchIndex{0U};
    static inline bool demandFetch{false};
    static inline unsigned long lastDownloadMs{0UL};

    static inline unsigned long lastPollMs{0UL};
    static inline unsigned long lastEtaFetchMs{0UL};
    static inline unsigned long nextEtaFetchMs{0UL};
    static inline time_t lastRenderedMinute{0};
    static inline uint32_t seenStopSeq{0U};
    static inline std::atomic<bool> forceRefresh{false};

    static void pathFor(const char *file, char *out, size_t outLen);
    static void stampPathFor(const char *file, char *out, size_t outLen);
    static bool catalogFresh(const char *file);
    static bool downloadOne(const Catalog &cat);
    static void serveCsv(const char *file);
    static void pollEta();
    static void pollCatalog();

    static void onGetCsvMtr();
    static void onGetCsvLrt();
    static void onGetCsvMtrBusRoutes();
    static void onGetCsvMtrBusStops();
    static void onGetStop();
    static void onPostStop();
    static void onGetStats();
};
