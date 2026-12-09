// SPDX-License-Identifier: GPL-2.0-or-later
#include "RGBController_VEGA108.h"
#include "LogManager.h"
#include <algorithm>
#include <thread>
/**------------------------------------------------------------------*\
    @name WEIKAV VEGA108 (USB, experimental)
    @category Keyboard
    @type HID
    @save :x:
    @direct :white_check_mark:
    @effects :x:
    @detectors DetectVEGA108
    @comment Experimental; only USB per-key RGB; hardware unverified.
\*-------------------------------------------------------------------*/
RGBController_VEGA108::RGBController_VEGA108(hid_device* device,const std::string& path):dev(device){
    name="WEIKAV VEGA108"; vendor="WEIKAV";
    description="VEGA108 USB per-key RGB (experimental)";
    location="HID: "+path; type=DEVICE_TYPE_KEYBOARD;
    mode direct; direct.name="Direct"; direct.value=0;
    direct.flags=MODE_FLAG_HAS_PER_LED_COLOR;
    direct.color_mode=MODE_COLORS_PER_LED; modes.push_back(direct);
    SetupZones();
}
RGBController_VEGA108::~RGBController_VEGA108(){ Shutdown(); hid_close(dev); }
void RGBController_VEGA108::SetupZones(){
    if(!zones.empty()) return;
    zone keys; keys.name="Key backlight"; keys.type=ZONE_TYPE_LINEAR;
    keys.leds_min=keys.leds_max=keys.leds_count=static_cast<unsigned>(vega108::led_ids.size());
    zones.push_back(keys);
    for(auto id:vega108::led_ids){
        led key; key.name="Key LED "+std::to_string(id); key.value=id; leds.push_back(key);
    }
    SetupColors();
}
void RGBController_VEGA108::DeviceUpdateLEDs(){
    using namespace std::chrono;
    if(failed || colors.size()!=vega108::led_ids.size()) return;
    vega108::Colors frame{};
    for(std::size_t i=0;i<frame.size();++i){
        frame[i]={static_cast<uint8_t>(RGBGetRValue(colors[i])),
                  static_cast<uint8_t>(RGBGetGValue(colors[i])),
                  static_cast<uint8_t>(RGBGetBValue(colors[i]))};
    }
    if(last_frame && std::equal(frame.begin(),frame.end(),last_frame->begin(),
        [](const auto& a,const auto& b){return a.r==b.r && a.g==b.g && a.b==b.b;})) return;
    std::this_thread::sleep_until(last_attempt+milliseconds(50));
    last_attempt=steady_clock::now();
    for(const auto& packet:vega108::frame_packets(frame)){
        const auto report=vega108::hidapi_report(packet);
        if(hid_write(dev,report.data(),report.size())!=static_cast<int>(report.size())){
            failed=true; break;
        }
        unsigned char response[65]{};
        int count=hid_read_timeout(dev,response,sizeof(response),150);
        int start=(count==65 && response[0]==0)?1:0;
        if(count<start+2 || response[start]!=0x55 || response[start+1]!=0x32){
            failed=true; break;
        }
    }
    if(failed) LOG_ERROR("[VEGA108] RGB transfer failed; stopped until device is reopened");
    else last_frame=frame;
}
void RGBController_VEGA108::DeviceUpdateZoneLEDs(int){ DeviceUpdateLEDs(); }
void RGBController_VEGA108::DeviceUpdateSingleLED(int){ DeviceUpdateLEDs(); }
void RGBController_VEGA108::DeviceUpdateMode(){}
