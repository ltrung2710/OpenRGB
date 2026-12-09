// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "RGBController.h"
#include "VEGA108Protocol.h"
#include <hidapi.h>
#include <chrono>
#include <optional>
class RGBController_VEGA108 final : public RGBController {
public:
    RGBController_VEGA108(hid_device* device,const std::string& path);
    ~RGBController_VEGA108() override;
    void SetupZones();
    void DeviceUpdateLEDs() override;
    void DeviceUpdateZoneLEDs(int) override;
    void DeviceUpdateSingleLED(int) override;
    void DeviceUpdateMode() override;
private:
    hid_device* dev;
    bool failed=false;
    std::optional<vega108::Colors> last_frame;
    std::chrono::steady_clock::time_point last_attempt{};
};
