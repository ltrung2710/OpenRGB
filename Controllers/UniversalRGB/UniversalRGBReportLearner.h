// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <utility>

namespace UniversalRGB
{
using Bytes = std::vector<std::uint8_t>;
using Color = std::array<std::uint8_t,3>;
struct OutputReport
{
    unsigned bits = 0;
    std::set<unsigned> writable_bytes;
    // HIDAPI always uses byte 0 for the report ID (0 when unnumbered).
    unsigned packetSize() const { return 1 + (bits+7)/8; }
};
using OutputReports = std::map<unsigned,OutputReport>;

inline bool ParseOutputReports(const Bytes& descriptor, OutputReports& reports)
{
    reports.clear();
    if(descriptor.empty() || descriptor.size()>4096) return false;
    struct Globals { unsigned size=0, count=0, id=0; } g;
    std::vector<Globals> stack;
    unsigned collections=0;
    for(std::size_t i=0;i<descriptor.size();)
    {
        const unsigned prefix=descriptor[i++];
        if(prefix==0xFE) return false; // unsupported long item; fail closed
        unsigned n=prefix&3; if(n==3) n=4;
        if(n>descriptor.size()-i) return false;
        unsigned v=0;
        for(unsigned k=0;k<n;++k) v|=static_cast<unsigned>(descriptor[i++])<<(8*k);
        const unsigned type=(prefix>>2)&3, tag=prefix>>4;
        if(type==1)
        {
            if(tag==7) g.size=v;
            else if(tag==8) { if(!v || v>255) return false; g.id=v; }
            else if(tag==9) g.count=v;
            else if(tag==10) { if(stack.size()>=32) return false; stack.push_back(g); }
            else if(tag==11) { if(stack.empty()) return false; g=stack.back(); stack.pop_back(); }
        }
        else if(type==0)
        {
            if(tag==10) ++collections;
            else if(tag==12) { if(!collections) return false; --collections; }
            else if(tag==9)
            {
                if(!collections || !g.size || !g.count || g.size>4096 || g.count>4096 ||
                    static_cast<std::uint64_t>(g.size)*g.count>4096) return false;
                auto& out=reports[g.id];
                const unsigned added=g.size*g.count;
                if(out.bits+added>4096) return false;
                // Only complete, byte-aligned, non-constant eight-bit output fields.
                // Other HID report fields are never learned as color channels.
                if(!(v&1) && g.size==8 && out.bits%8==0)
                    for(unsigned j=0;j<g.count;++j) out.writable_bytes.insert(1+out.bits/8+j);
                out.bits+=added;
            }
        }
    }
    return collections==0 && stack.empty() && !(reports.size()>1 && reports.count(0));
}

inline int HexDigit(char c)
{
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
inline bool DecodeHex(const std::string& s, Bytes& bytes, std::size_t max_bytes=513)
{
    bytes.clear(); int high=-1;
    for(char c:s)
    {
        if(c==' ' || c=='\r' || c=='\n' || c=='\t' || c==':') continue;
        int v=HexDigit(c); if(v<0) return false;
        if(high<0) high=v;
        else { if(bytes.size()>=max_bytes) return false; bytes.push_back(static_cast<std::uint8_t>(16*high+v)); high=-1; }
    }
    return high<0 && !bytes.empty();
}

struct Sample { Color rgb{}; Bytes report; };
struct LearnedReport
{
    Bytes packet;
    std::array<std::vector<unsigned>,3> offsets;
    Bytes Render(Color c) const
    {
        Bytes p=packet;
        for(unsigned channel=0;channel<3;++channel)
            for(auto index:offsets[channel]) p[index]=c[channel];
        return p;
    }
};

// Deliberately limited to one fixed-length volatile RGB output report.
// No arbitrary commands, feature reports, checksums, counters or handshakes.
// Hold out two independent mixed colors; a template is a candidate, NOT proof
// that a hardware command is volatile or that the supplied labels are truthful.
inline bool LearnReport(const OutputReports& shapes, const std::vector<Sample>& samples,
                        LearnedReport& result, std::string& error, bool require_all_channels=true)
{
    result={};
    const auto fail=[&](const char* why){ error=why; return false; };
    if(samples.size()<6 || samples.size()>32) return fail("Need black, red, green, blue and at least two independent mixed-color samples.");
    const auto& first=samples.front().report;
    if(first.empty() || first.size()>513) return fail("Invalid output report size.");
    auto shape=shapes.find(first[0]);
    if(shape==shapes.end() || shape->second.packetSize()!=first.size())
        return fail("Report ID or length does not match the device output descriptor.");
    std::set<Color> unique;
    for(const auto& s:samples)
    {
        if(s.report.size()!=first.size() || s.report[0]!=first[0])
            return fail("Samples use different report IDs or lengths.");
        if(!unique.insert(s.rgb).second) return fail("Color samples must be independent.");
    }
    const std::size_t train=samples.size()-2;
    const std::set<Color> training_colors([&](){std::set<Color> set; for(std::size_t i=0;i<train;++i) set.insert(samples[i].rgb); return set;}());
    if(!training_colors.count(Color{0,0,0}) || !training_colors.count(Color{255,0,0}) ||
       !training_colors.count(Color{0,255,0}) || !training_colors.count(Color{0,0,255}))
        return fail("Training must include black and the three full-intensity primaries.");
    for(std::size_t i=train;i<samples.size();++i)
    {
        const auto& c=samples[i].rgb;
        if(c[0]==c[1] || c[0]==c[2] || c[1]==c[2] ||
           c[0]==0 || c[0]==255 || c[1]==0 || c[1]==255 || c[2]==0 || c[2]==255)
            return fail("The final two holdout colors must use distinct non-extreme RGB components.");
    }
    LearnedReport candidate;
    candidate.packet=first;
    for(unsigned j=1;j<first.size();++j)
    {
        bool fixed=true;
        for(std::size_t i=1;i<train;++i) fixed &= samples[i].report[j]==first[j];
        if(fixed) continue;
        if(!shape->second.writable_bytes.count(j)) return fail("Changing byte is not an eight-bit output field.");
        int match=-1;
        for(unsigned ch=0;ch<3;++ch)
        {
            bool matches=true;
            for(std::size_t i=0;i<train;++i) matches &= samples[i].report[j]==samples[i].rgb[ch];
            if(matches) { if(match>=0) return fail("Ambiguous color channel."); match=static_cast<int>(ch); }
        }
        if(match<0) return fail("Unsupported changing field (possibly checksum, counter or another command).");
        candidate.offsets[static_cast<unsigned>(match)].push_back(j);
    }
    unsigned found=0;
    for(const auto& offsets:candidate.offsets) if(!offsets.empty()) ++found;
    if(!found || (require_all_channels && found!=3)) return fail("Insufficient changing RGB channels.");
    for(const auto& s:samples)
        if(candidate.Render(s.rgb)!=s.report) return fail("Independent color validation failed.");
    result=std::move(candidate);
    error.clear();
    return true;
}
}
