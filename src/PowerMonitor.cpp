#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "PowerMonitor.h"

#include <algorithm>
#include <array>
#include <iomanip>
#include <initializer_list>
#include <sstream>
#include <utility>
#include <msclr/marshal_cppstd.h>

using msclr::interop::marshal_as;

namespace
{
    std::wstring ReadIniString(const std::wstring& path, const std::wstring& section, const std::wstring& key)
    {
        std::vector<wchar_t> buffer(512);
        while (true)
        {
            DWORD count = GetPrivateProfileStringW(section.c_str(), key.c_str(), L"", buffer.data(),
                                                    static_cast<DWORD>(buffer.size()), path.c_str());
            if (count < buffer.size() - 1)
                return std::wstring(buffer.data(), count);
            buffer.resize(buffer.size() * 2);
        }
    }

    std::wstring UnitForType(int sensorType)
    {
        switch (static_cast<SensorType>(sensorType))
        {
        case SensorType::Voltage: return L"V";
        case SensorType::Current: return L"A";
        case SensorType::Power: return L"W";
        case SensorType::Clock: return L"MHz";
        case SensorType::Temperature: return L"C";
        case SensorType::Load: return L"%";
        case SensorType::Frequency: return L"Hz";
        case SensorType::Fan: return L"RPM";
        case SensorType::Flow: return L"L/h";
        case SensorType::Control: return L"%";
        case SensorType::Level: return L"%";
        case SensorType::Data: return L"GB";
        case SensorType::SmallData: return L"MB";
        case SensorType::Throughput: return L"KB/s";
        case SensorType::Energy: return L"mWh";
        case SensorType::Noise: return L"dBA";
        case SensorType::Conductivity: return L"uS/cm";
        case SensorType::Humidity: return L"%";
        default: return L"";
        }
    }

    std::wstring FormatValue(float value, int sensorType)
    {
        const std::wstring unit = UnitForType(sensorType);
        std::wostringstream stream;
        stream << std::fixed << std::setprecision(1) << value;
        if (!unit.empty())
            stream << L' ' << unit;
        return stream.str();
    }

    std::wstring SampleValue(int sensorType)
    {
        const std::wstring unit = UnitForType(sensorType);
        return unit.empty() ? L"000.0" : L"000.0 " + unit;
    }

    bool EqualsAny(String^ value, const std::initializer_list<const wchar_t*>& candidates)
    {
        for (const wchar_t* candidate : candidates)
        {
            if (String::Equals(value, gcnew String(candidate), StringComparison::OrdinalIgnoreCase))
                return true;
        }
        return false;
    }
}

PowerMonitorPlugin* PowerMonitorPlugin::instance_{};

void PowerUpdateVisitor::VisitComputer(IComputer^ computer)
{
    computer->Traverse(this);
}

void PowerUpdateVisitor::VisitHardware(IHardware^ hardware)
{
    hardware->Update();
    for each (IHardware ^ subHardware in hardware->SubHardware)
        subHardware->Accept(this);
}

PowerMonitorItem::PowerMonitorItem(std::wstring identifier, std::wstring displayName, std::wstring label, int sensorType)
    : identifier_(std::move(identifier)),
      itemId_(L"tm_power_" + identifier_),
      displayName_(std::move(displayName)),
      label_(std::move(label)),
      sampleText_(SampleValue(sensorType)),
      sensorType_(sensorType)
{
}

const wchar_t* PowerMonitorItem::GetItemName() const
{
    return displayName_.c_str();
}

const wchar_t* PowerMonitorItem::GetItemId() const
{
    return itemId_.c_str();
}

const wchar_t* PowerMonitorItem::GetItemLableText() const
{
    return label_.c_str();
}

const wchar_t* PowerMonitorItem::GetItemValueText() const
{
    std::lock_guard lock(valueMutex_);
    return valueText_.c_str();
}

const wchar_t* PowerMonitorItem::GetItemValueSampleText() const
{
    return sampleText_.c_str();
}

int PowerMonitorItem::IsDrawResourceUsageGraph() const
{
    return static_cast<SensorType>(sensorType_) == SensorType::Load;
}

