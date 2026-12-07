// SPDX-License-Identifier: GPL-2.0-or-later
#include "EnergyHistory.h"
#include "Configuration.h"
#include "Datastore.h"
#include "Utils.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <battery/Controller.h>
#include <battery/Stats.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <powermeter/Controller.h>
#include <solarcharger/Controller.h>
#include <algorithm>
#include <cmath>
#include <ctime>

#undef TAG
static const char* TAG = "history";

namespace {
constexpr const char* kSnapshotFile = "/history.bin";
constexpr const char* kSnapshotTmpFile = "/history.tmp";
constexpr uint32_t kSnapshotMagic = 0x4F484953U; // "OHIS"
constexpr uint16_t kSnapshotVersion = 1U;

constexpr const char* kDailyFile = "/daily_energy.bin";
constexpr const char* kDailyTmpFile = "/daily_energy.tmp";
constexpr uint32_t kDailyMagic = 0x4F444159U; // "ODAY"
constexpr uint16_t kDailyVersion = 2U;

struct DailyRecordV1 {
    uint32_t date;
    float pvWh;
    float gridImportWh;
    float gridExportWh;
    float batChargeWh;
    float batDischargeWh;
    float loadWh;
    uint32_t sampleSec;
};

struct SnapshotHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint32_t savedAt;
};

struct DailyHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint32_t savedAt;
};

struct BucketAcc {
    int64_t sumPv = 0;
    int64_t sumGrid = 0;
    int64_t sumBat = 0;
    int64_t sumLoad = 0;
    uint32_t sumSoc = 0;
    uint32_t socCount = 0;
    uint32_t count = 0;
    uint32_t timestamp = 0;
};

uint32_t epochToLocalDate(time_t epoch)
{
    struct tm tmLocal {};
    localtime_r(&epoch, &tmLocal);
    return static_cast<uint32_t>((tmLocal.tm_year + 1900) * 10000 + (tmLocal.tm_mon + 1) * 100 + tmLocal.tm_mday);
}

void writeDailyToJson(JsonObject& obj, EnergyHistoryClass::DailyRecord const& rec, bool isToday)
{
    obj["date"] = rec.date;
    obj["pvWh"] = std::lround(rec.pvWh);
    obj["gridImportWh"] = std::lround(rec.gridImportWh);
    obj["gridExportWh"] = std::lround(rec.gridExportWh);
    obj["batChargeWh"] = std::lround(rec.batChargeWh);
    obj["batDischargeWh"] = std::lround(rec.batDischargeWh);
    obj["loadWh"] = std::lround(rec.loadWh);
    obj["sampleSec"] = rec.sampleSec;
    if (rec.meterImportKwh >= 0.0f) {
        obj["meterImportKwh"] = rec.meterImportKwh;
    }
    if (rec.meterExportKwh >= 0.0f) {
        obj["meterExportKwh"] = rec.meterExportKwh;
    }
    if (isToday) {
        obj["isToday"] = true;
    }
}
} // namespace

EnergyHistoryClass EnergyHistory;

