// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#ifdef _WIN32
#include "UniversalRGBUsbCapture.h"
#include <hidapi.h>
#include <QDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QElapsedTimer>
namespace UniversalRGB
{
inline QString FindCaptureProgram()
{
    for(const auto& root:QStringList{qEnvironmentVariable("ProgramW6432"),qEnvironmentVariable("ProgramFiles"),qEnvironmentVariable("ProgramFiles(x86)")})
        if(!root.isEmpty())for(const auto& rel:QStringList{"/USBPcap/USBPcapCMD.exe",
              "/Wireshark/extcap/USBPcapCMD.exe","/Wireshark/extcap/wireshark/USBPcapCMD.exe"})
            if(QFileInfo(root+rel).isFile())return root+rel;
    return {};
}
inline QByteArray QueryCapture(const QString& exe,const QStringList& args)
{
    QProcess proc;proc.start(exe,args);
    if(!proc.waitForStarted(2000)||!proc.waitForFinished(2500))
    {proc.kill();proc.waitForFinished(1000);return {};}
    return proc.exitCode()==0?proc.readAllStandardOutput():QByteArray();
}
struct CaptureTarget{QString hub;unsigned address;QString display;};
inline std::vector<CaptureTarget> CaptureTargets(const QString& exe)
{
    std::vector<CaptureTarget> targets;
    QRegularExpression hubs(R"(interface\s+\{value=([^}]+)\})");
    auto it=hubs.globalMatch(QString::fromLocal8Bit(QueryCapture(exe,{"--extcap-interfaces"})));
    unsigned limit=0;
    while(it.hasNext()&&limit++<12)
    {
        const QString hub=it.next().captured(1);
        if(!QRegularExpression(R"(^\\\\\.\\USBPcap[0-9]+$)",QRegularExpression::CaseInsensitiveOption).match(hub).hasMatch())continue;
        QRegularExpression values(R"(value\s+\{arg=[0-9]+\}\{value=([0-9]+)\}\{display=([^}]+)\}\{enabled=true\})");
        auto rows=values.globalMatch(QString::fromLocal8Bit(QueryCapture(exe,{"--extcap-interface",hub,"--extcap-config"})));
        while(rows.hasNext()&&targets.size()<128)
        {
            const auto m=rows.next();unsigned a=m.captured(1).toUInt();
            if(a>0&&a<128)targets.push_back({hub,a,m.captured(2)});
        }
    }
    return targets;
}
inline QString Hex(const Bytes& bytes)
{return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes.data()),static_cast<int>(bytes.size())).toHex());}
inline bool CaptureColorSequence(QWidget* parent,const hid_device_info* info,const OutputReports& shapes,
                                 std::vector<SequenceSample>& samples)
{
    samples.clear();const QString exe=FindCaptureProgram();
    if(exe.isEmpty())
    {QMessageBox::information(parent,"Universal RGB","USBPcap is required. Install the official USBPcap component (https://desowin.org/usbpcap/ or the Wireshark installer), restart Windows, reopen OpenRGB. No driver is installed automatically.");return false;}
    if(QMessageBox::question(parent,"Learn live RGB?",
        "Open the vendor RGB app and select live color mode. Close other RGB apps. Capture only the selected external device and vendor HID interface. Do not press keys, enter passwords, reconnect devices or use Save/firmware during capture. The learner sends no commands. Continue?",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return false;
    const auto targets=CaptureTargets(exe);
    if(targets.empty()){QMessageBox::warning(parent,"Universal RGB","No USBPcap targets found. Check installation and access.");return false;}
    QStringList labels;int suggest=0,matches=0;
    for(const auto& t:targets)
    {
        labels.append(t.hub+" | "+QString::number(t.address)+" | "+t.display);
        if(t.display.contains(QString::fromWCharArray(info->product_string),Qt::CaseInsensitive))
        {suggest=labels.size()-1;++matches;}
    }
    bool ok=false;
    const auto selected=QInputDialog::getItem(parent,"Physical external USB device",
        "Select the exact external device, not a hub or internal keyboard. The USB identity is checked before collecting samples.",
        labels,matches==1?suggest:0,false,&ok);
    const int i=labels.indexOf(selected);if(!ok||i<0)return false;
    const auto& target=targets[static_cast<std::size_t>(i)];
    UsbCaptureParser parser(target.address,info->vendor_id,info->product_id,info->release_number,
        static_cast<unsigned>(info->interface_number),shapes);
    const std::array<Color,6> colors{{{0,0,0},{255,0,0},{0,255,0},{0,0,255},{17,83,149},{201,7,98}}};
    QDialog dialog(parent);dialog.setWindowTitle("Universal RGB - Live USB capture");dialog.resize(560,210);
    auto* layout=new QVBoxLayout(&dialog);
    auto* instruction=new QLabel("Waiting for exact USB identity and interface descriptors...",&dialog);
    instruction->setWordWrap(true);layout->addWidget(instruction);
    auto* swatch=new QLabel(&dialog);swatch->setMinimumHeight(48);layout->addWidget(swatch);
    auto* status=new QLabel("No output commands are sent.",&dialog);status->setWordWrap(true);layout->addWidget(status);
    auto* row=new QHBoxLayout;layout->addLayout(row);
    auto* start=new QPushButton("Start sample",&dialog);row->addWidget(start);start->setEnabled(false);
    auto* finish=new QPushButton("Finish sample",&dialog);row->addWidget(finish);finish->setEnabled(false);
    auto* cancel=new QPushButton("Cancel",&dialog);row->addWidget(cancel);
    QProcess proc;QTimer timer;timer.setInterval(250);QElapsedTimer clock;clock.start();
    bool active=false,ready=false; qint64 started=0; QString failure;
    const auto feed=[&](){const auto data=proc.readAllStandardOutput();
        if(!data.isEmpty())parser.Feed(reinterpret_cast<const std::uint8_t*>(data.constData()),static_cast<std::size_t>(data.size()));};
    const auto showColor=[&]()
    {
        const auto& c=colors[samples.size()];
        const QString col=QStringLiteral("#%1%2%3").arg(unsigned(c[0]),2,16,QChar('0')).arg(unsigned(c[1]),2,16,QChar('0')).arg(unsigned(c[2]),2,16,QChar('0')).toUpper();
        swatch->setStyleSheet("background:"+col+"; border:1px solid gray;");
        instruction->setText(QStringLiteral("Sample %1/6: %2. Start sample, set this exact color ONCE in the vendor app, then Finish sample. Do not save settings.").arg(static_cast<int>(samples.size()+1)).arg(col));
    };
    QObject::connect(&proc,&QProcess::readyReadStandardOutput,&dialog,feed);
    QObject::connect(&proc,&QProcess::readyReadStandardError,&dialog,[&](){proc.readAllStandardError();});
    QObject::connect(&timer,&QTimer::timeout,&dialog,[&]()
    {
        if(parser.Failed()||proc.state()==QProcess::NotRunning||clock.elapsed()>300000)
        {failure="Capture stopped, identity mismatch or invalid stream.";dialog.reject();return;}
        if(!ready&&parser.Ready()){ready=true;showColor();start->setEnabled(true);status->setText("Exact USB identity and interface confirmed.");}
        if(!ready&&clock.elapsed()>15000){failure="Could not verify USB descriptors. No samples retained.";dialog.reject();return;}
        if(active&&clock.elapsed()-started>25000)
        {std::vector<Exchange> discard;parser.End(discard);active=false;start->setEnabled(true);finish->setEnabled(false);status->setText("Sample expired. Retry.");}
    });
    QObject::connect(start,&QPushButton::clicked,&dialog,[&](){feed();if(!parser.Begin())return;
        active=true;started=clock.elapsed();start->setEnabled(false);finish->setEnabled(true);status->setText("Recording one color update.");});
    QObject::connect(finish,&QPushButton::clicked,&dialog,[&]()
    {
        feed();SequenceSample sample;sample.rgb=colors[samples.size()];active=false;finish->setEnabled(false);
        if(!parser.End(sample.exchanges)){start->setEnabled(true);status->setText("No complete supported output sequence. Retry.");return;}
        samples.push_back(std::move(sample));
        if(samples.size()==colors.size()){dialog.accept();return;}
        showColor();start->setEnabled(true);status->setText("Sample captured.");
    });
    QObject::connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    proc.start(exe,{"-d",target.hub,"--devices",QString::number(target.address),"--inject-descriptors","-s","4096","-o","-"});
    if(!proc.waitForStarted(3000)){QMessageBox::warning(parent,"Universal RGB","Could not start USBPcap.");return false;}
    timer.start();const bool accepted=dialog.exec()==QDialog::Accepted;timer.stop();
    proc.kill();proc.waitForFinished(3000);
    if(!accepted){samples.clear();if(!failure.isEmpty())QMessageBox::warning(parent,"Universal RGB",failure);return false;}
    return true;
}
}
#endif
