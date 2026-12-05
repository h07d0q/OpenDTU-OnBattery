// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <memory>

namespace Batteries {

class Stats;
class HassIntegration;

class Provider {
public:
    // returns true if the provider is ready for use, false otherwise
    virtual bool init() = 0;
    virtual void deinit() = 0;
    virtual void loop() = 0;
    virtual std::shared_ptr<Stats> getStats() const = 0;
    virtual std::shared_ptr<HassIntegration> getHassIntegration() = 0;

    virtual bool supportsAcPowerControl() const { return false; }
    virtual bool setAcPowerTarget(int16_t /*watts*/) { return false; }
    virtual int16_t getAcPowerActual() const { return 0; }
    virtual uint32_t getLastWriteMs() const { return 0; }
};

} // namespace Batteries