void EnergyHistoryClass::init(Scheduler& scheduler)
{
    if (ESP.getPsramSize() > 0) {
        _buffer = static_cast<Sample*>(heap_caps_malloc(kPsramCapacity * sizeof(Sample), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (_buffer != nullptr) {
            _capacity = kPsramCapacity;
            _usesPsram = true;
        }
    }

    if (_buffer == nullptr) {
        _buffer = static_cast<Sample*>(malloc(kSramCapacity * sizeof(Sample)));
        if (_buffer != nullptr) {
            _capacity = kSramCapacity;
            _usesPsram = false;
        }
    }

    if (_buffer == nullptr) {
        return;
    }

    _head = 0;
    _count = 0;
    _lastSnapshotSaveMs = millis();
    _lastSampleEpoch = 0;
    _today = DailyRecord {};
    _dailyRecords.clear();

    loadSnapshot();
    loadDailySnapshot();

    scheduler.addTask(_sampleTask);
    _sampleTask.setCallback(std::bind(&EnergyHistoryClass::sampleTask, this));
    _sampleTask.setIterations(TASK_FOREVER);
    _sampleTask.setInterval(kSampleIntervalSec * TASK_SECOND);
    _sampleTask.enable();
}

size_t EnergyHistoryClass::count() const
{
    std::lock_guard<std::mutex> lock(_mutex);
    return _count;
}

void EnergyHistoryClass::getTodayBatteryWh(float& chargeWh, float& dischargeWh) const
{
    std::lock_guard<std::mutex> lock(_mutex);
    time_t now = 0;
    if (_today.date == 0 && Utils::getEpoch(&now) && now >= 1700000000) {
        uint32_t todayDate = epochToLocalDate(now);
        for (auto const& rec : _dailyRecords) {
            if (rec.date == todayDate) {
                chargeWh = rec.batChargeWh;
                dischargeWh = rec.batDischargeWh;
                return;
            }
        }
        chargeWh = 0.0f;
        dischargeWh = 0.0f;
        return;
    }

    chargeWh = _today.batChargeWh;
    dischargeWh = _today.batDischargeWh;
}

void EnergyHistoryClass::loadSnapshot()
{
    if (_buffer == nullptr || _capacity == 0 || !LittleFS.exists(kSnapshotFile)) {
        return;
    }

    File f = LittleFS.open(kSnapshotFile, "r", false);
    if (!f) {
        return;
    }

    SnapshotHeader hdr {};
    if (f.read(reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
        f.close();
        return;
    }

    if (hdr.magic != kSnapshotMagic || hdr.version != kSnapshotVersion || hdr.count == 0 || hdr.count > kSnapshotMaxSamples) {
        f.close();
        return;
    }

    std::vector<Sample> loaded(hdr.count);
    size_t expectedBytes = static_cast<size_t>(hdr.count) * sizeof(Sample);
    if (f.read(reinterpret_cast<uint8_t*>(loaded.data()), expectedBytes) != expectedBytes) {
        f.close();
        return;
    }
    f.close();

    std::lock_guard<std::mutex> lock(_mutex);
    size_t startIdx = (loaded.size() > _capacity) ? (loaded.size() - _capacity) : 0U;
    uint32_t lastTs = 0;
    for (size_t i = startIdx; i < loaded.size(); ++i) {
        Sample const& s = loaded[i];
        if (s.timestamp < 1700000000U || s.timestamp < lastTs) {
            continue;
        }
        lastTs = s.timestamp;
        _buffer[_head] = s;
        _head = (_head + 1) % _capacity;
        if (_count < _capacity) {
            ++_count;
        }
    }

    ESP_LOGI(TAG, "Restored %zu consolidated history samples from LittleFS", _count);
}

void EnergyHistoryClass::loadDailySnapshot()
{
    if (!LittleFS.exists(kDailyFile)) {
        return;
    }

    File f = LittleFS.open(kDailyFile, "r", false);
    if (!f) {
        return;
    }

    DailyHeader hdr {};
    if (f.read(reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
        f.close();
        return;
    }

    if (hdr.magic != kDailyMagic || hdr.count == 0 || hdr.count > kMaxDailyDays) {
        f.close();
        return;
    }

    std::vector<DailyRecord> loaded;
    loaded.reserve(hdr.count);

    if (hdr.version == 1U) {
        std::vector<DailyRecordV1> legacy(hdr.count);
        size_t expectedBytes = static_cast<size_t>(hdr.count) * sizeof(DailyRecordV1);
        if (f.read(reinterpret_cast<uint8_t*>(legacy.data()), expectedBytes) != expectedBytes) {
            f.close();
            return;
        }
        for (auto const& r1 : legacy) {
            DailyRecord r2 {};
            r2.date = r1.date;
            r2.pvWh = r1.pvWh;
            r2.gridImportWh = r1.gridImportWh;
            r2.gridExportWh = r1.gridExportWh;
            r2.batChargeWh = r1.batChargeWh;
            r2.batDischargeWh = r1.batDischargeWh;
            r2.loadWh = r1.loadWh;
            r2.sampleSec = r1.sampleSec;
            loaded.push_back(r2);
        }
    } else if (hdr.version == kDailyVersion) {
        loaded.resize(hdr.count);
        size_t expectedBytes = static_cast<size_t>(hdr.count) * sizeof(DailyRecord);
        if (f.read(reinterpret_cast<uint8_t*>(loaded.data()), expectedBytes) != expectedBytes) {
            f.close();
            return;
        }
    } else {
        f.close();
        return;
    }
    f.close();

    std::lock_guard<std::mutex> lock(_mutex);
    _dailyRecords.clear();
    _dailyRecords.reserve(loaded.size());
    for (auto const& rec : loaded) {
        if (rec.date >= 20200101U && rec.date <= 20991231U) {
            _dailyRecords.push_back(rec);
        }
    }
    std::sort(_dailyRecords.begin(), _dailyRecords.end(), [](DailyRecord const& a, DailyRecord const& b) {
        return a.date < b.date;
    });

    ESP_LOGI(TAG, "Restored %zu daily energy records from LittleFS", _dailyRecords.size());
}

bool EnergyHistoryClass::saveSnapshot()
{
    saveDailySnapshot();

    if (_buffer == nullptr || _capacity == 0) {
        return false;
    }

    std::vector<Sample> out;
    uint32_t now = 0;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_count == 0) {
            return false;
        }

        size_t newestIdx = (_head + _capacity - 1) % _capacity;
        now = _buffer[newestIdx].timestamp;
        uint32_t range72h = static_cast<uint32_t>(kSnapshotMaxSamples) * kSnapshotIntervalSec;
        uint32_t cutoff = (now > range72h) ? (now - range72h) : 0U;

        std::vector<Sample> rev;
        rev.reserve(kSnapshotMaxSamples);

        uint32_t curBucket = 0;
        bool hasBucket = false;
        BucketAcc acc {};

        auto flushBucket = [&]() {
            if (!hasBucket || acc.count == 0) {
                return;
            }
            Sample avg {};
            avg.timestamp = acc.timestamp;
            avg.pvPowerW = static_cast<int16_t>(std::clamp<long>(std::lround(static_cast<double>(acc.sumPv) / acc.count), INT16_MIN, INT16_MAX));
            avg.gridPowerW = static_cast<int16_t>(std::clamp<long>(std::lround(static_cast<double>(acc.sumGrid) / acc.count), INT16_MIN, INT16_MAX));
            avg.batteryPowerW = static_cast<int16_t>(std::clamp<long>(std::lround(static_cast<double>(acc.sumBat) / acc.count), INT16_MIN, INT16_MAX));
            avg.consumptionW = static_cast<int16_t>(std::clamp<long>(std::lround(static_cast<double>(acc.sumLoad) / acc.count), INT16_MIN, INT16_MAX));
            if (acc.socCount > 0) {
                avg.batterySoc = static_cast<uint8_t>(std::clamp<long>(std::lround(static_cast<double>(acc.sumSoc) / acc.socCount), 0, 100));
                avg.flags = 0x07U;
            } else {
                avg.batterySoc = 255U;
                avg.flags = 0x03U;
            }
            rev.push_back(avg);
        };

        for (size_t i = 0; i < _count; ++i) {
            size_t idx = (_head + _capacity - 1 - i) % _capacity;
            Sample const& s = _buffer[idx];
            if (s.timestamp < cutoff) {
                break;
            }

            uint32_t bucket = s.timestamp / kSnapshotIntervalSec;
            if (!hasBucket || bucket != curBucket) {
                flushBucket();
                if (rev.size() >= kSnapshotMaxSamples) {
                    break;
                }
                curBucket = bucket;
                hasBucket = true;
                acc = BucketAcc {};
                acc.timestamp = s.timestamp;
            }

            acc.sumPv += s.pvPowerW;
            acc.sumGrid += s.gridPowerW;
            acc.sumBat += s.batteryPowerW;
            acc.sumLoad += s.consumptionW;
            if ((s.flags & 0x04U) && s.batterySoc <= 100U) {
                acc.sumSoc += s.batterySoc;
                ++acc.socCount;
            }
            ++acc.count;
        }

        if (rev.size() < kSnapshotMaxSamples) {
            flushBucket();
        }

        if (rev.empty()) {
            return false;
        }

        out.assign(rev.rbegin(), rev.rend());
    }

    size_t neededBytes = sizeof(SnapshotHeader) + out.size() * sizeof(Sample);
    size_t existingBytes = 0;
    if (LittleFS.exists(kSnapshotFile)) {
        File existing = LittleFS.open(kSnapshotFile, "r", false);
        if (existing) {
            existingBytes = existing.size();
            existing.close();
        }
    }

    size_t freeBytes = LittleFS.totalBytes() > LittleFS.usedBytes()
        ? (LittleFS.totalBytes() - LittleFS.usedBytes())
        : 0U;
    if (freeBytes + existingBytes < neededBytes + 8192U) {
        ESP_LOGW(TAG, "Skipping history snapshot: insufficient LittleFS space");
        return false;
    }

    File f = LittleFS.open(kSnapshotTmpFile, "w", true);
    if (!f) {
        ESP_LOGE(TAG, "Failed to open %s for writing", kSnapshotTmpFile);
        return false;
    }

    SnapshotHeader hdr {};
    hdr.magic = kSnapshotMagic;
    hdr.version = kSnapshotVersion;
    hdr.count = static_cast<uint16_t>(out.size());
    hdr.savedAt = now;

    size_t written = f.write(reinterpret_cast<const uint8_t*>(&hdr), sizeof(hdr));
    written += f.write(reinterpret_cast<const uint8_t*>(out.data()), out.size() * sizeof(Sample));
    f.close();

    if (written != neededBytes) {
        LittleFS.remove(kSnapshotTmpFile);
        ESP_LOGE(TAG, "Short write on history snapshot");
        return false;
    }

    LittleFS.remove(kSnapshotFile);
    if (!LittleFS.rename(kSnapshotTmpFile, kSnapshotFile)) {
        ESP_LOGE(TAG, "Failed to rename history snapshot");
        return false;
    }

    _lastSnapshotSaveMs = millis();
    ESP_LOGI(TAG, "Saved %zu consolidated history samples (%zu bytes) to LittleFS", out.size(), neededBytes);
    return true;
}

bool EnergyHistoryClass::saveDailySnapshot()
{
    std::vector<DailyRecord> out;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        out = _dailyRecords;
        if (_today.date != 0) {
            bool replaced = false;
            for (auto& rec : out) {
                if (rec.date == _today.date) {
                    rec = _today;
                    replaced = true;
                    break;
                }
            }
            if (!replaced) {
                out.push_back(_today);
            }
        }
    }

    std::sort(out.begin(), out.end(), [](DailyRecord const& a, DailyRecord const& b) {
        return a.date < b.date;
    });
    if (out.size() > kMaxDailyDays) {
        out.erase(out.begin(), out.end() - kMaxDailyDays);
    }

    if (out.empty()) {
        LittleFS.remove(kDailyFile);
        return true;
    }

    size_t neededBytes = sizeof(DailyHeader) + out.size() * sizeof(DailyRecord);
    size_t existingBytes = 0;
    if (LittleFS.exists(kDailyFile)) {
        File existing = LittleFS.open(kDailyFile, "r", false);
        if (existing) {
            existingBytes = existing.size();
            existing.close();
        }
    }

    size_t freeBytes = LittleFS.totalBytes() > LittleFS.usedBytes()
        ? (LittleFS.totalBytes() - LittleFS.usedBytes())
        : 0U;
    if (freeBytes + existingBytes < neededBytes + 4096U) {
        ESP_LOGW(TAG, "Skipping daily energy snapshot: insufficient LittleFS space");
        return false;
    }

    File f = LittleFS.open(kDailyTmpFile, "w", true);
    if (!f) {
        ESP_LOGE(TAG, "Failed to open %s for writing", kDailyTmpFile);
        return false;
    }

    time_t nowEpoch = 0;
    Utils::getEpoch(&nowEpoch);

    DailyHeader hdr {};
    hdr.magic = kDailyMagic;
    hdr.version = kDailyVersion;
    hdr.count = static_cast<uint16_t>(out.size());
    hdr.savedAt = static_cast<uint32_t>(nowEpoch);

    size_t written = f.write(reinterpret_cast<const uint8_t*>(&hdr), sizeof(hdr));
    written += f.write(reinterpret_cast<const uint8_t*>(out.data()), out.size() * sizeof(DailyRecord));
    f.close();

    if (written != neededBytes) {
        LittleFS.remove(kDailyTmpFile);
        ESP_LOGE(TAG, "Short write on daily energy snapshot");
        return false;
    }

    LittleFS.remove(kDailyFile);
    if (!LittleFS.rename(kDailyTmpFile, kDailyFile)) {
        ESP_LOGE(TAG, "Failed to rename daily energy snapshot");
        return false;
    }

    ESP_LOGI(TAG, "Saved %zu daily energy records (%zu bytes) to LittleFS", out.size(), neededBytes);
    return true;
}

void EnergyHistoryClass::clearAll()
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _head = 0;
        _count = 0;
        _dailyRecords.clear();
        _today = DailyRecord {};
        _lastSampleEpoch = 0;
    }
    LittleFS.remove(kSnapshotFile);
    LittleFS.remove(kDailyFile);
    ESP_LOGI(TAG, "Cleared all curve and daily history data");
}

