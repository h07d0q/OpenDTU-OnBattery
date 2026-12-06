// SPDX-License-Identifier: GPL-2.0-or-later
#include <battery/zendure/ZenSdkProvider.h>
#include <Configuration.h>
#include <defaults.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <LogHelper.h>
#include <NetworkSettings.h>
#include <Utils.h>

#undef TAG
static const char* TAG = "battery";
static const char* SUBTAG = "ZendureZenSdk";

namespace Batteries::Zendure {

ZenSdkProvider::ZenSdkProvider()
    : Provider() { }

bool ZenSdkProvider::init()
{
    auto const& config = Configuration.get();

    _host = String(config.Battery.Zendure.Server);
    _host.trim();
    if (_host.isEmpty()) {
        DTU_LOGE("Invalid zenSDK host/IP '%s'!", config.Battery.Zendure.Server);
        return false;
    }

    // Strip optional http:// prefix and extract optional :port if user entered it in Server field
    if (_host.startsWith("http://")) {
        _host.remove(0, 7);
    }
    int slashIdx = _host.indexOf('/');
    if (slashIdx >= 0) {
        _host = _host.substring(0, slashIdx);
    }

    _port = (config.Battery.Zendure.Port == 0 || config.Battery.Zendure.Port == BATTERY_ZENDURE_PORT)
        ? BATTERY_ZENDURE_ZENSDK_PORT
        : config.Battery.Zendure.Port;

    int colonIdx = _host.indexOf(':');
    if (colonIdx >= 0) {
        uint16_t parsedPort = _host.substring(colonIdx + 1).toInt();
        if (parsedPort > 0) {
            _port = parsedPort;
        }
        _host = _host.substring(0, colonIdx);
    }

    _serialNumber = String(config.Battery.Zendure.SerialNumber);
    _serialNumber.trim();
    if (_serialNumber.isEmpty()) {
        _serialNumber = String(config.Battery.Zendure.DeviceId);
        _serialNumber.trim();
    }

    _stats->setManufacturer("Zendure");

    switch (config.Battery.Zendure.DeviceType) {
        case BatteryZendureConfig::DeviceType_t::HYPER2000_A:
        case BatteryZendureConfig::DeviceType_t::HYPER2000_B:
        case BatteryZendureConfig::DeviceType_t::HYPER2000:
            _stats->setDevice(ZENDURE_HYPER2000_NAME);
            _stats->_product = BatteryZendureConfig::DeviceType_t::HYPER2000;
            break;
        case BatteryZendureConfig::DeviceType_t::ACE1500:
            _stats->setDevice(ZENDURE_ACE1500_NAME);
            _stats->_product = BatteryZendureConfig::DeviceType_t::ACE1500;
            break;
        case BatteryZendureConfig::DeviceType_t::AIO2400:
            _stats->setDevice(ZENDURE_AIO2400_NAME);
            _stats->_product = BatteryZendureConfig::DeviceType_t::AIO2400;
            break;
        default:
            _stats->setDevice(ZENDURE_SOLARFLOW4000_MIX_AC_NAME);
            _stats->_product = BatteryZendureConfig::DeviceType_t::SOLARFLOW4000_MIX_AC;
            break;
    }

    if (!_serialNumber.isEmpty()) {
        _stats->setSerial(_serialNumber);
    }

    _pollIntervalMs = std::max<uint32_t>(config.Battery.Zendure.PollingInterval, 1U) * 1000U;
    _nextPollMs = 0;
    _lastWriteMs = 0;
    _pendingAcTarget.reset();
    _lastSentAcTarget.reset();
    _reportedChargeMaxLimit.reset();
    _targetDirty = false;
    _acPowerActual = 0;
    _lastSettingsSyncMs = 0;

    DTU_LOGI("Initialized Zendure zenSDK provider for '%s:%" PRIu16 "' (sn: '%s', poll: %" PRIu32 " ms)",
        _host.c_str(), _port, _serialNumber.isEmpty() ? "<auto>" : _serialNumber.c_str(), _pollIntervalMs);

    return true;
}

void ZenSdkProvider::deinit()
{
    DTU_LOGI("Deinitializing Zendure zenSDK provider");
    _wifiClient.stop();
    _pendingAcTarget.reset();
    _lastSentAcTarget.reset();
    _targetDirty = false;
    _stats->_reachable = false;
}

bool ZenSdkProvider::mqttConnected() const
{
    return NetworkSettings.isConnected();
}

bool ZenSdkProvider::resolveHostIp(IPAddress& ipaddr) const
{
    if (ipaddr.fromString(_host)) {
        return true;
    }

    ipaddr = INADDR_NONE;
    if (Configuration.get().Mdns.Enabled) {
        ipaddr = MDNS.queryHost(_host);
    }

    if (ipaddr == INADDR_NONE && !WiFiGenericClass::hostByName(_host.c_str(), ipaddr)) {
        return false;
    }

    return ipaddr != INADDR_NONE;
}

void ZenSdkProvider::loop()
{
    if (!NetworkSettings.isConnected()) {
        _stats->_reachable = false;
        return;
    }

    auto ms = millis();

    // Serialize HTTP control writes and status polling so we never open concurrent sockets
    if (_targetDirty) {
        applyPendingControl();
    }

    if (ms >= _nextPollMs) {
        _nextPollMs = ms + _pollIntervalMs;
        if (pollReport()) {
            if (!_stats->_reachable) {
                DTU_LOGI("Zendure zenSDK device is reachable");
            }
            _stats->_reachable = true;

            auto const& zCfg = Configuration.get().Battery.Zendure;
            if (!_stats->isCalibrating()
                && zCfg.ControlMode != BatteryZendureConfig::ControlMode::ControlModeReadOnly
                && (ms - _lastSettingsSyncMs >= 30000U || _lastSettingsSyncMs == 0)) {
                JsonDocument doc;
                bool needsSync = false;

                if (_stats->_soc_min != static_cast<float>(zCfg.MinSoC)) {
                    doc[ZENDURE_REPORT_MIN_SOC] = static_cast<uint16_t>(zCfg.MinSoC) * 10U;
                    needsSync = true;
                }
                if (_stats->_soc_max != static_cast<float>(zCfg.MaxSoC)) {
                    doc[ZENDURE_REPORT_MAX_SOC] = static_cast<uint16_t>(zCfg.MaxSoC) * 10U;
                    needsSync = true;
                }
                if (_stats->_inverse_max != zCfg.MaxOutput) {
                    doc[ZENDURE_REPORT_INVERSE_MAX_POWER] = zCfg.MaxOutput;
                    needsSync = true;
                }
                if (_reportedChargeMaxLimit != zCfg.MaxCharge) {
                    doc[ZENDURE_REPORT_CHARGE_MAX_LIMIT] = zCfg.MaxCharge;
                    needsSync = true;
                }

                if (needsSync) {
                    _lastSettingsSyncMs = ms;
                    sendWriteProperties(doc);
                } else {
                    _lastSettingsSyncMs = ms;
                }
            }
        } else if (!isReachable()) {
            if (_stats->_reachable) {
                DTU_LOGW("Zendure zenSDK device unreachable");
            }
            _stats->_reachable = false;
        }
    }
}

bool ZenSdkProvider::pollReport()
{
    IPAddress ipaddr(static_cast<uint32_t>(0));
    if (!resolveHostIp(ipaddr)) {
        DTU_LOGW("Failed to resolve zenSDK host '%s'", _host.c_str());
        return false;
    }

    HTTPClient http;
    http.useHTTP10(true);
    http.setReuse(false);
    http.setConnectTimeout(ZENDURE_ZENSDK_HTTP_TIMEOUT_MS);
    http.setTimeout(ZENDURE_ZENSDK_HTTP_TIMEOUT_MS);

    if (!http.begin(_wifiClient, ipaddr.toString(), _port, ZENDURE_ZENSDK_REPORT_PATH, false)) {
        DTU_LOGE("HTTP begin failed for %s:%" PRIu16 "%s", ipaddr.toString().c_str(), _port, ZENDURE_ZENSDK_REPORT_PATH);
        return false;
    }

    http.setUserAgent("OpenDTU-OnBattery");
    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        DTU_LOGW("zenSDK GET %s failed with HTTP code %d", ZENDURE_ZENSDK_REPORT_PATH, httpCode);
        http.end();
        _wifiClient.stop();
        return false;
    }