float PowerMonitorItem::GetResourceUsageGraphValue() const
{
    std::lock_guard lock(valueMutex_);
    return graphValue_;
}

void PowerMonitorItem::Update(ISensor^ sensor)
{
    std::lock_guard lock(valueMutex_);
    if (sensor == nullptr || !sensor->Value.HasValue)
    {
        valueText_ = L"--";
        graphValue_ = 0.0f;
        return;
    }

    const float value = sensor->Value.Value;
    valueText_ = FormatValue(value, sensorType_);
    graphValue_ = static_cast<SensorType>(sensorType_) == SensorType::Load
        ? std::clamp(value / 100.0f, 0.0f, 1.0f)
        : 0.0f;
}

PowerSensorTreeForm::PowerSensorTreeForm(PowerMonitorPlugin* owner)
    : owner_(owner)
{
    Text = L"TrafficMonitor Power Monitor";
    StartPosition = FormStartPosition::CenterParent;
    MinimumSize = Drawing::Size(640, 420);
    Size = Drawing::Size(900, 640);

    tree_ = gcnew TreeView();
    tree_->Dock = DockStyle::Fill;
    tree_->HideSelection = false;
    tree_->ShowNodeToolTips = true;
    tree_->NodeMouseDoubleClick += gcnew TreeNodeMouseClickEventHandler(this, &PowerSensorTreeForm::OnNodeDoubleClick);

    contextMenu_ = gcnew System::Windows::Forms::ContextMenuStrip();
    ToolStripMenuItem^ addItem = gcnew ToolStripMenuItem(L"Add to TrafficMonitor");
    addItem->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnAddClick);
    ToolStripMenuItem^ removeItem = gcnew ToolStripMenuItem(L"Remove from TrafficMonitor");
    removeItem->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnRemoveClick);
    contextMenu_->Items->Add(addItem);
    contextMenu_->Items->Add(removeItem);
    tree_->ContextMenuStrip = contextMenu_;

    status_ = gcnew Label();
    status_->AutoSize = true;
    status_->Anchor = AnchorStyles::Left | AnchorStyles::Top;
    status_->Location = Drawing::Point(12, 12);

    closeButton_ = gcnew Button();
    closeButton_->Text = L"Close";
    closeButton_->AutoSize = true;
    closeButton_->Anchor = AnchorStyles::Right | AnchorStyles::Top;
    closeButton_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnCloseClick);

    FlowLayoutPanel^ footer = gcnew FlowLayoutPanel();
    footer->Dock = DockStyle::Bottom;
    footer->Height = 48;
    footer->Padding = System::Windows::Forms::Padding(8);
    footer->FlowDirection = FlowDirection::RightToLeft;
    footer->Controls->Add(closeButton_);
    footer->Controls->Add(status_);

    Controls->Add(tree_);
    Controls->Add(footer);
    BuildTree();
}

void PowerSensorTreeForm::BuildTree()
{
    tree_->BeginUpdate();
    tree_->Nodes->Clear();
    Computer^ computer = owner_->GetComputer();
    if (computer != nullptr)
    {
        for each (IHardware ^ hardware in computer->Hardware)
            AddHardwareNode(tree_->Nodes, hardware);
    }
    tree_->EndUpdate();
    status_->Text = String::Format(L"Selected readings: {0}. Double-click a sensor to add it.", owner_->ItemCount());
}

void PowerSensorTreeForm::AddHardwareNode(TreeNodeCollection^ nodes, IHardware^ hardware)
{
    TreeNode^ hardwareNode = nodes->Add(hardware->Name);
    hardwareNode->ToolTipText = hardware->Identifier->ToString();

    Dictionary<String^, TreeNode^>^ groups = gcnew Dictionary<String^, TreeNode^>();
    for each (ISensor ^ sensor in hardware->Sensors)
    {
        String^ category = owner_->IsPowerLike(sensor) ? L"Power" : sensor->SensorType.ToString();
        TreeNode^ categoryNode{};
        if (!groups->TryGetValue(category, categoryNode))
        {
            categoryNode = hardwareNode->Nodes->Add(category);
            groups->Add(category, categoryNode);
        }

        TreeNode^ sensorNode = categoryNode->Nodes->Add(SensorText(sensor));
        sensorNode->Tag = sensor;
        sensorNode->ToolTipText = owner_->SensorDisplayName(sensor);
        if (owner_->ContainsSensor(sensor))
            sensorNode->NodeFont = gcnew Drawing::Font(tree_->Font, Drawing::FontStyle::Bold);
    }

    for each (IHardware ^ subHardware in hardware->SubHardware)
        AddHardwareNode(hardwareNode->Nodes, subHardware);
}