void EnergyHistoryClass::clearCurve()
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _head = 0;
        _count = 0;
    }
    LittleFS.remove(kSnapshotFile);
    ESP_LOGI(TAG, "Cleared curve history data");
}

void EnergyHistoryClass::clearDaily()
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _dailyRecords.clear();
        _today = DailyRecord {};
    }
    LittleFS.remove(kDailyFile);
    ESP_LOGI(TAG, "Cleared all daily energy records");
}

bool EnergyHistoryClass::deleteDailyDate(uint32_t date)
{
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_today.date == date) {
            _today = DailyRecord {};
            _today.date = date;
            changed = true;
        }
        auto it = std::remove_if(_dailyRecords.begin(), _dailyRecords.end(), [date](DailyRecord const& r) {
            return r.date == date;
        });
        if (it != _dailyRecords.end()) {
            _dailyRecords.erase(it, _dailyRecords.end());
            changed = true;
        }
    }
    if (changed) {
        saveDailySnapshot();
        ESP_LOGI(TAG, "Deleted daily energy record for %" PRIu32, date);
    }
    return changed;
}

void EnergyHistoryClass::sampleTask()
{
    if (_buffer == nullptr || _capacity == 0) {
        return;
    }

    time_t now = 0;
    if (!Utils::getEpoch(&now) || now < 1700000000) {
        return;
    }

    auto const& config = Configuration.get();

    float pvW = Datastore.getTotalAcPowerEnabled();
    if (config.SolarCharger.Enabled) {
        auto scStats = SolarCharger.getStats();
        float scPower = scStats->getOutputPowerWatts().value_or(scStats->getPanelPowerWatts().value_or(0.0f));
        pvW += scPower;
    }

    bool meterValid = config.PowerMeter.Enabled && PowerMeter.isDataValid();
    float gridW = config.PowerMeter.Enabled ? PowerMeter.getPowerTotal() : 0.0f;

    bool batValid = false;
    bool socValid = false;
    float batPowerW = 0.0f;
    int16_t batAcDischargeW = 0;
    uint8_t socVal = 255;

    if (config.Battery.Enabled) {
        auto spStats = Battery.getStats();
        batValid = spStats->getAgeSeconds() < 30;
        if (spStats->isSoCValid()) {
            socValid = true;
            float socF = std::clamp(spStats->getSoC(), 0.0f, 100.0f);
            socVal = static_cast<uint8_t>(std::lround(socF));
        }

        if (Battery.supportsAcPowerControl()) {
            batAcDischargeW = Battery.getAcPowerActual();
            batPowerW = -static_cast<float>(batAcDischargeW); // + = charging, - = discharging
        } else if (spStats->isVoltageValid() && spStats->isCurrentValid()) {
            batPowerW = spStats->getVoltage() * spStats->getChargeCurrent();
        }
    }

    float loadW = gridW + Datastore.getTotalAcPowerEnabled() + static_cast<float>(batAcDischargeW);
    if (loadW < 0.0f) {
        loadW = 0.0f;
    }

    auto clampI16 = [](float val) -> int16_t {
        long rounded = std::lround(val);
        return static_cast<int16_t>(std::clamp<long>(rounded, INT16_MIN, INT16_MAX));
    };

    uint32_t nowU32 = static_cast<uint32_t>(now);
    uint32_t todayDate = epochToLocalDate(now);

    Sample s {};
    s.timestamp = nowU32;
    s.pvPowerW = clampI16(pvW);
    s.gridPowerW = clampI16(gridW);
    s.batteryPowerW = clampI16(batPowerW);
    s.consumptionW = clampI16(loadW);
    s.batterySoc = socVal;
    s.flags = (batValid ? 0x01U : 0x00U) | (meterValid ? 0x02U : 0x00U) | (socValid ? 0x04U : 0x00U);

    bool rolloverSave = false;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _buffer[_head] = s;
        _head = (_head + 1) % _capacity;
        if (_count < _capacity) {
            ++_count;
        }

        uint32_t dtSec = kSampleIntervalSec;
        if (_lastSampleEpoch > 0 && nowU32 > _lastSampleEpoch) {
            dtSec = std::clamp<uint32_t>(nowU32 - _lastSampleEpoch, 1U, 30U);
        }
        _lastSampleEpoch = nowU32;

        if (_today.date != todayDate) {
            if (_today.date != 0) {
                bool updated = false;
                for (auto& rec : _dailyRecords) {
                    if (rec.date == _today.date) {
                        rec = _today;
                        updated = true;
                        break;
                    }
                }
                if (!updated) {
                    _dailyRecords.push_back(_today);
                }
                if (_dailyRecords.size() > kMaxDailyDays) {
                    _dailyRecords.erase(_dailyRecords.begin(), _dailyRecords.end() - kMaxDailyDays);
                }
                rolloverSave = true;
                _today = DailyRecord {};
                _today.date = todayDate;
            } else {
                // First valid sample after boot: restore today's entry from LittleFS if present
                _today = DailyRecord {};
                _today.date = todayDate;
                for (auto it = _dailyRecords.begin(); it != _dailyRecords.end(); ++it) {
                    if (it->date == todayDate) {
                        _today = *it;
                        _dailyRecords.erase(it);
                        break;
                    }
                }
            }
        }

        float dtHours = static_cast<float>(dtSec) / 3600.0f;
        _today.pvWh += std::max(0.0f, pvW) * dtHours;
        if (gridW > 0.0f) {
            _today.gridImportWh += gridW * dtHours;
        } else if (gridW < 0.0f) {
            _today.gridExportWh += (-gridW) * dtHours;
        }
        if (batPowerW > 0.0f) {
            _today.batChargeWh += batPowerW * dtHours;
        } else if (batPowerW < 0.0f) {
            _today.batDischargeWh += (-batPowerW) * dtHours;
        }
        _today.loadWh += std::max(0.0f, loadW) * dtHours;
        _today.sampleSec += dtSec;

        if (meterValid) {
            if (auto oImp = PowerMeter.getImport()) {
                _today.meterImportKwh = *oImp;
            }
            if (auto oExp = PowerMeter.getExport()) {
                _today.meterExportKwh = *oExp;
            }
        }
    }

    if (rolloverSave) {
        saveDailySnapshot();
    } else if ((millis() - _lastSnapshotSaveMs) >= kAutoSaveIntervalMs) {
        saveSnapshot();
    }
}

