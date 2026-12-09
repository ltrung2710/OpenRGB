// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "UniversalRGBSequence.h"
#include <cstddef>
namespace UniversalRGB
{
// https://desowin.org/usbpcap/captureformat.html
inline unsigned U16(const std::uint8_t* p){return unsigned(p[0])|(unsigned(p[1])<<8);}
inline std::uint32_t U32(const std::uint8_t* p){return U16(p)|(std::uint32_t(U16(p+2))<<16);}
class UsbCaptureParser
{
public:
    UsbCaptureParser(unsigned address,unsigned vid,unsigned pid,unsigned release,unsigned iface,
                     OutputReports shapes):addr(address),vendor(vid),product(pid),revision(release),
                     interface_number(iface),reports(std::move(shapes)){}
    bool Ready()const{return device_ok&&config_ok&&!failed;}
    bool Failed()const{return failed;}
    bool Begin(){if(!Ready()||recording)return false;recording=true;sample_failed=false;frames.clear();return true;}
    bool End(std::vector<Exchange>& out)
    {recording=false;if(failed||sample_failed||frames.empty())return false;out=std::move(frames);frames.clear();return true;}
    void Feed(const std::uint8_t* p,std::size_t n)
    {
        if(failed)return;
        if(n>2097152||buffer.size()+n>2097152){failed=true;return;}
        buffer.insert(buffer.end(),p,p+n);
        std::size_t offset=0;
        if(!header)
        {
            if(buffer.size()<24)return;
            if(U32(buffer.data())!=0xa1b2c3d4||U16(buffer.data()+4)!=2||
               (U32(buffer.data()+20)&0xffff)!=249){failed=true;return;}
            header=true;offset=24;
        }
        while(buffer.size()-offset>=16)
        {
            const auto* h=buffer.data()+offset;
            const unsigned cap=U32(h+8),orig=U32(h+12);
            if(cap>65535||orig<cap||cap<27){failed=true;return;}
            if(buffer.size()-offset-16<cap)break;
            Packet(h+16,cap,orig==cap);if(failed)return;
            offset+=16+cap;
        }
        buffer.erase(buffer.begin(),buffer.begin()+offset);
    }
private:
    void Config(const std::uint8_t* p,unsigned n)
    {
        if(n<9||p[0]!=9||p[1]!=2)return;
        unsigned total=U16(p+2);if(total>n||total<9)return;
        unsigned current=256;bool target=false;
        std::set<unsigned> outs,ins;
        for(unsigned i=0;i<total;)
        {
            if(total-i<2||p[i]<2||p[i]>total-i){failed=true;return;}
            unsigned len=p[i],type=p[i+1];
            if(type==4)
            {
                if(len<9){failed=true;return;}
                current=p[i+2];
                if(current==interface_number)
                {
                    // Only a single non-boot HID interface with no alternate setting.
                    if(target||p[i+3]!=0||p[i+5]!=3||p[i+6]!=0){failed=true;return;}
                    target=true;
                }
            }
            else if(type==5&&current==interface_number)
            {
                if(len<7){failed=true;return;}
                if((p[i+3]&3)==3)
                {unsigned ep=p[i+2];if(ep&0x80)ins.insert(ep);else if(ep)outs.insert(ep);}
            }
            i+=len;
        }
        if(!target||outs.size()>1||ins.size()>1)return;
        unsigned new_out=outs.empty()?256:*outs.begin(),new_in=ins.empty()?256:*ins.begin();
        if(config_ok&&(new_out!=out_ep||new_in!=in_ep)){failed=true;return;}
        out_ep=new_out;in_ep=new_in;config_ok=true;
    }
    void Out(const std::uint8_t* p,unsigned n)
    {
        if(!recording||sample_failed)return;
        if(!n||n>513||frames.size()>=32){sample_failed=true;return;}
        Bytes report(p,p+n);if(reports.count(0))report.insert(report.begin(),0);
        auto found=reports.find(report[0]);
        if(found==reports.end()||found->second.packetSize()!=report.size()){sample_failed=true;return;}
        frames.push_back({std::move(report),{}});
    }
    void In(const std::uint8_t* p,unsigned n)
    {
        // Ignore all other endpoints and all idle input. Never log keyboard input.
        if(!recording||sample_failed||frames.empty()||!n)return;
        if(n>513||!frames.back().response.empty()){sample_failed=true;return;}
        frames.back().response.assign(p,p+n);
    }
    void Packet(const std::uint8_t* p,unsigned n,bool complete)
    {
        const unsigned hdr=U16(p),address=U16(p+19),ep=p[21],transfer=p[22];
        if(address!=addr)return;
        if(hdr<27||hdr>n){failed=true;return;}
        const unsigned len=U32(p+23);
        if(!complete||len>n-hdr){if(recording)sample_failed=true;return;}
        const bool incoming=(p[16]&1)!=0;const auto* d=p+hdr;
        if(transfer==2&&hdr>=28&&incoming&&(p[27]==1||p[27]==3))
        {
            // Require injected USB descriptors to match the selected HID identity.
            if(len==18&&d[0]==18&&d[1]==1)
            {
                if(U16(d+8)!=vendor||U16(d+10)!=product||U16(d+12)!=revision||d[17]!=1)
                {failed=true;return;}
                device_ok=true;
            }
            else if(len>=9&&d[0]==9&&d[1]==2)Config(d,len);
            return;
        }
        if(!Ready()||!recording)return;
        if(transfer==1)
        {
            if(ep==out_ep&&!incoming)Out(d,len);
            if(ep==in_ep&&incoming&&U32(p+10)==0)In(d,len);
        }
        else if(transfer==2&&hdr>=28&&!incoming&&p[27]==0&&len>=8)
        {
            // HID SET_REPORT Output only; not Feature or other control requests.
            if(d[0]==0x21&&d[1]==9&&d[3]==2&&U16(d+4)==interface_number)
            {
                if(U16(d+6)!=len-8){sample_failed=true;return;}
                Out(d+8,len-8);
            }
        }
    }
    unsigned addr,vendor,product,revision,interface_number;
    OutputReports reports;unsigned out_ep=256,in_ep=256;
    bool header=false,failed=false,device_ok=false,config_ok=false,recording=false,sample_failed=false;
    Bytes buffer;std::vector<Exchange> frames;
};
}
