// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "UniversalRGBReportLearner.h"
namespace UniversalRGB
{
struct Exchange { Bytes output; Bytes response; };
struct SequenceSample { Color rgb{}; std::vector<Exchange> exchanges; };
struct LearnedExchange { LearnedReport report; Bytes ack; };
using LearnedSequence=std::vector<LearnedExchange>;

// All packets must carry RGB data. No static commands, feature reports,
// checksum/counter inference or guessed acknowledgements.
inline bool LearnSequence(const OutputReports& shapes,const std::vector<SequenceSample>& samples,
                          LearnedSequence& learned,std::string& error)
{
    learned.clear();
    if(samples.size()<6 || samples.size()>32 || samples.front().exchanges.empty()
       || samples.front().exchanges.size()>32)
    {error="Need six color samples with 1-32 output packets.";return false;}
    const auto count=samples.front().exchanges.size();
    for(const auto& s:samples) if(s.exchanges.size()!=count)
    {error="Different packet counts. Capture one live color update per sample.";return false;}
    std::array<bool,3> seen{};
    LearnedSequence candidate;
    for(std::size_t k=0;k<count;++k)
    {
        std::vector<Sample> step;
        const auto& ack=samples.front().exchanges[k].response;
        if(ack.size()>513){error="Reply too large.";return false;}
        for(const auto& s:samples)
        {
            if(s.exchanges[k].response!=ack){error="Variable or ambiguous acknowledgement.";return false;}
            step.push_back({s.rgb,s.exchanges[k].output});
        }
        LearnedExchange ex;
        if(!LearnReport(shapes,step,ex.report,error,false))return false;
        ex.ack=ack;
        for(unsigned ch=0;ch<3;++ch)seen[ch]|=!ex.report.offsets[ch].empty();
        candidate.push_back(std::move(ex));
    }
    if(!seen[0]||!seen[1]||!seen[2]){error="Sequence does not include all RGB channels.";return false;}
    for(const auto& ex:candidate)if(ex.ack.empty()!=candidate.front().ack.empty())
    {error="Inconsistent acknowledgements.";return false;}
    learned=std::move(candidate);error.clear();return true;
}
}