void EnergyHistoryClass::buildDailyJson(JsonVariant& root) const
{
    std::vector<DailyRecord> allDays;
    DailyRecord todayCopy {};
    {
        std::lock_guard<std::mutex> lock(_mutex);
        allDays = _dailyRecords;
        todayCopy = _today;
        if (todayCopy.date == 0) {
            time_t nowEpoch = 0;
            if (Utils::getEpoch(&nowEpoch) && nowEpoch >= 1700000000) {
                uint32_t todayDate = epochToLocalDate(nowEpoch);
                for (auto const& r : allDays) {
                    if (r.date == todayDate) {
                        todayCopy = r;
                        break;
                    }
                }
                if (todayCopy.date == 0) {
                    todayCopy.date = todayDate;
                }
            }
        }
    }

    if (todayCopy.date != 0) {
        bool found = false;
        for (auto& r : allDays) {
            if (r.date == todayCopy.date) {
                r = todayCopy;
                found = true;
                break;
            }
        }
        if (!found) {
            allDays.push_back(todayCopy);
        }
    }

    std::sort(allDays.begin(), allDays.end(), [](DailyRecord const& a, DailyRecord const& b) {
        return a.date > b.date; // newest first
    });

    auto todayObj = root["today"].to<JsonObject>();
    writeDailyToJson(todayObj, todayCopy, true);

    double totPv = 0;
    double totGridIn = 0;
    double totGridOut = 0;
    double totBatChg = 0;
    double totBatDis = 0;
    double totLoad = 0;

    auto daysArr = root["days"].to<JsonArray>();
    for (auto const& r : allDays) {
        auto item = daysArr.add<JsonObject>();
        writeDailyToJson(item, r, r.date == todayCopy.date);
        totPv += r.pvWh;
        totGridIn += r.gridImportWh;
        totGridOut += r.gridExportWh;
        totBatChg += r.batChargeWh;
        totBatDis += r.batDischargeWh;
        totLoad += r.loadWh;
    }

    auto totObj = root["totals"].to<JsonObject>();
    totObj["pvWh"] = std::lround(totPv);
    totObj["gridImportWh"] = std::lround(totGridIn);
    totObj["gridExportWh"] = std::lround(totGridOut);
    totObj["batChargeWh"] = std::lround(totBatChg);
    totObj["batDischargeWh"] = std::lround(totBatDis);
    totObj["loadWh"] = std::lround(totLoad);
}

