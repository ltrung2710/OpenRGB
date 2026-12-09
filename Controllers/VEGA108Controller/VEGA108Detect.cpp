// SPDX-License-Identifier: GPL-2.0-or-later
#include "DetectionManager.h"
#include "RGBController_VEGA108.h"
#include <cwchar>
DetectedControllers DetectVEGA108(hid_device_info* info,const std::string&){
    DetectedControllers result;
    if(!info || !info->path || !info->product_string ||
       !vega108::matches_device(info->vendor_id,info->product_id,info->usage_page,info->usage) ||
       std::wcscmp(info->product_string,L"VEGA108")!=0) return result;
    hid_device* dev=hid_open_path(info->path);
    if(dev) result.push_back(new RGBController_VEGA108(dev,info->path));
    return result;
}
REGISTER_HID_DETECTOR_PU("WEIKAV VEGA108 (USB)",DetectVEGA108,0x0C45,0x8802,0xFF68,0x61);
