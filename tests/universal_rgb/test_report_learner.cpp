// SPDX-License-Identifier: GPL-2.0-or-later
#include "UniversalRGBReportLearner.h"
#include <cassert>
#include <iostream>
using namespace UniversalRGB;

int main()
{
    // Synthetic vendor descriptor: Report ID 7, eight 8-bit output fields.
    Bytes descriptor{0x06,0x00,0xFF,0x09,0x01,0xA1,0x01,0x85,0x07,0x75,0x08,0x95,0x08,0x91,0x02,0xC0};
    OutputReports shapes;
    assert(ParseOutputReports(descriptor,shapes));
    assert(shapes.size()==1 && shapes.at(7).packetSize()==9);
    assert(shapes.at(7).writable_bytes.size()==8);
    std::vector<Sample> samples;
    for(Color rgb:{Color{0,0,0},Color{255,0,0},Color{0,255,0},Color{0,0,255},Color{17,83,149},Color{201,7,98}})
        samples.push_back({rgb,{7,0xA5,rgb[2],rgb[0],rgb[1],rgb[2],rgb[0],rgb[1],0}});
    LearnedReport learned;
    std::string error;
    assert(LearnReport(shapes,samples,learned,error));
    assert(learned.Render({19,42,67})==Bytes({7,0xA5,67,19,42,67,19,42,0}));
    auto bad=samples;
    bad.back().report[8]=99;
    assert(!LearnReport(shapes,bad,learned,error)); // independent validation
    bad=samples; bad[1].report[8]=13;
    assert(!LearnReport(shapes,bad,learned,error)); // counter/checksum
    bad=samples; bad[0].report[0]=8;
    assert(!LearnReport(shapes,bad,learned,error)); // report mismatch
    bad=samples; bad[1].report.pop_back();
    assert(!LearnReport(shapes,bad,learned,error));
    bad=samples; bad.back().rgb=bad[4].rgb;
    assert(!LearnReport(shapes,bad,learned,error));
    bad=samples; bad.erase(bad.begin()+3);
    assert(!LearnReport(shapes,bad,learned,error));
    // Constant output fields cannot be learned as channels.
    descriptor[14]=0x03;
    assert(ParseOutputReports(descriptor,shapes) && shapes.at(7).writable_bytes.empty());
    assert(!LearnReport(shapes,samples,learned,error));
    // Feature reports never qualify.
    descriptor[13]=0xB1;
    assert(ParseOutputReports(descriptor,shapes) && shapes.empty());
    assert(!LearnReport(shapes,samples,learned,error));
    descriptor.pop_back();
    assert(!ParseOutputReports(descriptor,shapes));
    Bytes hex;
    assert(DecodeHex("07:A5 01 02",hex) && hex==Bytes({7,165,1,2}));
    assert(!DecodeHex("0Z",hex));
    assert(!DecodeHex("123",hex));
    std::cout<<"PASS: report descriptor, RGB inference, independent validation, refusal of unsupported reports\n";
}