void EnergyHistoryClass::buildJson(JsonVariant& root, uint32_t rangeSec, size_t maxPoints, uint32_t endTs) const
{
    rangeSec = std::clamp<uint32_t>(rangeSec, 60U, kPsramCapacity * kSampleIntervalSec);
    maxPoints = std::clamp<size_t>(maxPoints, 30U, 240U);

    time_t nowEpoch = 0;
    uint32_t now = (Utils::getEpoch(&nowEpoch) && nowEpoch >= 1700000000)
        ? static_cast<uint32_t>(nowEpoch)
        : 0U;

    std::vector<BucketAcc> buckets;
    uint32_t spanSec = 0;
    uint32_t oldestTs = 0;
    uint32_t newestTs = 0;
    uint32_t windowEnd = endTs;

    {
        std::lock_guard<std::mutex> lock(_mutex);
        root["psram"] = _usesPsram;
        root["capacity"] = _capacity;
        root["count"] = _count;
        root["interval_s"] = kSampleIntervalSec;

        if (_buffer == nullptr || _count == 0) {
            root["now"] = now;
            root["end"] = now;
            root["oldest"] = 0;
            root["newest"] = 0;
            root["span_s"] = 0;
            auto series = root["series"].to<JsonObject>();
            series["t"].to<JsonArray>();
            series["pv"].to<JsonArray>();
            series["grid"].to<JsonArray>();
            series["bat"].to<JsonArray>();
            series["load"].to<JsonArray>();
            series["soc"].to<JsonArray>();
            return;
        }

        size_t newestIdx = (_head + _capacity - 1) % _capacity;
        size_t oldestIdx = (_count == _capacity) ? _head : 0U;
        newestTs = _buffer[newestIdx].timestamp;
        oldestTs = _buffer[oldestIdx].timestamp;
        if (now == 0) {
            now = newestTs;
        }
        spanSec = (newestTs > oldestTs) ? (newestTs - oldestTs) : 0U;

        windowEnd = (endTs > 0 && endTs < now) ? std::max(oldestTs, endTs) : now;
        uint32_t cutoff = (windowEnd > rangeSec) ? (windowEnd - rangeSec) : 0U;

        // First backward pass: count matching samples in [cutoff, windowEnd]
        size_t newestMatchOffset = _count;
        size_t matchCount = 0;
        uint32_t startTs = windowEnd;
        uint32_t endMatchTs = 0;
        for (size_t i = 0; i < _count; ++i) {
            size_t idx = (_head + _capacity - 1 - i) % _capacity;
            Sample const& s = _buffer[idx];
            if (s.timestamp > windowEnd) {
                continue;
            }
            if (s.timestamp < cutoff) {
                break;
            }
            if (newestMatchOffset == _count) {
                newestMatchOffset = i;
                endMatchTs = s.timestamp;
            }
            startTs = s.timestamp;
            ++matchCount;
        }

        if (matchCount > 0) {
            size_t outCount = std::min(matchCount, maxPoints);
            buckets.resize(outCount);
            uint32_t timeSpan = std::max<uint32_t>(1U, endMatchTs - startTs + 1U);

            // Second backward pass: directly aggregate into time-based buckets (zero large vector copy)
            for (size_t k = 0; k < matchCount; ++k) {
                size_t idx = (_head + _capacity - 1 - (newestMatchOffset + k)) % _capacity;
                Sample const& s = _buffer[idx];
                uint32_t dt = (s.timestamp > startTs) ? (s.timestamp - startTs) : 0U;
                size_t b = static_cast<size_t>((static_cast<uint64_t>(dt) * outCount) / timeSpan);
                if (b >= outCount) {
                    b = outCount - 1;
                }

                BucketAcc& acc = buckets[b];
                acc.sumPv += s.pvPowerW;
                acc.sumGrid += s.gridPowerW;
                acc.sumBat += s.batteryPowerW;
                acc.sumLoad += s.consumptionW;
                if ((s.flags & 0x04U) && s.batterySoc <= 100U) {
                    acc.sumSoc += s.batterySoc;
                    ++acc.socCount;
                }
                if (s.timestamp > acc.timestamp) {
                    acc.timestamp = s.timestamp;
                }
                ++acc.count;
            }
        }
    }

    root["now"] = now;
    root["end"] = windowEnd;
    root["oldest"] = oldestTs;
    root["newest"] = newestTs;
    root["span_s"] = spanSec;
    auto series = root["series"].to<JsonObject>();
    auto arrT = series["t"].to<JsonArray>();
    auto arrPv = series["pv"].to<JsonArray>();
    auto arrGrid = series["grid"].to<JsonArray>();
    auto arrBat = series["bat"].to<JsonArray>();
    auto arrLoad = series["load"].to<JsonArray>();
    auto arrSoc = series["soc"].to<JsonArray>();

    for (BucketAcc const& acc : buckets) {
        if (acc.count == 0) {
            continue;
        }
        arrT.add(acc.timestamp);
        arrPv.add(static_cast<int32_t>(std::lround(static_cast<double>(acc.sumPv) / acc.count)));
        arrGrid.add(static_cast<int32_t>(std::lround(static_cast<double>(acc.sumGrid) / acc.count)));
        arrBat.add(static_cast<int32_t>(std::lround(static_cast<double>(acc.sumBat) / acc.count)));
        arrLoad.add(static_cast<int32_t>(std::lround(static_cast<double>(acc.sumLoad) / acc.count)));
        if (acc.socCount > 0) {
            arrSoc.add(static_cast<uint8_t>(std::lround(static_cast<double>(acc.sumSoc) / acc.socCount)));
        } else {
            arrSoc.add(nullptr);
        }
    }
}
