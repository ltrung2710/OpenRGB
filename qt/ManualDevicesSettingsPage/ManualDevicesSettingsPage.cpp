/*---------------------------------------------------------*\
| ManualDevicesSettingsPage.cpp                             |
|                                                           |
|   User interface for OpenRGB Manually Added Devices       |
|   settings page                                           |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <thread>
#include "ManualDevicesSettingsPage.h"
#include "ui_ManualDevicesSettingsPage.h"

#include "NanoleafSettingsEntry.h"
#include "ResourceManager.h"
#include "SettingsManager.h"
#include "UniversalRGBLearning.h"

#include <QLineEdit>
#include <QDialog>
#include <QApplication>
#include <QLabel>
#include <QTreeWidget>
#include <QHeaderView>
#include <QTimer>
#include <QMap>
#include <QScrollBar>
#include <QSet>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QClipboard>
#include <QStringList>
#include <memory>
#include <hidapi.h>

namespace
{
const QString discovery_action = QStringLiteral("openrgb.universal.discovery.readonly");
const QString learner_action = QStringLiteral("openrgb.universal.protocol.learner");

QString hidHex(unsigned int value)
{
    return QStringLiteral("%1").arg(value, 4, 16, QChar('0')).toUpper();
}

QString cleanHidText(const wchar_t* value)
{
    return value ? QString::fromWCharArray(value).simplified().left(160) : QString();
}

struct HidModelGroup
{
    QString name;
    QString identity;
    QStringList interfaces;
    QSet<QString> candidates;
    bool registered = false;
    bool standard = false;
    bool vendor_defined = false;
};

QMap<QString, HidModelGroup> scanConnectedHid()
{
    // This inventory never opens devices or sends HID reports. The normal
    // OpenRGB detection/hotplug pipeline remains responsible for control.
    std::unique_ptr<hid_device_info, decltype(&hid_free_enumeration)>
        devices(hid_enumerate(0, 0), &hid_free_enumeration);
    auto* dm = DetectionManager::get();
    const auto registered_paths = dm->GetRegisteredHIDPaths();
    QMap<QString, HidModelGroup> groups;
    for(hid_device_info* d = devices.get(); d; d = d->next)
    {
        QString name = cleanHidText(d->product_string);
        if(name.isEmpty()) name = QObject::tr("Unnamed HID device");
        const QString maker = cleanHidText(d->manufacturer_string);
        if(!maker.isEmpty()) name += QStringLiteral(" / ") + maker;
        const QString identity = QStringLiteral("%1:%2").arg(hidHex(d->vendor_id), hidHex(d->product_id));
        // Model groups, not physical units; identical models may share a row.
        const QString key = identity + QStringLiteral("|") + name
                            + QStringLiteral("|") + QString::number(static_cast<int>(d->bus_type));
        auto& group = groups[key];
        group.name = name;
        group.identity = identity;
        const bool registered = d->path && registered_paths.count(d->path) != 0;
        const bool standard = d->usage_page == 0x59 && d->usage == 0x01;
        group.registered |= registered;
        group.standard |= standard;
        group.vendor_defined |= d->usage_page >= 0xFF00;
        QStringList candidates;
        for(const auto& candidate : dm->GetHIDDetectorCandidates(d))
        {
            const QString label = QString::fromStdString(candidate);
            candidates.append(label);
            group.candidates.insert(label);
        }
        candidates.sort(Qt::CaseInsensitive);
        QString detail = QStringLiteral("Page:%1 Usage:%2 IF:%3").arg(hidHex(d->usage_page), hidHex(d->usage)).arg(d->interface_number);
        if(registered) detail += QObject::tr(" | Active RGB controller");
        if(standard) detail += QObject::tr(" | Standard LampArray");
        if(!candidates.isEmpty()) detail += QObject::tr(" | Detector matches: ") + candidates.join(QStringLiteral(", "));
        // Query Windows metadata only, never open read/write HID handles in inventory.
        if(!registered && candidates.isEmpty() && d->usage_page>=0xFF00)
        {
            const auto layout=UniversalRGB::DescribeOutputReports(d);
            if(!layout.empty()) detail += QStringLiteral(" | ") + QString::fromStdString(layout);
        }
        group.interfaces.append(detail);
    }
    for(auto& group : groups)
    {
        group.interfaces.removeDuplicates();
        group.interfaces.sort(Qt::CaseInsensitive);
    }
    return groups;
}

QString groupStatus(const HidModelGroup& group)
{
    if(group.registered) return QObject::tr("RGB controller registered");
    if(group.standard) return QObject::tr("Standard RGB advertised - not registered");
    if(!group.candidates.isEmpty()) return QObject::tr("Detector match - not registered");
    if(group.vendor_defined) return QObject::tr("Unknown vendor protocol");
    return QObject::tr("RGB capability not established");
}

void showUniversalDiscovery(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("Universal RGB - Connected HID devices"));
    dialog.resize(930, 580);
    auto* layout = new QVBoxLayout(&dialog);
    auto* label = new QLabel(QObject::tr("Live HID inventory (model groups, not physical-unit counts). "
        "Normal OpenRGB detection controls supported devices. Unknown protocols are never guessed."), &dialog);
    label->setWordWrap(true);
    layout->addWidget(label);
    auto* summary = new QLabel(&dialog);
    layout->addWidget(summary);
    auto* tree = new QTreeWidget(&dialog);
    tree->setColumnCount(3);
    tree->setHeaderLabels({QObject::tr("Device / VID:PID"), QObject::tr("RGB status"), QObject::tr("Interfaces")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree->setWordWrap(true);
    layout->addWidget(tree, 1);
    auto* buttons = new QHBoxLayout;
    auto* refresh = new QPushButton(QObject::tr("Refresh scan"), &dialog);
    auto* copy = new QPushButton(QObject::tr("Copy device information"), &dialog);
    auto* close = new QPushButton(QObject::tr("Close"), &dialog);
    buttons->addWidget(refresh);
    buttons->addWidget(copy);
    buttons->addStretch();
    buttons->addWidget(close);
    layout->addLayout(buttons);

    QString report;
    bool initialized = false;
    const auto rescan = [&]()
    {
        const auto groups = scanConnectedHid();
        QStringList rows;
        int registered = 0;
        int interfaces = 0;
        for(auto it = groups.cbegin(); it != groups.cend(); ++it)
        {
            const auto& group = it.value();
            registered += group.registered ? 1 : 0;
            interfaces += group.interfaces.size();
            rows.append(group.name + QStringLiteral(" | ") + group.identity + QStringLiteral(" | ") + groupStatus(group)
                        + QStringLiteral("\n  ") + group.interfaces.join(QStringLiteral("\n  ")));
        }
        const QString heading = QObject::tr("%1 model groups; %2 interface records; %3 groups with a registered HID RGB controller.")
                                .arg(groups.size()).arg(interfaces).arg(registered);
        const QString next_report = heading + QObject::tr("\nInventory only; serial numbers and paths omitted.\n\n") + rows.join(QStringLiteral("\n\n"));
        if(initialized && next_report == report) return;
        initialized = true;
        report = next_report;
        summary->setText(heading);
        QSet<QString> expanded;
        for(int i=0; i<tree->topLevelItemCount(); ++i)
        {
            auto* item = tree->topLevelItem(i);
            if(item->isExpanded()) expanded.insert(item->data(0, Qt::UserRole).toString());
        }
        const int scroll = tree->verticalScrollBar()->value();
        tree->clear();
        for(auto it = groups.cbegin(); it != groups.cend(); ++it)
        {
            const auto& group = it.value();
            auto* item = new QTreeWidgetItem(tree, {group.name + QStringLiteral(" [") + group.identity + QStringLiteral("]"),
                    groupStatus(group), QString::number(group.interfaces.size())});
            item->setData(0, Qt::UserRole, it.key());
            for(const auto& detail : group.interfaces)
            {
                auto* child = new QTreeWidgetItem(item, {detail});
                child->setFirstColumnSpanned(true);
                child->setToolTip(0, detail);
            }
            item->setExpanded(expanded.contains(it.key()));
        }
        tree->verticalScrollBar()->setValue(scroll);
    };
    QObject::connect(refresh, &QPushButton::clicked, &dialog, rescan);
    QObject::connect(copy, &QPushButton::clicked, &dialog, [&](){
        QApplication::clipboard()->setText(report);
    });
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &dialog, rescan);
    rescan();
    timer.start(4000);
    dialog.exec();
    timer.stop();
}
}


static void ManualDevicesPageResourceManagerCallback(void* this_ptr, unsigned int update_reason)
{
    ManualDevicesSettingsPage * this_obj = (ManualDevicesSettingsPage *)this_ptr;

    switch(update_reason)
    {
        case RESOURCEMANAGER_UPDATE_REASON_DETECTION_COMPLETE:
            QMetaObject::invokeMethod(this_obj, "reloadList", Qt::QueuedConnection);
            break;
    }
}

ManualDevicesSettingsPage::ManualDevicesSettingsPage(QWidget *parent) :
    QWidget(parent),
    ui(new Ui::ManualDevicesSettingsPage)
{
    ui->setupUi(this);
    ResourceManager::get()->RegisterResourceManagerCallback(&ManualDevicesPageResourceManagerCallback, this);

    addDeviceMenu = new QMenu(this);
    ui->addDeviceButton->setMenu(addDeviceMenu);
    connect(addDeviceMenu, &QMenu::triggered, this, &ManualDevicesSettingsPage::onAddDeviceItemSelected);

    QMenu* saveButtonMenu = new QMenu(this);
    saveButtonMenu->addAction(ui->ActionSaveAndRescan);
    saveButtonMenu->addAction(ui->ActionSaveNoRescan);
    ui->saveConfigurationButton->setMenu(saveButtonMenu);
    ui->saveConfigurationButton->setDefaultAction(ui->ActionSaveAndRescan);

    reloadList();
}

ManualDevicesSettingsPage::~ManualDevicesSettingsPage()
{
    ResourceManager::get()->UnregisterResourceManagerCallback(&ManualDevicesPageResourceManagerCallback, this);
    clearList();
    delete ui;
}

void ManualDevicesSettingsPage::changeEvent(QEvent *event)
{
    if(event->type() == QEvent::LanguageChange)
    {
        ui->retranslateUi(this);
        reloadMenu();
    }
}

void ManualDevicesSettingsPage::on_removeDeviceButton_clicked()
{
    int cur_row = ui->deviceList->currentRow();

    if(cur_row < 0)
    {
        return;
    }

    QListWidgetItem* item = ui->deviceList->takeItem(cur_row);

    ui->deviceList->removeItemWidget(item);
    delete item;

    BaseManualDeviceEntry* entry = entries[cur_row];
    entries.erase(entries.begin() + cur_row);
    delete entry;

    setUnsavedChanges(true);
}

void ManualDevicesSettingsPage::saveSettings()
{
    SettingsManager* sm = ResourceManager::get()->GetSettingsManager();

    json result;

    /*-----------------------------------------------------------------------------*\
    | First, cache the data that will be stored as JSON                             |
    | We wrap data into arrays by type (except Nanoleaf)                            |
    | Nanoleaf stores it's data as an object with "location" as key for some reason |
    \*-----------------------------------------------------------------------------*/
    for(std::size_t idx = 0; idx < entries.size(); idx++)
    {
        std::string section = entries[idx]->getSettingsSection();
        if(section == "NanoleafDevices")
        {
            NanoleafSettingsEntry* entry = dynamic_cast<NanoleafSettingsEntry*>(entries[idx]);
            result[section]["devices"][entry->getLocation()] = entries[idx]->saveSettings();
        }
        else if(section == "PhilipsHueDevices")
        {
            result[section]["bridges"].push_back(entries[idx]->saveSettings());
        }
        else
        {
            result[section]["devices"].push_back(entries[idx]->saveSettings());
        }
    }

    /*---------------------------------------------------------*\
    | Transfer data from the cached object into config sections |
    | Use ALL possible settings entry names, so that those with |
    | all entries deleted are cleared properly                  |
    \*---------------------------------------------------------*/
    std::vector<ManualDeviceTypeBlock> blocks = ManualDevicesTypeManager::get()->getRegisteredTypes();
    for(std::size_t i = 0; i < blocks.size(); i++)
    {
        sm->SetSettings(blocks[i].settingsSection, result[blocks[i].settingsSection]);
    }
    sm->SaveSettings();

    setUnsavedChanges(false);
}