    String payload = http.getString();
    http.end();
    _wifiClient.stop();

    if (payload.isEmpty()) {
        DTU_LOGW("zenSDK GET %s returned empty body", ZENDURE_ZENSDK_REPORT_PATH);
        return false;
    }

    JsonDocument json;
    DeserializationError err = deserializeJson(json, payload);

    if (err || json.overflowed()) {
        DTU_LOGE("Failed to parse zenSDK report JSON (%u bytes): %s", payload.length(), err ? err.c_str() : "overflow");
        return false;
    }

    auto ms = millis();
    setLastSeen(ms);

    auto obj = json.as<JsonObjectConst>();

    auto sn = Utils::getJsonElement<String>(obj, ZENDURE_REPORT_SERIAL);
    if (sn.has_value() && !sn->isEmpty()) {
        if (_serialNumber.isEmpty()) {
            _serialNumber = *sn;
            DTU_LOGI("Auto-detected zenSDK serial number '%s'", _serialNumber.c_str());
        }
        _stats->setSerial(*sn);
    }

    std::optional<JsonObjectConst> props = std::nullopt;
    if (obj[ZENDURE_REPORT_PROPERTIES].is<JsonObjectConst>()) {
        props = obj[ZENDURE_REPORT_PROPERTIES].as<JsonObjectConst>();
    } else {
        props = obj;
    }

