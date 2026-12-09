// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <vector>
namespace vega108 {
constexpr std::uint16_t vid=0x0C45, usb_pid=0x8802;
constexpr std::uint16_t usage_page=0xFF68, usage=0x61;
constexpr std::array<std::uint8_t,108> led_ids={0,1,2,3,4,5,6,7,8,9,10,11,12,99,100,102,13,14,15,96,16,17,18,19,20,21,22,23,24,25,26,27,28,92,103,104,105,29,30,31,109,32,33,34,35,36,37,38,39,40,41,42,43,44,60,106,107,108,45,46,47,110,48,49,50,51,52,53,54,55,56,57,58,59,76,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,90,77,78,79,95,80,81,82,83,84,85,86,87,88,89,91,93,94};
struct RGB { std::uint8_t r{},g{},b{}; };
using Colors=std::array<RGB,led_ids.size()>;
using Packet=std::array<std::uint8_t,64>;
using HidPacket=std::array<std::uint8_t,65>;
inline std::vector<Packet> frame_packets(const Colors& colors) {
    std::array<std::uint8_t,led_ids.size()*4> data{};
    for(std::size_t i=0;i<led_ids.size();++i){
        data[4*i]=led_ids[i]; data[4*i+1]=colors[i].r;
        data[4*i+2]=colors[i].g; data[4*i+3]=colors[i].b;
    }
    std::vector<Packet> packets;
    for(std::size_t offset=0;offset<data.size();offset+=56){
        const auto n=std::min<std::size_t>(56,data.size()-offset);
        Packet p{};
        p[0]=0xAA; p[1]=0x32; p[2]=static_cast<std::uint8_t>(n);
        p[3]=static_cast<std::uint8_t>(offset&0xFF);
        p[4]=static_cast<std::uint8_t>((offset>>8)&0xFF);
        p[6]=static_cast<std::uint8_t>(offset+n==data.size());
        std::copy_n(data.begin()+offset,n,p.begin()+8);
        packets.push_back(p);
    }
    return packets;
}
inline HidPacket hidapi_report(const Packet& p){
    HidPacket result{}; std::copy(p.begin(),p.end(),result.begin()+1); return result;
}
inline bool matches_device(std::uint16_t v,std::uint16_t p,std::uint16_t page,std::uint16_t u){
    return v==vid && p==usb_pid && page==usage_page && u==usage;
}
}