void ManualDevicesSettingsPage::reloadMenu()
{
    std::vector<std::string> names = ManualDevicesTypeManager::get()->getRegisteredTypeNames();

    addDeviceMenu->clear();
    QAction* discover = addDeviceMenu->addAction(tr("Auto Detect Connected HID Devices..."));
    discover->setData(discovery_action);
    QAction* learner = addDeviceMenu->addAction(tr("Learn RGB Protocol from Capture..."));
    learner->setData(learner_action);
    addDeviceMenu->addSeparator();
    for(std::size_t i = 0; i < names.size(); i++)
    {
        QAction* action = addDeviceMenu->addAction(qApp->translate("ManualDevice", names[i].c_str()));
        action->setData(QString::fromStdString(names[i]));
    }
}

void ManualDevicesSettingsPage::reloadList()
{
    clearList();
    std::vector<ManualDeviceTypeBlock> blocks = ManualDevicesTypeManager::get()->getRegisteredTypes();
    for(std::size_t i = 0; i < blocks.size(); i++)
    {
        addEntries(blocks[i]);
    }
    reloadMenu();

    /*---------------------------------------------------------*\
    | Refresh button state                                      |
    \*---------------------------------------------------------*/
    setUnsavedChanges(false);
    on_deviceList_itemSelectionChanged();
}

