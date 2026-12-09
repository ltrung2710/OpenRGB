#include "UniversalRGBPolicy.h"
#include <cassert>
#include <iostream>
using namespace UniversalRGB;
int main()
{
    // Standard usage is independent of manufacturer and product IDs.
    assert(IsLampArray(0x59, 1));
    assert(CanUseStandardFallback(0x59, 1, false, false));
    // A specific driver claim takes priority even if the driver is disabled.
    assert(!CanUseStandardFallback(0x59, 1, true, false));
    assert(!CanUseStandardFallback(0x59, 1, false, true));
    assert(!CanUseStandardFallback(0x59, 1, true, true));
    assert(!CanUseStandardFallback(0x59, 2, false, false));
    assert(!CanUseStandardFallback(0xFF68, 0x61, false, false));
    assert(!CanUseStandardFallback(0x01, 0x06, false, false));
    assert(!CanUseStandardFallback(0x0C, 0x01, false, false));
    assert(IsStandardDetector("HID LampArray Device"));
    assert(!IsStandardDetector("Vendor keyboard"));
    assert(Classify(0x59, 1)==InterfaceKind::StandardLampArray);
    assert(Classify(0xFF68, 0x61)==InterfaceKind::VendorDefined);
    assert(Classify(0x01, 0x06)==InterfaceKind::Other);
    std::cout << "PASS: standard protocol matching, native driver priority and unknown HID isolation\n";
}