    Provider::processProperties(props, ms);

    if (props.has_value()) {
        // SolarFlow 4000 Mix AC+ can charge via AC (gridInputPower) even when solarInputPower == 0
        auto solarIn = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_SOLAR_INPUT_POWER).value_or(0);
        auto gridIn = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_GRID_INPUT_POWER).value_or(0);
        uint16_t totalIn = solarIn + gridIn;
        if ((*props)[ZENDURE_REPORT_SOLAR_INPUT_POWER].is<uint16_t>() || (*props)[ZENDURE_REPORT_GRID_INPUT_POWER].is<uint16_t>()) {
            _stats->setInputPower(totalIn);
            if (totalIn > 0) {
                auto chgPwr = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_CHARGE_POWER);
                if (chgPwr.has_value()) {
                    _stats->setChargePower(*chgPwr);
                }
            }
        }

        auto gridInVal = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_GRID_INPUT_POWER);
        if (gridInVal.has_value()) {
            _stats->_grid_input_power = *gridInVal;
        }

        auto acModeVal = Utils::getJsonElement<uint8_t>(*props, ZENDURE_REPORT_AC_MODE);
        if (acModeVal.has_value()) {
            _stats->_ac_mode = *acModeVal;
        }

        auto socStatusVal = Utils::getJsonElement<uint8_t>(*props, ZENDURE_REPORT_SOC_STATUS);
        if (socStatusVal.has_value()) {
            if (_stats->_soc_status != *socStatusVal) {
                DTU_LOGI("Zendure socStatus changed to %" PRIu8 " (%s)", *socStatusVal,
                    *socStatusVal == 1U ? "Calibrating" : "Normal");
            }
            _stats->_soc_status = *socStatusVal;
        }

        auto batCalTimeVal = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_BAT_CAL_TIME);
        if (batCalTimeVal.has_value()) {
            _stats->_bat_cal_time = *batCalTimeVal;
        }

        auto acOut = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_AC_OUTPUT_POWER);
        if (acOut.has_value() && !_stats->_output_power.has_value()) {
            _stats->setOutputPower(*acOut);
        }

        auto chargeMax = Utils::getJsonElement<uint16_t>(*props, ZENDURE_REPORT_CHARGE_MAX_LIMIT);
        if (chargeMax.has_value()) {
            _reportedChargeMaxLimit = *chargeMax;
            _stats->_charge_max_limit = *chargeMax;
        }

        auto numPacks = Utils::getJsonElement<uint8_t>(*props, ZENDURE_REPORT_PACK_NUM);
        if (numPacks.has_value()) {
            _stats->_num_batteries = std::min<uint8_t>(*numPacks, ZENDURE_MAX_PACKS);
        }
    }

    std::optional<JsonArrayConst> packData = std::nullopt;
    if (obj[ZENDURE_REPORT_PACK_DATA].is<JsonArrayConst>()) {
        packData = obj[ZENDURE_REPORT_PACK_DATA].as<JsonArrayConst>();
    }
    if (packData.has_value()) {
        if (_stats->_num_batteries == 0 && packData->size() > 0) {
            _stats->_num_batteries = std::min<uint8_t>(packData->size(), ZENDURE_MAX_PACKS);
        }
        std::string logTag("zenSDK");
        Provider::processPackData(packData, logTag, ms);
    }

    calculateEfficiency();
    updateAcPowerActual();
    return true;
}

