// SPDX-License-Identifier: GPL-2.0-or-later
#include "UniversalRGBUsbCapture.h"
#include <cassert>
#include <iostream>
using namespace UniversalRGB;
void put16(Bytes& b,unsigned i,unsigned v){b[i]=v&255;b[i+1]=(v>>8)&255;}
void put32(Bytes& b,unsigned i,unsigned v){put16(b,i,v);put16(b,i+2,v>>16);}
Bytes Record(unsigned addr,unsigned ep,unsigned transfer,bool in,Bytes data)
{
    unsigned hdr=transfer==2?28:27;
    Bytes b(16+hdr,0);put32(b,8,hdr+data.size());put32(b,12,hdr+data.size());
    put16(b,16,hdr);b[16+16]=in?1:0;put16(b,16+19,addr);b[16+21]=ep;b[16+22]=transfer;
    put32(b,16+23,data.size());if(transfer==2)b[16+27]=in?3:0;
    b.insert(b.end(),data.begin(),data.end());return b;
}
void feed(UsbCaptureParser& p,const Bytes& b){p.Feed(b.data(),b.size());}
int main()
{
    OutputReports shapes;shapes[0].bits=32;shapes[0].writable_bytes={1,2,3,4};
    std::vector<SequenceSample> samples;
    for(Color c:{Color{0,0,0},Color{255,0,0},Color{0,255,0},Color{0,0,255},Color{17,83,149},Color{201,7,98}})
        samples.push_back({c,{{{0,0xa5,c[0],c[1],0},{0x55,0x32}},{{0,0xa6,c[2],c[1],0},{0x55,0x33}}}});
    LearnedSequence result;std::string error;
    assert(LearnSequence(shapes,samples,result,error)&&result.size()==2);
    assert(result[0].report.Render({1,2,3})==Bytes({0,0xa5,1,2,0}));
    assert(result[1].report.Render({1,2,3})==Bytes({0,0xa6,3,2,0}));
    auto bad=samples;bad[5].exchanges[1].response[0]=99;assert(!LearnSequence(shapes,bad,result,error));
    bad=samples;bad[5].exchanges.pop_back();assert(!LearnSequence(shapes,bad,result,error));
    bad=samples;for(auto& s:bad)s.exchanges[0].output={0,0xa5,0,0,0};assert(!LearnSequence(shapes,bad,result,error));
    // Injected descriptors: exact VID/PID/release, interface 3 with interrupt endpoints.
    Bytes header(24,0);put32(header,0,0xa1b2c3d4);put16(header,4,2);put16(header,6,4);put32(header,20,249);
    Bytes device(18,0);device[0]=18;device[1]=1;put16(device,8,0xc45);put16(device,10,0x8802);put16(device,12,0x126);device[17]=1;
    Bytes config{9,2,32,0,1,1,0,0x80,50,9,4,3,0,2,3,0,0,0,7,5,3,3,64,0,1,7,5,0x83,3,64,0,1};
    UsbCaptureParser parser(4,0xc45,0x8802,0x126,3,shapes);
    feed(parser,header);feed(parser,Record(4,0,2,true,device));feed(parser,Record(4,0,2,true,config));
    assert(parser.Ready()&&parser.Begin());
    feed(parser,Record(5,3,1,false,{1,2,3,4})); // unrelated device
    feed(parser,Record(4,0x81,1,true,{1,2,3,4})); // unrelated input endpoint
    auto packet=Record(4,3,1,false,{0xa5,17,83,149});
    parser.Feed(packet.data(),13);parser.Feed(packet.data()+13,packet.size()-13);
    feed(parser,Record(4,0x83,1,true,{0x55,0x32}));
    std::vector<Exchange> frames;assert(parser.End(frames)&&frames.size()==1);
    assert(frames[0].output==Bytes({0,0xa5,17,83,149})&&frames[0].response==Bytes({0x55,0x32}));
    UsbCaptureParser wrong(4,1,2,3,3,shapes);feed(wrong,header);feed(wrong,Record(4,0,2,true,device));assert(wrong.Failed()&&!wrong.Begin());
    std::cout<<"PASS: ordered sequence, acknowledgement validation, targeted USBPcap parsing\n";
}