void PowerSensorTreeForm::AddSelectedSensor()
{
    if (tree_->SelectedNode == nullptr)
        return;

    ISensor^ sensor = dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    if (sensor == nullptr)
        return;

    if (owner_->AddSensor(sensor))
    {
        changed_ = true;
        tree_->SelectedNode->NodeFont = gcnew Drawing::Font(tree_->Font, Drawing::FontStyle::Bold);
        status_->Text = String::Format(L"Added {0}. Selected readings: {1}. Restart TrafficMonitor to apply.",
                                       sensor->Name, owner_->ItemCount());
    }
    else
    {
        status_->Text = String::Format(L"{0} is already selected.", sensor->Name);
    }
}

void PowerSensorTreeForm::RemoveSelectedSensor()
{
    if (tree_->SelectedNode == nullptr)
        return;

    ISensor^ sensor = dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    if (sensor == nullptr)
        return;

    if (owner_->RemoveSensor(sensor))
    {
        changed_ = true;
        tree_->SelectedNode->NodeFont = tree_->Font;
        status_->Text = String::Format(L"Removed {0}. Selected readings: {1}. Restart TrafficMonitor to apply.",
                                       sensor->Name, owner_->ItemCount());
    }
    else
    {
        status_->Text = String::Format(L"{0} is not selected.", sensor->Name);
    }
}

void PowerSensorTreeForm::OnNodeDoubleClick(Object^, TreeNodeMouseClickEventArgs^)
{
    if (tree_->SelectedNode == nullptr)
        return;
    ISensor^ sensor = dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    if (owner_->ContainsSensor(sensor))
        RemoveSelectedSensor();
    else
        AddSelectedSensor();
}

void PowerSensorTreeForm::OnAddClick(Object^, EventArgs^)
{
    AddSelectedSensor();
}

void PowerSensorTreeForm::OnRemoveClick(Object^, EventArgs^)
{
    RemoveSelectedSensor();
}

void PowerSensorTreeForm::OnCloseClick(Object^, EventArgs^)
{
    Close();
}

String^ PowerSensorTreeForm::SensorText(ISensor^ sensor)
{
    String^ value = sensor->Value.HasValue ? sensor->Value.Value.ToString(L"F1") : L"--";
    return String::Format(L"{0}    {1}", sensor->Name, value);
}

PowerMonitorPlugin& PowerMonitorPlugin::Instance()
{
    if (instance_ == nullptr)
        instance_ = new PowerMonitorPlugin();
    return *instance_;
}

PowerMonitorPlugin::PowerMonitorPlugin() = default;

IPluginItem* PowerMonitorPlugin::GetItem(int index)
{
    std::lock_guard lock(itemsMutex_);
    if (index < 0 || index >= static_cast<int>(items_.size()))
        return nullptr;
    return items_[index].get();
}

void PowerMonitorPlugin::DataRequired()
{
    PowerRuntime^ runtime = PowerRuntime::Instance();
    if (runtime->computer == nullptr)
        return;

    try
    {
        runtime->computer->Accept(runtime->updateVisitor);
        std::lock_guard lock(itemsMutex_);
        for (const auto& item : items_)
            item->Update(FindSensor(item->Identifier()));
    }
    catch (Exception^)
    {
    }
}

ITMPlugin::OptionReturn PowerMonitorPlugin::ShowOptionsDialog(void*)
{
    EnsureInitialized();
    if (PowerRuntime::Instance()->computer == nullptr)
        return OR_OPTION_UNCHANGED;

    PowerSensorTreeForm^ form = gcnew PowerSensorTreeForm(this);
    form->ShowDialog();
    return form->WasChanged() ? OR_OPTION_CHANGED : OR_OPTION_UNCHANGED;
}