void ZenSdkProvider::processPackDataJson(JsonVariantConst& packDataJson, const String& serial, const uint64_t timestamp)
{
    for (auto& entry : _stats->_packData) {
        auto pack = entry.second;
        if (pack->_serial != serial) { continue; }

        pack->setState(Utils::getJsonElement<uint8_t>(packDataJson, ZENDURE_REPORT_PACK_STATE));
        pack->setFirmwareVersion(Utils::getJsonElement<uint32_t>(packDataJson, ZENDURE_REPORT_PACK_FW_VERSION));
        pack->setSoH(Utils::getJsonElement<uint16_t>(packDataJson, ZENDURE_REPORT_PACK_HEALTH));

        auto totalVol = Utils::getJsonElement<uint16_t>(packDataJson, ZENDURE_REPORT_PACK_TOTAL_VOLTAGE);
        auto maxVol = Utils::getJsonElement<uint16_t>(packDataJson, ZENDURE_REPORT_PACK_CELL_MAX_VOLTAGE);
        if (pack->getCellCount() == 15 && totalVol.has_value() && maxVol.has_value() && *maxVol > 0) {
            uint8_t inferredCells = static_cast<uint8_t>(std::round(static_cast<float>(*totalVol) / static_cast<float>(*maxVol)));
            if (inferredCells >= 4 && inferredCells <= 24) {
                pack->setCellCount(inferredCells);
            }
        }

        pack->setVoltage(totalVol);
        pack->setPower(Utils::getJsonElement<uint16_t>(packDataJson, ZENDURE_REPORT_PACK_POWER));

        auto batcur = Utils::getJsonElement<uint16_t>(packDataJson, "batcur");
        if (batcur.has_value()) {
            pack->setCurrent(static_cast<float>(static_cast<int16_t>(*batcur)));
        } else {
            pack->setCurrent();
        }

        pack->setSoCPercent(Utils::getJsonElement<uint8_t>(packDataJson, ZENDURE_REPORT_PACK_SOC));

        auto maxTemp = Utils::getJsonElement<float>(packDataJson, ZENDURE_REPORT_PACK_CELL_MAX_TEMPERATURE);
        if (maxTemp.has_value() && *maxTemp > 1000.0f) {
            maxTemp = *maxTemp / 10.0f; // Convert deci-Kelvin (e.g. 2810 -> 281.0 K)
        }
        pack->setCellTemperatureMaxKelvin(maxTemp);

        pack->setCellVoltageMin(Utils::getJsonElement<uint16_t>(packDataJson, ZENDURE_REPORT_PACK_CELL_MIN_VOLTAGE));
        pack->setCellVoltageMax(maxVol);

        pack->_lastUpdate = timestamp;

        if (entry.first == 1 && _stats->_num_batteries == 1) {
            auto voltage = Utils::getJsonElement<uint16_t>(packDataJson, ZENDURE_REPORT_PACK_TOTAL_VOLTAGE);
            if (voltage.has_value()) {
                _stats->setVoltage(static_cast<float>(*voltage) / 100.0f, timestamp);
            }
        }
        return;
    }
}

void ZenSdkProvider::updateAcPowerActual()
{
    if (_stats->_state == State::Charging || (_stats->_charge_power.value_or(0) > 0 && _stats->_discharge_power.value_or(0) == 0)) {
        uint16_t p = _stats->_input_power.value_or(_stats->_charge_power.value_or(0));
        _acPowerActual = -static_cast<int16_t>(std::min<uint16_t>(p, INT16_MAX));
    } else if (_stats->_state == State::Discharging || _stats->_discharge_power.value_or(0) > 0) {
        uint16_t p = _stats->_output_power.value_or(_stats->_discharge_power.value_or(0));
        _acPowerActual = static_cast<int16_t>(std::min<uint16_t>(p, INT16_MAX));
    } else {
        _acPowerActual = 0;
    }
}

bool ZenSdkProvider::setAcPowerTarget(int16_t watts)
{
    if (_stats->isCalibrating()) {
        _targetDirty = false;
        _pendingAcTarget.reset();
        return false;
    }

    auto const& zCfg = Configuration.get().Battery.Zendure;
    if (zCfg.ControlMode == BatteryZendureConfig::ControlMode::ControlModeReadOnly) {
        return false;
    }

    int16_t maxCharge = static_cast<int16_t>(std::min<uint16_t>(zCfg.MaxCharge, INT16_MAX));
    int16_t maxDischarge = static_cast<int16_t>(std::min<uint16_t>(zCfg.MaxOutput, INT16_MAX));

    int16_t clamped = watts;
    if (clamped < -maxCharge) { clamped = -maxCharge; }
    if (clamped > maxDischarge) { clamped = maxDischarge; }

    // Enforce SoC bounds if valid SoC is available
    if (_stats->isSoCValid()) {
        float soc = _stats->getSoC();
        if (clamped < 0 && soc >= static_cast<float>(zCfg.MaxSoC)) {
            clamped = 0;
        } else if (clamped > 0 && soc <= static_cast<float>(zCfg.MinSoC)) {
            clamped = 0;
        }
    }

    if (_lastSentAcTarget.has_value() && *_lastSentAcTarget == clamped && !_targetDirty) {
        return true;
    }

    _pendingAcTarget = clamped;
    _targetDirty = true;
    return true;
}

