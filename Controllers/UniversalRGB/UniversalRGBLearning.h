// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <string>
class QWidget;
class RGBController;
struct hid_device_info;
namespace UniversalRGB
{
std::string DescribeOutputReports(const hid_device_info* info);
void OpenLearningDialog(QWidget* parent);
// Only locally approved samples, exact identity and descriptor, no native
// detector claim. Caller enforces normal detector precedence and safe mode.
RGBController* TryLearnedController(const hid_device_info* info);
}