const wchar_t* PowerMonitorPlugin::GetInfo(PluginInfoIndex index)
{
    switch (index)
    {
    case TMI_NAME: return L"Power Monitor";
    case TMI_DESCRIPTION: return L"Displays power readings and any LibreHardwareMonitor sensor.";
    case TMI_AUTHOR: return L"xyqyear";
    case TMI_COPYRIGHT: return L"Copyright (c) 2026 xyqyear";
    case TMI_VERSION: return L"1.0.0";
    case TMI_URL: return L"https://github.com/xyqyear/TrafficMonitorPowerMonitor";
    default: return L"";
    }
}

const wchar_t* PowerMonitorPlugin::GetTooltipInfo()
{
    static std::wstring tooltip;
    std::lock_guard lock(itemsMutex_);
    tooltip = L"Power Monitor: " + std::to_wstring(items_.size()) + L" selected reading";
    if (items_.size() != 1)
        tooltip += L"s";
    return tooltip.c_str();
}

const wchar_t* PowerMonitorPlugin::GetCommandName(int commandIndex)
{
    return commandIndex == 0 ? L"Open sensor tree" : nullptr;
}

void PowerMonitorPlugin::OnPluginCommand(int commandIndex, void*, void*)
{
    if (commandIndex == 0)
        ShowOptionsDialog(nullptr);
}

void PowerMonitorPlugin::OnExtenedInfo(ExtendedInfoIndex index, const wchar_t* data)
{
    if (index != EI_CONFIG_DIR || data == nullptr)
        return;

    configPath_ = data;
    if (!configPath_.empty() && configPath_.back() != L'\\')
        configPath_ += L'\\';
    configPath_ += L"PowerMonitor.ini";
    EnsureInitialized();
    LoadConfig();
}

void PowerMonitorPlugin::EnsureInitialized()
{
    PowerRuntime^ runtime = PowerRuntime::Instance();
    if (runtime->computer != nullptr)
        return;

    try
    {
        runtime->updateVisitor = gcnew PowerUpdateVisitor();
        runtime->computer = gcnew Computer();
        runtime->computer->IsCpuEnabled = true;
        runtime->computer->IsGpuEnabled = true;
        runtime->computer->IsMemoryEnabled = true;
        runtime->computer->IsMotherboardEnabled = true;
        runtime->computer->IsControllerEnabled = true;
        runtime->computer->IsNetworkEnabled = true;
        runtime->computer->IsStorageEnabled = true;
        runtime->computer->IsPsuEnabled = true;
        runtime->computer->IsPowerMonitorEnabled = true;
        runtime->computer->IsBatteryEnabled = true;
        runtime->computer->Open();
        runtime->computer->Accept(runtime->updateVisitor);
    }
    catch (Exception^)
    {
        runtime->computer = nullptr;
        runtime->updateVisitor = nullptr;
    }
}