void ZenSdkProvider::applyPendingControl()
{
    if (!_pendingAcTarget.has_value() || _serialNumber.isEmpty()) {
        return;
    }

    int16_t target = *_pendingAcTarget;
    JsonDocument propsDoc;
    propsDoc[ZENDURE_REPORT_SMART_MODE] = 1U;

    if (target < 0) {
        propsDoc[ZENDURE_REPORT_AC_MODE] = ZENDURE_ZENSDK_AC_MODE_CHARGE;
        propsDoc[ZENDURE_REPORT_INPUT_LIMIT] = static_cast<uint16_t>(-target);
        propsDoc[ZENDURE_REPORT_OUTPUT_LIMIT] = 0U;
    } else if (target > 0) {
        propsDoc[ZENDURE_REPORT_AC_MODE] = ZENDURE_ZENSDK_AC_MODE_DISCHARGE;
        propsDoc[ZENDURE_REPORT_OUTPUT_LIMIT] = static_cast<uint16_t>(target);
        propsDoc[ZENDURE_REPORT_INPUT_LIMIT] = 0U;
    } else {
        // acMode=2 with outputLimit=0 puts SolarFlow 4000 Mix AC+ into 0W standby (acMode=0 falls back to 200W)
        propsDoc[ZENDURE_REPORT_AC_MODE] = ZENDURE_ZENSDK_AC_MODE_DISCHARGE;
        propsDoc[ZENDURE_REPORT_INPUT_LIMIT] = 0U;
        propsDoc[ZENDURE_REPORT_OUTPUT_LIMIT] = 0U;
    }

    if (sendWriteProperties(propsDoc)) {
        _lastSentAcTarget = target;
        _targetDirty = false;
        _lastWriteMs = millis();
        DTU_LOGD("zenSDK AC power target applied: %d W", target);
    }
}

bool ZenSdkProvider::sendWriteProperties(JsonDocument const& propsDoc)
{
    if (_serialNumber.isEmpty()) {
        DTU_LOGW("Cannot send zenSDK write command: serial number unknown");
        return false;
    }

    IPAddress ipaddr(static_cast<uint32_t>(0));
    if (!resolveHostIp(ipaddr)) {
        DTU_LOGW("Failed to resolve zenSDK host '%s' for write", _host.c_str());
        return false;
    }

    JsonDocument bodyDoc;
    bodyDoc[ZENDURE_REPORT_SERIAL] = _serialNumber;
    bodyDoc[ZENDURE_REPORT_PROPERTIES] = propsDoc.as<JsonVariantConst>();

    String body;
    serializeJson(bodyDoc, body);

    HTTPClient http;
    http.useHTTP10(true);
    http.setReuse(false);
    http.setConnectTimeout(ZENDURE_ZENSDK_HTTP_TIMEOUT_MS);
    http.setTimeout(ZENDURE_ZENSDK_HTTP_TIMEOUT_MS);

    if (!http.begin(_wifiClient, ipaddr.toString(), _port, ZENDURE_ZENSDK_WRITE_PATH, false)) {
        DTU_LOGE("HTTP begin failed for POST %s:%" PRIu16 "%s", ipaddr.toString().c_str(), _port, ZENDURE_ZENSDK_WRITE_PATH);
        return false;
    }

    http.setUserAgent("OpenDTU-OnBattery");
    http.addHeader("Content-Type", "application/json");
    int httpCode = http.POST(body);
    http.end();
    _wifiClient.stop();

    if (httpCode < 200 || httpCode >= 300) {
        DTU_LOGW("zenSDK POST %s failed with HTTP code %d (payload: %s)", ZENDURE_ZENSDK_WRITE_PATH, httpCode, body.c_str());
        return false;
    }

    return true;
}

} // namespace Batteries::Zendure
