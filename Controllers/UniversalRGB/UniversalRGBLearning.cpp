// SPDX-License-Identifier: GPL-2.0-or-later
#include "UniversalRGBLearning.h"
#include "UniversalRGBReportLearner.h"
#include "DetectionManager.h"
#include "RGBController.h"
#include "ResourceManager.h"
#include "LogManager.h"
#include <QMessageBox>
#include <QPushButton>
#include <QWidget>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <hidsdi.h>
#include <hidapi.h>
#include <hidapi_winapi.h>
#include <QCryptographicHash>
#include <QFile>
#include <QSaveFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QClipboard>
#include <QApplication>
#include <QStringList>
#include <chrono>
#include <memory>
#include <utility>
#include <thread>
#include <nlohmann/json.hpp>
#include "UniversalRGBLiveCapture.h"

namespace
{
using namespace UniversalRGB;
using Json=nlohmann::json;
using HidList=std::unique_ptr<hid_device_info,decltype(&hid_free_enumeration)>;
using HidHandle=std::unique_ptr<hid_device,decltype(&hid_close)>;

bool Eligible(const hid_device_info* info)
{
    return info && info->path && info->product_string && info->product_string[0]
        && info->bus_type==HID_API_BUS_USB && info->interface_number>=0
        && info->usage_page>=0xFF00;
}
std::string Utf8(const wchar_t* text)
{
    return text ? QString::fromWCharArray(text).toUtf8().toStdString() : std::string();
}
Json Identity(const hid_device_info* info)
{
    return {{"vid",info->vendor_id},{"pid",info->product_id},{"release",info->release_number},
        {"usage_page",info->usage_page},{"usage",info->usage},{"interface",info->interface_number},
        {"product",Utf8(info->product_string)},{"manufacturer",Utf8(info->manufacturer_string)}};
}
Json LocalBinding(const hid_device_info* info)
{
    // Serial and OS path are used locally only, never copied to diagnostics.
    std::string serial=Utf8(info->serial_number);
    return serial.empty() ? Json{{"path",info->path}} : Json{{"serial",serial}};
}
Bytes ReadDescriptor(const hid_device_info* info)
{
    if(!Eligible(info)) return {};
    const std::wstring path=QString::fromUtf8(info->path).toStdWString();
    // Metadata-only access. No read/write access to any HID report, and no
    // output/feature report calls. This also avoids reading keyboard input.
    HANDLE handle=CreateFileW(path.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,
                             nullptr,OPEN_EXISTING,0,nullptr);
    if(handle==INVALID_HANDLE_VALUE) return {};
    PHIDP_PREPARSED_DATA data=nullptr;
    Bytes descriptor(HID_API_MAX_REPORT_DESCRIPTOR_SIZE);
    int length=-1;
    if(HidD_GetPreparsedData(handle,&data))
    {
        length=hid_winapi_descriptor_reconstruct_pp_data(data,descriptor.data(),descriptor.size());
        HidD_FreePreparsedData(data);
    }
    CloseHandle(handle);
    if(length<=0 || static_cast<std::size_t>(length)>descriptor.size()) return {};
    descriptor.resize(static_cast<std::size_t>(length));
    return descriptor;
}
std::string Hash(const Bytes& data)
{
    return QCryptographicHash::hash(QByteArray(reinterpret_cast<const char*>(data.data()),
                                    static_cast<int>(data.size())),QCryptographicHash::Sha256).toHex().toStdString();
}
QString ProfilePath()
{
    return QString::fromStdWString((ResourceManager::get()->GetConfigurationDirectory() /
                                   "UniversalRGB-LocalProfiles.json").wstring());
}
Json ReadProfiles()
{
    QFile file(ProfilePath());
    if(!file.exists()) return Json::array();
    if(!file.open(QIODevice::ReadOnly) || file.size()>1024*1024) return nullptr;
    const QByteArray raw=file.readAll();
    Json value=Json::parse(raw.constData(),raw.constData()+raw.size(),nullptr,false);
    if(!value.is_array() || value.size()>32) return nullptr;
    return value;
}
bool SaveProfiles(const Json& profiles)
{
    QSaveFile file(ProfilePath());
    const auto content=profiles.dump(2);
    return file.open(QIODevice::WriteOnly) &&
           file.write(content.data(),static_cast<qint64>(content.size()))==static_cast<qint64>(content.size()) &&
           file.commit();
}
bool ParseSamples(const Json& capture, std::vector<SequenceSample>& samples)
{
    samples.clear();
    if(!capture.is_object() || !capture.contains("samples") || !capture["samples"].is_array()
       || capture["samples"].size()<6 || capture["samples"].size()>32) return false;
    for(const auto& item:capture["samples"])
    {
        if(!item.is_object() || !item.contains("rgb") || !item["rgb"].is_array() || item["rgb"].size()!=3
           ) return false;
        SequenceSample s;
        for(unsigned i=0;i<3;++i)
        {
            const auto& n=item["rgb"][i];
            if(!n.is_number_integer() || n<0 || n>255) return false;
            s.rgb[i]=n.get<std::uint8_t>();
        }
        if(item.contains("output_report") && item["output_report"].is_string())
        {
            Exchange ex;
            if(!DecodeHex(item["output_report"].get<std::string>(),ex.output))return false;
            s.exchanges.push_back(std::move(ex));
        }
        else if(item.contains("exchanges") && item["exchanges"].is_array() &&
                !item["exchanges"].empty() && item["exchanges"].size()<=32)
        {
            for(const auto& entry:item["exchanges"])
            {
                if(!entry.is_object() || !entry.contains("out") || !entry["out"].is_string()
                   || !entry.contains("ack") || !entry["ack"].is_string())return false;
                Exchange ex;
                if(!DecodeHex(entry["out"].get<std::string>(),ex.output))return false;
                const auto ack=entry["ack"].get<std::string>();
                if(!ack.empty()&&!DecodeHex(ack,ex.response))return false;
                s.exchanges.push_back(std::move(ex));
            }
        }
        else return false;
        samples.push_back(std::move(s));
    }
    return true;
}
bool ValidateCapture(const Json& capture, const hid_device_info* info, const Bytes& descriptor,
                     LearnedSequence& learned, std::string& error)
{
    if(!capture.is_object() || !capture.contains("device") || capture["device"]!=Identity(info)
       || !capture.contains("descriptor_sha256") || capture["descriptor_sha256"]!=Hash(descriptor))
    { error="Capture identity or descriptor fingerprint does not match this device."; return false; }
    std::vector<SequenceSample> samples;
    OutputReports reports;
    if(!ParseSamples(capture,samples) || !ParseOutputReports(descriptor,reports))
    { error="Invalid sample format or unsupported output report descriptor."; return false; }
    return LearnSequence(reports,samples,learned,error);
}

class LearnedRGBController final : public RGBController
{
public:
    LearnedRGBController(HidHandle device, LearnedSequence report, const hid_device_info* info)
        : dev(std::move(device)), learned(std::move(report))
    {
        name=Utf8(info->product_string)+" (Learned RGB)";
        vendor=Utf8(info->manufacturer_string);
        description="Local approved RGB output sequence (single color zone)";
        location="HID: "+std::string(info->path);
        serial=Utf8(info->serial_number);
        type=DEVICE_TYPE_ACCESSORY;
        mode direct;
        direct.name="Direct";
        direct.value=0;
        direct.flags=MODE_FLAG_HAS_PER_LED_COLOR;
        direct.color_mode=MODE_COLORS_PER_LED;
        modes.push_back(direct);
        zone z;
        z.name="Whole device";
        z.type=ZONE_TYPE_SINGLE;
        z.leds_count=z.leds_min=z.leds_max=1;
        zones.push_back(z);
        led l;
        l.name="RGB";
        l.value=0;
        leds.push_back(l);
        SetupColors();
        hid_winapi_set_write_timeout(dev.get(),200);
        // No constructor writes. Normal OpenRGB updates use the approved profile.
    }
    ~LearnedRGBController() override { Shutdown(); }
    void DeviceUpdateLEDs() override
    {
        if(failed || colors.size()!=1) return;
        const Color rgb{static_cast<std::uint8_t>(RGBGetRValue(colors[0])),
                        static_cast<std::uint8_t>(RGBGetGValue(colors[0])),
                        static_cast<std::uint8_t>(RGBGetBValue(colors[0]))};
        if(have_last && rgb==last) return;
        std::this_thread::sleep_until(last_attempt+std::chrono::milliseconds(100));
        last_attempt=std::chrono::steady_clock::now();
        if(!learned.front().ack.empty())
        {
            unsigned char stale[513]{};
            if(hid_read_timeout(dev.get(),stale,sizeof(stale),0)!=0)
            {failed=true;LOG_ERROR("[UniversalRGB] Unexpected queued response; stopped.");return;}
        }
        for(const auto& step:learned)
        {
            const auto packet=step.report.Render(rgb);
            if(hid_write(dev.get(),packet.data(),packet.size())!=static_cast<int>(packet.size()))
            {failed=true;break;}
            if(!step.ack.empty())
            {
                unsigned char response[513]{};
                const int n=hid_read_timeout(dev.get(),response,sizeof(response),250);
                if(n<=0 || Bytes(response,response+n)!=step.ack){failed=true;break;}
            }
            else std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
        if(failed)
        {
            LOG_ERROR("[UniversalRGB] Learned RGB output or acknowledgement failed. Stopped until reconnect.");
            return;
        }
        last=rgb; have_last=true;
    }
    void DeviceUpdateZoneLEDs(int) override { DeviceUpdateLEDs(); }
    void DeviceUpdateSingleLED(int) override { DeviceUpdateLEDs(); }
    void DeviceUpdateMode() override { DeviceUpdateLEDs(); }
    void DeviceSaveMode() override {} // never issue a save command
private:
    HidHandle dev;
    LearnedSequence learned;
    bool failed=false, have_last=false;
    Color last{};
    std::chrono::steady_clock::time_point last_attempt{};
};

bool Unclaimed(hid_device_info* info)
{
    auto* dm=DetectionManager::get();
    return Eligible(info) && dm->GetHIDDetectorCandidates(info).empty()
        && !dm->GetRegisteredHIDPaths().count(info->path);
}
}

namespace UniversalRGB
{
std::string DescribeOutputReports(const hid_device_info* info)
{
    if(!Eligible(info)) return {};
    OutputReports reports;
    const Bytes descriptor=ReadDescriptor(info);
    if(!ParseOutputReports(descriptor,reports)) return "Descriptor unavailable or unsupported";
    if(reports.empty()) return "No HID Output reports advertised (Feature reports are not tested)";
    std::string summary="HID Output:";
    for(const auto& report:reports)
        summary+=" ID="+std::to_string(report.first)+" length="+std::to_string(report.second.packetSize())
                +" bytes; "+std::to_string(report.second.writable_bytes.size())+" byte fields;";
    return summary;
}

RGBController* TryLearnedController(const hid_device_info* info)
{
    if(!Eligible(info)) return nullptr;
    // Read the local profile file before touching hardware. No profile means
    // no opened device, no commands, and no attempt to guess a protocol.
    try
    {
        const Json profiles=ReadProfiles();
        if(!profiles.is_array()) return nullptr;
        for(const auto& p:profiles)
        {
            if(!p.is_object() || !p.contains("enabled") || p["enabled"]!=true ||
               !p.contains("binding") || p["binding"]!=LocalBinding(info) ||
               !p.contains("capture") || !p["capture"].is_object() ||
               !p["capture"].contains("device") || p["capture"]["device"]!=Identity(info)) continue;
            const Bytes descriptor=ReadDescriptor(info);
            LearnedSequence learned;
            std::string error;
            if(descriptor.empty() || !ValidateCapture(p["capture"],info,descriptor,learned,error)) continue;
            HidHandle handle(hid_open_path(info->path), &hid_close);
            if(!handle) return nullptr;
            const auto* actual=hid_get_device_info(handle.get());
            if(!Eligible(actual) || Identity(actual)!=Identity(info) || LocalBinding(actual)!=LocalBinding(info)) return nullptr;
            Bytes current(HID_API_MAX_REPORT_DESCRIPTOR_SIZE);
            int n=hid_get_report_descriptor(handle.get(),current.data(),current.size());
            if(n<=0 || static_cast<std::size_t>(n)>current.size()) return nullptr;
            current.resize(static_cast<std::size_t>(n));
            if(current!=descriptor) return nullptr;
            return new LearnedRGBController(std::move(handle),std::move(learned),info);
        }
    }
    catch(const std::exception& e)
    { LOG_ERROR("[UniversalRGB] Local learned profile rejected: %s", e.what()); }
    return nullptr;
}

void OpenLearningDialog(QWidget* parent)
{
    // Only unclaimed vendor-defined USB interfaces; never read input reports.
    HidList devices(hid_enumerate(0,0),&hid_free_enumeration);
    QStringList labels;
    std::vector<hid_device_info*> choices;
    for(auto* d=devices.get();d;d=d->next)
    {
        if(!Unclaimed(d)) continue;
        choices.push_back(d);
        labels.append(QStringLiteral("%1. %2 | %3:%4 | page %5 usage %6 IF %7")
                .arg(static_cast<qulonglong>(choices.size())).arg(QString::fromWCharArray(d->product_string))
                .arg(d->vendor_id,4,16,QChar('0')).arg(d->product_id,4,16,QChar('0'))
                .arg(d->usage_page,4,16,QChar('0')).arg(d->usage,4,16,QChar('0')).arg(d->interface_number));
    }
    if(choices.empty())
    { QMessageBox::information(parent,"Universal RGB","No unclaimed vendor-defined USB HID interfaces."); return; }
    bool ok=false;
    const QString selected=QInputDialog::getItem(parent,"Universal RGB protocol learner",
        "Select the exact external RGB interface. Do not select internal laptop controllers.",labels,0,false,&ok);
    if(!ok) return;
    const int index=labels.indexOf(selected);
    if(index<0) return;
    auto* info=choices[static_cast<std::size_t>(index)];
    const Bytes descriptor=ReadDescriptor(info);
    OutputReports shapes;
    if(!ParseOutputReports(descriptor,shapes) || shapes.empty())
    {
        QMessageBox::information(parent,"Universal RGB",
            "No supported HID Output report layout. Feature reports and proprietary handshakes are not tested.");
        return;
    }
    Json template_json={{"device",Identity(info)},{"descriptor_sha256",Hash(descriptor)},{"samples",Json::array()}};
    // Metadata is copied only on explicit request; the identity excludes serial/path.
    QMessageBox intro(QMessageBox::Information,"Universal RGB protocol learner",
        "The output report layout has been read. HID descriptors do not reveal proprietary command meaning.\n"
        "Learn live USB color updates from the vendor app using USBPcap, or import labeled reports. "
        "Six or more distinct color samples are needed. No commands will be sent during analysis.",
        QMessageBox::NoButton,parent);
    auto* metadata=intro.addButton("Copy capture metadata",QMessageBox::ActionRole);
    auto* live=intro.addButton("Learn from live USB",QMessageBox::AcceptRole);
    auto* import=intro.addButton("Import capture JSON",QMessageBox::ActionRole);
    intro.addButton(QMessageBox::Cancel);
    intro.exec();
    if(intro.clickedButton()==metadata)
    {
        QApplication::clipboard()->setText(QString::fromStdString(template_json.dump(2)));
        return;
    }
    Json capture=template_json;
    if(intro.clickedButton()==live)
    {
        // Fail closed on shared TLCs: capture must not retain keyboard input.
        for(auto* other=devices.get();other;other=other->next)
            if(other!=info && other->vendor_id==info->vendor_id && other->product_id==info->product_id
                && other->interface_number==info->interface_number)
            {QMessageBox::warning(parent,"Universal RGB","Ambiguous shared HID interface. Live capture refused.");return;}
        std::vector<SequenceSample> samples;
        if(!CaptureColorSequence(parent,info,shapes,samples))return;
        for(const auto& sample:samples)
        {
            Json ex=Json::array();
            for(const auto& frame:sample.exchanges)
                ex.push_back({{"out",Hex(frame.output).toStdString()},{"ack",Hex(frame.response).toStdString()}});
            capture["samples"].push_back({{"rgb",sample.rgb},{"exchanges",ex}});
        }
    }
    else if(intro.clickedButton()==import)
    {
        const QString path=QFileDialog::getOpenFileName(parent,"Import labeled RGB output reports",QString(),"JSON (*.json)");
        if(path.isEmpty())return;
        QFile file(path);
        if(!file.open(QIODevice::ReadOnly)||file.size()>1024*1024)
        {QMessageBox::warning(parent,"Universal RGB","Cannot read capture or file too large.");return;}
        const auto raw=file.readAll();
        capture=Json::parse(raw.constData(),raw.constData()+raw.size(),nullptr,false);
    }
    else return;
    LearnedSequence learned;
    std::string error;
    if(!ValidateCapture(capture,info,descriptor,learned,error))
    { QMessageBox::warning(parent,"Universal RGB",QString::fromStdString(error)); return; }
    // A passing statistical test is NOT proof of hardware safety. No automatic
    // activation of imported files. The operator must independently verify the
    // exact operation was a volatile color update, never configuration/firmware.
    if(QMessageBox::question(parent,"Approve local RGB profile?",
        "The ordered RGB sequence reproduced all samples including two held-out colors.\n\n"
        "This does NOT prove the command is safe or volatile. Only approve if you have independently "
        "verified the capture consists exclusively of live, non-persistent RGB output reports for "
        "this exact device. Never approve unknown or downloaded captures. Approval allows OpenRGB "
        "to send this report during normal RGB updates. Continue?",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
    Json profiles=ReadProfiles();
    if(!profiles.is_array()) { QMessageBox::warning(parent,"Universal RGB","Existing local profile file is invalid; not overwritten."); return; }
    for(auto it=profiles.begin();it!=profiles.end();)
    {
        if(it->is_object() && it->contains("binding") && (*it)["binding"]==LocalBinding(info)
           && it->contains("capture") && (*it)["capture"].is_object()
           && (*it)["capture"].contains("device") && (*it)["capture"]["device"]==Identity(info))
            it=profiles.erase(it);
        else ++it;
    }
    if(profiles.size()>=32) { QMessageBox::warning(parent,"Universal RGB","Local profile limit reached."); return; }
    profiles.push_back({{"binding",LocalBinding(info)},{"enabled",true},{"capture",capture}});
    if(!SaveProfiles(profiles)) { QMessageBox::warning(parent,"Universal RGB","Could not save local profile."); return; }
    QMessageBox::information(parent,"Universal RGB","Local profile saved. Close the vendor app, then use Rescan Devices. "
        "This is a single-color experimental profile; hardware has not been verified by the analyzer.");
}
}
#else
namespace UniversalRGB
{
std::string DescribeOutputReports(const hid_device_info*) { return {}; }
RGBController* TryLearnedController(const hid_device_info*) { return nullptr; }
void OpenLearningDialog(QWidget* parent)
{
    QMessageBox::information(parent,"Universal RGB","The experimental report learner is Windows-only.");
}
}
#endif