void PowerMonitorPlugin::LoadConfig()
{
    if (configLoaded_ || PowerRuntime::Instance()->computer == nullptr)
        return;
    configLoaded_ = true;

    const bool exists = GetFileAttributesW(configPath_.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (exists)
    {
        const int count = GetPrivateProfileIntW(L"config", L"item_count", 0, configPath_.c_str());
        std::lock_guard lock(itemsMutex_);
        for (int index = 0; index < count; ++index)
        {
            const std::wstring section = L"item" + std::to_wstring(index);
            const std::wstring identifier = ReadIniString(configPath_, section, L"identifier");
            if (identifier.empty())
                continue;
            ISensor^ sensor = FindSensor(identifier);
            if (sensor != nullptr)
                AddSensorLocked(sensor);
        }
    }

    if (!exists)
    {
        AddAutomaticDefaults();
        SaveConfig();
    }
}

void PowerMonitorPlugin::SaveConfig() const
{
    if (configPath_.empty())
        return;

    WritePrivateProfileStringW(L"config", nullptr, nullptr, configPath_.c_str());
    std::lock_guard lock(itemsMutex_);
    WritePrivateProfileStringW(L"config", L"item_count", std::to_wstring(items_.size()).c_str(), configPath_.c_str());
    for (size_t index = 0; index < items_.size(); ++index)
    {
        const std::wstring section = L"item" + std::to_wstring(index);
        WritePrivateProfileStringW(section.c_str(), L"identifier", items_[index]->Identifier().c_str(), configPath_.c_str());
    }
}

void PowerMonitorPlugin::AddAutomaticDefaults()
{
    Computer^ computer = PowerRuntime::Instance()->computer;
    if (computer == nullptr)
        return;

    std::lock_guard lock(itemsMutex_);
    for each (IHardware ^ hardware in computer->Hardware)
    {
        ISensor^ selected{};
        if (hardware->HardwareType == HardwareType::Cpu)
        {
            for each (ISensor ^ sensor in hardware->Sensors)
            {
                if (sensor->SensorType == SensorType::Power &&
                    EqualsAny(sensor->Name, {L"CPU Package", L"Package"}))
                {
                    selected = sensor;
                    break;
                }
            }
        }
        else if (IsHardwareGroup(hardware, HardwareType::GpuNvidia))
        {
            const std::array<const wchar_t*, 3> preference{L"GPU Board Power", L"GPU Package", L"GPU Power"};
            for (const wchar_t* name : preference)
            {
                for each (ISensor ^ sensor in hardware->Sensors)
                {
                    if (IsPowerLike(sensor) && String::Equals(sensor->Name, gcnew String(name), StringComparison::OrdinalIgnoreCase))
                    {
                        selected = sensor;
                        break;
                    }
                }
                if (selected != nullptr)
                    break;
            }
        }
        else if (IsHardwareGroup(hardware, HardwareType::GpuAmd))
        {
            const std::array<const wchar_t*, 2> preference{L"GPU Package", L"GPU PPT"};
            for (const wchar_t* name : preference)
            {
                for each (ISensor ^ sensor in hardware->Sensors)
                {
                    if (sensor->SensorType == SensorType::Power && String::Equals(sensor->Name, gcnew String(name), StringComparison::OrdinalIgnoreCase))
                    {
                        selected = sensor;
                        break;
                    }
                }
                if (selected != nullptr)
                    break;
            }
        }
        else if (IsHardwareGroup(hardware, HardwareType::GpuIntel))
        {
            const std::array<const wchar_t*, 3> preference{L"GPU Total", L"GPU Package", L"GPU Power"};
            for (const wchar_t* name : preference)
            {
                for each (ISensor ^ sensor in hardware->Sensors)
                {
                    if (sensor->SensorType == SensorType::Power && String::Equals(sensor->Name, gcnew String(name), StringComparison::OrdinalIgnoreCase))
                    {
                        selected = sensor;
                        break;
                    }
                }
                if (selected != nullptr)
                    break;
            }
        }

        if (selected != nullptr)
            AddSensorLocked(selected);
    }
}

bool PowerMonitorPlugin::AddSensor(ISensor^ sensor)
{
    if (sensor == nullptr)
        return false;

    bool added{};
    {
        std::lock_guard lock(itemsMutex_);
        const size_t previousSize = items_.size();
        AddSensorLocked(sensor);
        added = items_.size() != previousSize;
    }

    if (added)
        SaveConfig();
    return added;
}

bool PowerMonitorPlugin::RemoveSensor(ISensor^ sensor)
{
    if (sensor == nullptr)
        return false;

    bool removed{};
    const std::wstring identifier = SensorIdentifier(sensor);
    {
        std::lock_guard lock(itemsMutex_);
        const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& candidate)
        {
            return candidate->Identifier() == identifier;
        });
        if (item != items_.end())
        {
            (*item)->Update(nullptr);
            retiredItems_.push_back(std::move(*item));
            items_.erase(item);
            removed = true;
        }
    }

    if (removed)
        SaveConfig();
    return removed;
}

