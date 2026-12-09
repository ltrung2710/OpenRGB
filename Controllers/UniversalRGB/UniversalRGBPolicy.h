// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace UniversalRGB
{
// HID Usage Tables: Lighting And Illumination page / LampArray collection.
// The usage is an advertised protocol, not an inferred vendor-specific command.
constexpr bool IsLampArray(unsigned int page, unsigned int usage)
{
    return page == 0x59 && usage == 0x01;
}
constexpr bool CanUseStandardFallback(unsigned int page, unsigned int usage,
                                      bool native_claim, bool wrapped_claim)
{
    return IsLampArray(page, usage) && !native_claim && !wrapped_claim;
}
inline bool IsStandardDetector(const std::string& name)
{
    return name == "HID LampArray Device";
}
enum class InterfaceKind { StandardLampArray, VendorDefined, Other };
constexpr InterfaceKind Classify(unsigned int page, unsigned int usage)
{
    return IsLampArray(page, usage) ? InterfaceKind::StandardLampArray :
           page >= 0xFF00 && page <= 0xFFFF ? InterfaceKind::VendorDefined :
           InterfaceKind::Other;
}
}
