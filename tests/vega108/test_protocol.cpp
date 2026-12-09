#include "VEGA108Protocol.h"
#include <cassert>
#include <iostream>
#include <set>
int main(){
    using namespace vega108;
    assert(matches_device(0x0C45,0x8802,0xFF68,0x61));
    assert(!matches_device(0x0C45,0x8802,0xFF67,0x61));
    assert(!matches_device(0x0C45,0xFEF9,0xFF68,0x61));
    assert(!matches_device(0x17EF,0x8802,0xFF68,0x61));
    assert(std::set<int>(led_ids.begin(),led_ids.end()).size()==108);
    for(int c=0;c<3;c++){
        Colors colors{};
        for(auto& x:colors) x={static_cast<uint8_t>(c==0?255:0),static_cast<uint8_t>(c==1?255:0),static_cast<uint8_t>(c==2?255:0)};
        auto packets=frame_packets(colors);
        assert(packets.size()==8);
        std::vector<uint8_t> data;
        for(size_t i=0;i<packets.size();i++){
            auto& p=packets[i];
            assert(p[0]==0xAA && p[1]==0x32);
            assert((p[3]|(p[4]<<8))==i*56);
            assert(p[2]==(i==7?40:56));
            assert(p[5]==0 && p[6]==(i==7) && p[7]==0);
            data.insert(data.end(),p.begin()+8,p.begin()+8+p[2]);
            auto h=hidapi_report(p);
            assert(h[0]==0 && std::equal(p.begin(),p.end(),h.begin()+1));
        }
        assert(data.size()==432);
        for(size_t i=0;i<108;i++){
            assert(data[4*i]==led_ids[i]);
            for(int j=0;j<3;j++) assert(data[4*i+1+j]==(j==c?255:0));
        }
    }
    std::cout<<"PASS: VEGA108 protocol packets and detection filters\n";
}