void PowerMonitorPlugin::AddSensorLocked(ISensor^ sensor)
{
    const std::wstring identifier = SensorIdentifier(sensor);
    const auto existing = std::find_if(items_.begin(), items_.end(), [&](const auto& item)
    {
        return item->Identifier() == identifier;
    });
    if (existing != items_.end())
        return;

    const std::wstring displayName = HardwareSensorName(sensor);
    const std::wstring label = ToStdString(sensor->Name);
    items_.push_back(std::make_unique<PowerMonitorItem>(identifier, displayName, label, DisplaySensorType(sensor)));
}

bool PowerMonitorPlugin::ContainsSensor(ISensor^ sensor) const
{
    if (sensor == nullptr)
        return false;
    const std::wstring identifier = SensorIdentifier(sensor);
    std::lock_guard lock(itemsMutex_);
    return std::any_of(items_.begin(), items_.end(), [&](const auto& item)
    {
        return item->Identifier() == identifier;
    });
}

int PowerMonitorPlugin::ItemCount() const
{
    std::lock_guard lock(itemsMutex_);
    return static_cast<int>(items_.size());
}

String^ PowerMonitorPlugin::SensorDisplayName(ISensor^ sensor) const
{
    return sensor == nullptr ? L"" : ToManagedString(HardwareSensorName(sensor));
}

String^ PowerMonitorPlugin::SensorValueText(ISensor^ sensor) const
{
    if (sensor == nullptr || !sensor->Value.HasValue)
        return L"--";
    return ToManagedString(FormatValue(sensor->Value.Value, DisplaySensorType(sensor)));
}

bool PowerMonitorPlugin::IsPowerLike(ISensor^ sensor) const
{
    if (sensor == nullptr)
        return false;
    if (sensor->SensorType == SensorType::Power)
        return true;

    HardwareType hardwareType = sensor->Hardware->HardwareType;
    if (hardwareType != HardwareType::GpuNvidia || sensor->SensorType != SensorType::Load)
        return false;

    return EqualsAny(sensor->Name, {L"GPU Power", L"GPU Board Power"});
}

int PowerMonitorPlugin::DisplaySensorType(ISensor^ sensor) const
{
    return static_cast<int>(IsPowerLike(sensor) ? SensorType::Power : sensor->SensorType);
}

ISensor^ PowerMonitorPlugin::FindSensor(const std::wstring& identifier) const
{
    Computer^ computer = PowerRuntime::Instance()->computer;
    if (computer == nullptr)
        return nullptr;
    for each (IHardware ^ hardware in computer->Hardware)
    {
        ISensor^ sensor = FindSensorInHardware(hardware, identifier);
        if (sensor != nullptr)
            return sensor;
    }
    return nullptr;
}

ISensor^ PowerMonitorPlugin::FindSensorInHardware(IHardware^ hardware, const std::wstring& identifier)
{
    for each (ISensor ^ sensor in hardware->Sensors)
    {
        if (SensorIdentifier(sensor) == identifier)
            return sensor;
    }
    for each (IHardware ^ subHardware in hardware->SubHardware)
    {
        ISensor^ sensor = FindSensorInHardware(subHardware, identifier);
        if (sensor != nullptr)
            return sensor;
    }
    return nullptr;
}

std::wstring PowerMonitorPlugin::SensorIdentifier(ISensor^ sensor)
{
    return sensor == nullptr ? std::wstring() : ToStdString(sensor->Identifier->ToString());
}

std::wstring PowerMonitorPlugin::HardwareSensorName(ISensor^ sensor) const
{
    if (sensor == nullptr)
        return {};
    return ToStdString(sensor->Hardware->Name) + L" / " +
           ToStdString(static_cast<SensorType>(DisplaySensorType(sensor)).ToString()) + L" / " +
           ToStdString(sensor->Name);
}

std::wstring PowerMonitorPlugin::ToStdString(String^ value)
{
    return value == nullptr ? std::wstring() : marshal_as<std::wstring>(value);
}

String^ PowerMonitorPlugin::ToManagedString(const std::wstring& value)
{
    return gcnew String(value.c_str());
}

bool PowerMonitorPlugin::IsHardwareGroup(IHardware^ hardware, HardwareType type)
{
    return hardware != nullptr && hardware->HardwareType == type;
}

extern "C" __declspec(dllexport) ITMPlugin* TMPluginGetInstance()
{
    return &PowerMonitorPlugin::Instance();
}