void ManualDevicesSettingsPage::onTextEditChanged()
{
    setUnsavedChanges(true);
}

void ManualDevicesSettingsPage::clearList()
{
    std::vector<BaseManualDeviceEntry*> entries_copy;
    entries_copy.swap(entries);
    ui->deviceList->clear();

    for(std::size_t i = 0; i < entries_copy.size(); i++)
    {
        delete entries_copy[i];
    }

    entries_copy.clear();
    setUnsavedChanges(true);
}

void ManualDevicesSettingsPage::setUnsavedChanges(bool v)
{
    unsavedChanges = v;

    if(v)
    {
        ui->saveConfigurationButton->setStyleSheet("font: bold");
    }
    else
    {
        ui->saveConfigurationButton->setStyleSheet("");
    }
}

bool ManualDevicesSettingsPage::checkValidToSave()
{
    for(std::size_t i = 0; i < entries.size(); i++)
    {
        if(!entries[i]->isDataValid())
        {
            return false;
        }
    }

    return true;
}

QListWidgetItem* ManualDevicesSettingsPage::addEntry(BaseManualDeviceEntry* entry)
{
	if(!entry)
	{
        return nullptr;
	}

    /*---------------------------------------------------------*\
    | Find EVERY QLineEdit in the entry and get notified if ANY |
    | text in them changes - for validation                     |
    | Validation mostly affects the "Save" button state         |
    \*---------------------------------------------------------*/
    QList<QLineEdit*> textEditList = entry->findChildren<QLineEdit*>(QString(), Qt::FindChildrenRecursively);
    for(qsizetype i = 0; i < textEditList.size(); i++)
    {
        connect(textEditList[i], &QLineEdit::textChanged, this, &ManualDevicesSettingsPage::onTextEditChanged);
    }

    QListWidgetItem* item = new QListWidgetItem;

    item->setSizeHint(entry->sizeHint());

    ui->deviceList->addItem(item);
    ui->deviceList->setItemWidget(item, entry);
    ui->deviceList->show();

    entries.push_back(entry);

    /*---------------------------------------------------------*\
    | New entries generally indicate unsaved changes            |
    \*---------------------------------------------------------*/
    setUnsavedChanges(true);

    return item;
}

