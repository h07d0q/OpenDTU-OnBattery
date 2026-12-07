// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <ArduinoJson.h>
#include <TaskSchedulerDeclarations.h>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

class EnergyHistoryClass {
public:
    static constexpr uint32_t kSampleIntervalSec = 5U;
    static constexpr size_t kPsramCapacity = 241920U; // 14 days @ 5 s (~3.69 MiB in PSRAM)
    static constexpr size_t kSramCapacity = 360U;     // 30 min fallback without PSRAM
    static constexpr uint32_t kSnapshotIntervalSec = 300U; // 5 min consolidated LittleFS backup
    static constexpr size_t kSnapshotMaxSamples = 864U;    // 72 h @ 5 min (~13.8 KB in LittleFS)
    static constexpr size_t kMaxDailyDays = 1095U;         // 3 years daily totals (~35 KB in LittleFS)
    static constexpr uint32_t kAutoSaveIntervalMs = 3600000U; // hourly Flash checkpoint

    struct Sample {
        uint32_t timestamp;
        int16_t pvPowerW;
        int16_t gridPowerW;
        int16_t batteryPowerW; // + = charging, - = discharging
        int16_t consumptionW;
        uint8_t batterySoc;    // 0..100, 255 = invalid/unavailable
        uint8_t flags;         // bit0: battery valid, bit1: power meter valid, bit2: soc valid
    };

    struct DailyRecord {
        uint32_t date = 0; // YYYYMMDD in local timezone
        float pvWh = 0.0f;
        float gridImportWh = 0.0f;
        float gridExportWh = 0.0f;
        float batChargeWh = 0.0f;
        float batDischargeWh = 0.0f;
        float loadWh = 0.0f;
        uint32_t sampleSec = 0;
        float meterImportKwh = -1.0f;
        float meterExportKwh = -1.0f;
    };

    void init(Scheduler& scheduler);
    void buildJson(JsonVariant& root, uint32_t rangeSec, size_t maxPoints, uint32_t endTs = 0) const;
    void buildDailyJson(JsonVariant& root) const;
    void getTodayBatteryWh(float& chargeWh, float& dischargeWh) const;

    bool saveSnapshot();
    bool saveDailySnapshot();

    void clearAll();
    void clearCurve();
    void clearDaily();
    bool deleteDailyDate(uint32_t date);

    bool usesPsram() const { return _usesPsram; }
    size_t capacity() const { return _capacity; }
    size_t count() const;

private:
    void sampleTask();
    void loadSnapshot();
    void loadDailySnapshot();

    Task _sampleTask;
    mutable std::mutex _mutex;

    Sample* _buffer = nullptr;
    size_t _capacity = 0;
    size_t _head = 0;
    size_t _count = 0;
    bool _usesPsram = false;
    uint32_t _lastSnapshotSaveMs = 0;
    uint32_t _lastSampleEpoch = 0;

    std::vector<DailyRecord> _dailyRecords;
    DailyRecord _today {};
};

extern EnergyHistoryClass EnergyHistory;
