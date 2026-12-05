// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <battery/zendure/Provider.h>
#include <WiFiClient.h>
#include <optional>

namespace Batteries::Zendure {

class ZenSdkProvider : public Provider {
public:
    ZenSdkProvider();

    bool init() final;
    void deinit() final;
    void loop() final;

    bool supportsAcPowerControl() const final { return true; }
    bool setAcPowerTarget(int16_t watts) final;
    int16_t getAcPowerActual() const final { return _acPowerActual; }
    uint32_t getLastWriteMs() const final { return _lastWriteMs; }

protected:
    void timesync() final {}
    void shutdown() const final {}
    void writeSettings() final {}
    void processPackDataJson(JsonVariantConst& packDataJson, const String& serial, const uint64_t timestamp) final;
    void setBypassMode(BatteryZendureConfig::BypassMode_t /*mode*/) const final {}
    bool mqttConnected() const final;

private:
    bool resolveHostIp(IPAddress& ipaddr) const;
    bool pollReport();
    bool sendWriteProperties(JsonDocument const& propsDoc);
    void applyPendingControl();
    void updateAcPowerActual();

    String _host;
    uint16_t _port = 80;
    String _serialNumber;
    WiFiClient _wifiClient;

    uint32_t _pollIntervalMs = 2000;
    uint32_t _nextPollMs = 0;
    uint32_t _lastWriteMs = 0;

    std::optional<int16_t> _pendingAcTarget = std::nullopt;
    std::optional<int16_t> _lastSentAcTarget = std::nullopt;
    std::optional<uint16_t> _reportedChargeMaxLimit = std::nullopt;
    bool _targetDirty = false;
    int16_t _acPowerActual = 0;
    uint32_t _lastSettingsSyncMs = 0;
};

} // namespace Batteries::Zendure