void ManualDevicesSettingsPage::addEntries(const ManualDeviceTypeBlock& block)
{
    /*---------------------------------------------------------*\
    | Spawn list entries for all config entries of one type     |
    \*---------------------------------------------------------*/
    json settings = ResourceManager::get()->GetSettingsManager()->GetSettings(block.settingsSection);
    const char* array_name = "devices";
    if(block.settingsSection == "PhilipsHueDevices")
    {
        array_name = "bridges";
    }

    if(settings.contains(array_name))
    {
        json& array_ref = settings[array_name];

        if(!array_ref.is_array() && !array_ref.is_object())
        {
            return;
        }
        /*-----------------------------------------------------------------*\
        | Nanoleaf stores it's data as objects with location field as "key" |
        | everything else is arrays                                         |
        | For uniformity, use iterators, as if it's always an object        |
        \*-----------------------------------------------------------------*/
        for(json::const_iterator iter = array_ref.begin(); iter != array_ref.end(); ++iter)
        {
            if(!iter.value().empty())
            {
                BaseManualDeviceEntry* entry = block.spawn(iter.value());

                /*---------------------------------------------------*\
                | Note: spawn functions are allowed to return nullptr |
                \*---------------------------------------------------*/
                if(entry)
                {
                    addEntry(entry);
                }
            }
        }
    }
}

void ManualDevicesSettingsPage::onAddDeviceItemSelected(QAction* action)
{
    if(action->data().toString() == learner_action)
    {
        UniversalRGB::OpenLearningDialog(this);
        return;
    }
    if(action->data().toString() == discovery_action)
    {
        showUniversalDiscovery(this);
        return;
    }
    /*---------------------------------------------------------*\
    | Spawn new entry based on name                             |
    \*---------------------------------------------------------*/
    std::string             entryName   = action->data().toString().toStdString();
    BaseManualDeviceEntry*  entry       = ManualDevicesTypeManager::get()->spawnByTypeName(entryName, json());

    /*---------------------------------------------------------*\
    | Note: spawn functions are allowed to return nullptr       |
    \*---------------------------------------------------------*/
    if(entry)
    {
        QListWidgetItem* item = addEntry(entry);

        /*-----------------------------------------------------*\
        | Scroll to the newly added entry (last one in the list |
        \*-----------------------------------------------------*/
        if(item)
        {
            ui->deviceList->scrollToItem(item);
        }
    }
}

void ManualDevicesSettingsPage::on_deviceList_itemSelectionChanged()
{
    /*---------------------------------------------------------*\
    | Enable Remove button if any entry is selected             |
    \*---------------------------------------------------------*/
    int     cur_row     = ui->deviceList->currentRow();
    bool    anySelected = (cur_row >= 0);

    ui->removeDeviceButton->setEnabled(anySelected);
}

void ManualDevicesSettingsPage::on_ActionSaveNoRescan_triggered()
{
    saveSettings();
}

void ManualDevicesSettingsPage::on_ActionSaveAndRescan_triggered()
{
    saveSettings();

    /*-----------------------------------------------------*\
    | Run RescanDevices in an asynchronous thread to avoid  |
    | locking the UI thread                                 |
    \*-----------------------------------------------------*/
    std::thread rescan_thread([](){ResourceManager::get()->RescanDevices();});
    rescan_thread.detach();
}

