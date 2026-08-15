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

    std::wstring FormatValue(float value, int sensorType, const std::wstring& unitOverride = {})
    {
        const std::wstring unit = unitOverride.empty() ? UnitForType(sensorType) : unitOverride;
        std::wostringstream stream;
        stream << std::fixed << std::setprecision(1) << value;
        if (!unit.empty())
            stream << L' ' << unit;
        return stream.str();
    }

    std::wstring SampleValue(int sensorType, const std::wstring& unitOverride = {})
    {
        const std::wstring unit = unitOverride.empty() ? UnitForType(sensorType) : unitOverride;
        return unit.empty() ? L"000.0" : L"000.0 " + unit;
    }

    std::wstring LabelText(const std::wstring& label)
    {
        if (!label.empty() && label.back() == L':')
            return label;
        return label + L':';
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

PowerMonitorItem::PowerMonitorItem(std::wstring identifier, std::wstring displayName, std::wstring defaultLabel,
                                   std::wstring defaultUnit, int sensorType)
    : identifier_(std::move(identifier)),
      itemId_(L"tm_power_" + identifier_),
      displayName_(std::move(displayName)),
      defaultLabel_(std::move(defaultLabel)),
      defaultUnit_(std::move(defaultUnit)),
      label_(defaultLabel_),
      unit_(defaultUnit_),
      labelText_(LabelText(label_)),
      sampleText_(SampleValue(sensorType, unit_)),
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
    return labelText_.c_str();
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

void PowerMonitorItem::SetDisplaySettings(std::wstring label, std::wstring unit)
{
    label_ = label.empty() ? defaultLabel_ : std::move(label);
    unit_ = unit.empty() ? defaultUnit_ : std::move(unit);
    labelText_ = LabelText(label_);
    sampleText_ = SampleValue(sensorType_, unit_);
}

void PowerMonitorItem::ResetDisplaySettings()
{
    label_ = defaultLabel_;
    unit_ = defaultUnit_;
    labelText_ = LabelText(label_);
    sampleText_ = SampleValue(sensorType_, unit_);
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
    valueText_ = FormatValue(value, sensorType_, unit_);
    graphValue_ = static_cast<SensorType>(sensorType_) == SensorType::Load
        ? std::clamp(value / 100.0f, 0.0f, 1.0f)
        : 0.0f;
}

PowerSensorTreeForm::PowerSensorTreeForm(PowerMonitorPlugin* owner)
    : owner_(owner)
{
    Text = L"TrafficMonitor Power Monitor";
    StartPosition = FormStartPosition::CenterParent;
    MinimumSize = Drawing::Size(760, 520);
    Size = Drawing::Size(900, 640);

    tree_ = gcnew TreeView();
    tree_->Dock = DockStyle::Fill;
    tree_->HideSelection = false;
    tree_->ShowNodeToolTips = true;
    tree_->MouseDown += gcnew MouseEventHandler(this, &PowerSensorTreeForm::OnTreeMouseDown);
    tree_->NodeMouseDoubleClick += gcnew TreeNodeMouseClickEventHandler(this, &PowerSensorTreeForm::OnNodeDoubleClick);
    tree_->AfterSelect += gcnew TreeViewEventHandler(this, &PowerSensorTreeForm::OnNodeSelect);

    contextMenu_ = gcnew System::Windows::Forms::ContextMenuStrip();
    addMenuItem_ = gcnew ToolStripMenuItem(L"Add to TrafficMonitor");
    addMenuItem_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnAddClick);
    removeMenuItem_ = gcnew ToolStripMenuItem(L"Remove from TrafficMonitor");
    removeMenuItem_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnRemoveClick);
    showInTreeMenuItem_ = gcnew ToolStripMenuItem(L"Show in sensor tree");
    showInTreeMenuItem_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnShowInTreeClick);
    contextMenu_->Items->Add(addMenuItem_);
    contextMenu_->Items->Add(removeMenuItem_);
    contextMenu_->Items->Add(gcnew ToolStripSeparator());
    contextMenu_->Items->Add(showInTreeMenuItem_);
    contextMenu_->Opening += gcnew System::ComponentModel::CancelEventHandler(
        this, &PowerSensorTreeForm::OnContextMenuOpening);
    tree_->ContextMenuStrip = contextMenu_;

    status_ = gcnew Label();
    status_->AutoSize = true;
    status_->Anchor = AnchorStyles::Left | AnchorStyles::Top;
    status_->Location = Drawing::Point(12, 12);

    aliasLabel_ = gcnew Label();
    aliasLabel_->Text = L"Alias";
    aliasLabel_->AutoSize = true;
    aliasLabel_->Anchor = AnchorStyles::Right;

    aliasText_ = gcnew TextBox();
    aliasText_->Dock = DockStyle::Fill;
    aliasText_->MaxLength = 64;
    aliasText_->Enabled = false;

    unitLabel_ = gcnew Label();
    unitLabel_->Text = L"Unit";
    unitLabel_->AutoSize = true;
    unitLabel_->Anchor = AnchorStyles::Right;

    unitText_ = gcnew TextBox();
    unitText_->Dock = DockStyle::Fill;
    unitText_->MaxLength = 16;
    unitText_->Enabled = false;

    applyButton_ = gcnew Button();
    applyButton_->Text = L"Apply";
    applyButton_->AutoSize = true;
    applyButton_->Enabled = false;
    applyButton_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnApplyClick);

    resetButton_ = gcnew Button();
    resetButton_->Text = L"Restore selected";
    resetButton_->AutoSize = true;
    resetButton_->Enabled = false;
    resetButton_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnResetClick);

    resetAllButton_ = gcnew Button();
    resetAllButton_->Text = L"Restore all";
    resetAllButton_->AutoSize = true;
    resetAllButton_->Click += gcnew EventHandler(this, &PowerSensorTreeForm::OnResetAllClick);

    FlowLayoutPanel^ appearanceActions = gcnew FlowLayoutPanel();
    appearanceActions->Dock = DockStyle::Fill;
    appearanceActions->AutoSize = true;
    appearanceActions->FlowDirection = FlowDirection::LeftToRight;
    appearanceActions->Controls->Add(applyButton_);
    appearanceActions->Controls->Add(resetButton_);
    appearanceActions->Controls->Add(resetAllButton_);

    TableLayoutPanel^ appearance = gcnew TableLayoutPanel();
    appearance->Dock = DockStyle::Bottom;
    appearance->Height = 88;
    appearance->Padding = System::Windows::Forms::Padding(8);
    appearance->ColumnCount = 4;
    appearance->RowCount = 2;
    appearance->ColumnStyles->Add(gcnew ColumnStyle(SizeType::AutoSize));
    appearance->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 70));
    appearance->ColumnStyles->Add(gcnew ColumnStyle(SizeType::AutoSize));
    appearance->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 30));
    appearance->RowStyles->Add(gcnew RowStyle(SizeType::Absolute, 30));
    appearance->RowStyles->Add(gcnew RowStyle(SizeType::Absolute, 38));
    appearance->Controls->Add(aliasLabel_, 0, 0);
    appearance->Controls->Add(aliasText_, 1, 0);
    appearance->Controls->Add(unitLabel_, 2, 0);
    appearance->Controls->Add(unitText_, 3, 0);
    appearance->Controls->Add(appearanceActions, 0, 1);
    appearance->SetColumnSpan(appearanceActions, 4);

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
    Controls->Add(appearance);
    Controls->Add(footer);
    BuildTree();
}

void PowerSensorTreeForm::BuildTree()
{
    tree_->BeginUpdate();
    tree_->Nodes->Clear();
    selectedRoot_ = tree_->Nodes->Add(String::Format(L"Selected readings ({0})", owner_->ItemCount()));
    selectedRoot_->NodeFont = gcnew Drawing::Font(tree_->Font, Drawing::FontStyle::Bold);
    allSensorsRoot_ = tree_->Nodes->Add(L"All sensors");
    Computer^ computer = owner_->GetComputer();
    if (computer != nullptr)
    {
        for each (IHardware ^ hardware in computer->Hardware)
        {
            AddSelectedNodes(selectedRoot_->Nodes, hardware);
            AddHardwareNode(allSensorsRoot_->Nodes, hardware);
        }
    }
    selectedRoot_->Expand();
    resetAllButton_->Enabled = owner_->ItemCount() > 0;
    tree_->EndUpdate();
    UpdateEditor(nullptr);
    status_->Text = String::Format(L"Selected readings: {0}", owner_->ItemCount());
}

void PowerSensorTreeForm::AddSelectedNodes(TreeNodeCollection^ nodes, IHardware^ hardware)
{
    for each (ISensor ^ sensor in hardware->Sensors)
    {
        if (!owner_->ContainsSensor(sensor))
            continue;
        TreeNode^ node = nodes->Add(SelectedSensorText(sensor));
        node->Tag = sensor;
        node->ToolTipText = owner_->SensorDisplayName(sensor);
    }

    for each (IHardware ^ subHardware in hardware->SubHardware)
        AddSelectedNodes(nodes, subHardware);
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
        BuildTree();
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
        BuildTree();
        status_->Text = String::Format(L"Removed {0}. Selected readings: {1}. Restart TrafficMonitor to apply.",
                                       sensor->Name, owner_->ItemCount());
    }
    else
    {
        status_->Text = String::Format(L"{0} is not selected.", sensor->Name);
    }
}

void PowerSensorTreeForm::ShowSelectedSensorInTree()
{
    if (tree_->SelectedNode == nullptr || allSensorsRoot_ == nullptr)
        return;

    ISensor^ sensor = dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    TreeNode^ target = FindSensorNode(allSensorsRoot_->Nodes, sensor);
    if (target == nullptr)
        return;

    for (TreeNode^ ancestor = target->Parent; ancestor != nullptr; ancestor = ancestor->Parent)
        ancestor->Expand();
    tree_->SelectedNode = target;
    target->EnsureVisible();
    tree_->Focus();
    status_->Text = String::Format(L"Located {0} in the sensor tree.", sensor->Name);
}

TreeNode^ PowerSensorTreeForm::FindSensorNode(TreeNodeCollection^ nodes, ISensor^ sensor)
{
    if (sensor == nullptr)
        return nullptr;
    for each (TreeNode ^ node in nodes)
    {
        if (Object::ReferenceEquals(node->Tag, sensor))
            return node;
        TreeNode^ match = FindSensorNode(node->Nodes, sensor);
        if (match != nullptr)
            return match;
    }
    return nullptr;
}

void PowerSensorTreeForm::OnTreeMouseDown(Object^, MouseEventArgs^ e)
{
    if (e != nullptr && e->Button == System::Windows::Forms::MouseButtons::Right)
        tree_->SelectedNode = tree_->GetNodeAt(e->Location);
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

void PowerSensorTreeForm::OnNodeSelect(Object^, TreeViewEventArgs^ e)
{
    UpdateEditor(e == nullptr || e->Node == nullptr ? nullptr : dynamic_cast<ISensor^>(e->Node->Tag));
}

void PowerSensorTreeForm::OnContextMenuOpening(Object^, System::ComponentModel::CancelEventArgs^ e)
{
    TreeNode^ node = tree_->SelectedNode;
    ISensor^ sensor = node == nullptr ? nullptr : dynamic_cast<ISensor^>(node->Tag);
    if (sensor == nullptr)
    {
        e->Cancel = true;
        return;
    }

    const bool selected = owner_->ContainsSensor(sensor);
    addMenuItem_->Enabled = !selected;
    removeMenuItem_->Enabled = selected;
    showInTreeMenuItem_->Enabled = node->Parent == selectedRoot_;
}

void PowerSensorTreeForm::OnAddClick(Object^, EventArgs^)
{
    AddSelectedSensor();
}

void PowerSensorTreeForm::OnRemoveClick(Object^, EventArgs^)
{
    RemoveSelectedSensor();
}

void PowerSensorTreeForm::OnShowInTreeClick(Object^, EventArgs^)
{
    ShowSelectedSensorInTree();
}

void PowerSensorTreeForm::OnApplyClick(Object^, EventArgs^)
{
    if (tree_->SelectedNode == nullptr)
        return;
    ISensor^ sensor = dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    if (!owner_->SetSensorDisplaySettings(sensor, aliasText_->Text, unitText_->Text))
        return;

    changed_ = true;
    UpdateSelectedNodeText(sensor);
    UpdateEditor(sensor);
    status_->Text = String::Format(L"Updated {0}. Restart TrafficMonitor to apply.", sensor->Name);
}

void PowerSensorTreeForm::OnResetClick(Object^, EventArgs^)
{
    if (tree_->SelectedNode == nullptr)
        return;
    ISensor^ sensor = dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    if (!owner_->ResetSensorDisplaySettings(sensor))
        return;

    changed_ = true;
    UpdateSelectedNodeText(sensor);
    UpdateEditor(sensor);
    status_->Text = String::Format(L"Restored defaults for {0}. Restart TrafficMonitor to apply.", sensor->Name);
}

void PowerSensorTreeForm::OnResetAllClick(Object^, EventArgs^)
{
    if (MessageBox::Show(L"Restore the default aliases and units for all selected readings?",
                         L"TrafficMonitor Power Monitor", MessageBoxButtons::YesNo,
                         MessageBoxIcon::Question) != System::Windows::Forms::DialogResult::Yes)
        return;

    owner_->ResetAllSensorDisplaySettings();
    changed_ = true;
    UpdateAllSelectedNodeText();
    ISensor^ sensor = tree_->SelectedNode == nullptr ? nullptr : dynamic_cast<ISensor^>(tree_->SelectedNode->Tag);
    UpdateEditor(sensor);
    status_->Text = L"Restored defaults for all selected readings. Restart TrafficMonitor to apply.";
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

String^ PowerSensorTreeForm::SelectedSensorText(ISensor^ sensor)
{
    return String::Format(L"{0}    {1}    {2}", owner_->SensorLabel(sensor), sensor->Name,
                          owner_->SensorValueText(sensor));
}

void PowerSensorTreeForm::UpdateSelectedNodeText(ISensor^ sensor)
{
    if (selectedRoot_ == nullptr || sensor == nullptr)
        return;
    for each (TreeNode ^ node in selectedRoot_->Nodes)
    {
        if (Object::ReferenceEquals(node->Tag, sensor))
        {
            node->Text = SelectedSensorText(sensor);
            break;
        }
    }
}

void PowerSensorTreeForm::UpdateAllSelectedNodeText()
{
    if (selectedRoot_ == nullptr)
        return;
    for each (TreeNode ^ node in selectedRoot_->Nodes)
    {
        ISensor^ sensor = dynamic_cast<ISensor^>(node->Tag);
        if (sensor != nullptr)
            node->Text = SelectedSensorText(sensor);
    }
}

void PowerSensorTreeForm::UpdateEditor(ISensor^ sensor)
{
    const bool enabled = sensor != nullptr && owner_->ContainsSensor(sensor);
    aliasText_->Enabled = enabled;
    unitText_->Enabled = enabled;
    applyButton_->Enabled = enabled;
    resetButton_->Enabled = enabled;
    aliasText_->Text = enabled ? owner_->SensorLabel(sensor) : L"";
    unitText_->Text = enabled ? owner_->SensorUnit(sensor) : L"";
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
    case TMI_VERSION: return L"1.1.2";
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
            {
                PowerMonitorItem* item = AddSensorLocked(sensor);
                item->SetDisplaySettings(ReadIniString(configPath_, section, L"label"),
                                         ReadIniString(configPath_, section, L"unit"));
            }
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
        WritePrivateProfileStringW(section.c_str(), L"label", items_[index]->Label().c_str(), configPath_.c_str());
        WritePrivateProfileStringW(section.c_str(), L"unit", items_[index]->Unit().c_str(), configPath_.c_str());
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
            const std::array<const wchar_t*, 3> preference{L"GPU Package", L"GPU Power", L"GPU Board Power"};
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

PowerMonitorItem* PowerMonitorPlugin::AddSensorLocked(ISensor^ sensor)
{
    const std::wstring identifier = SensorIdentifier(sensor);
    PowerMonitorItem* existing = FindItemLocked(identifier);
    if (existing != nullptr)
        return existing;

    const std::wstring displayName = HardwareSensorName(sensor);
    items_.push_back(std::make_unique<PowerMonitorItem>(identifier, displayName, DefaultSensorLabel(sensor),
                                                       DefaultSensorUnit(sensor), DisplaySensorType(sensor)));
    return items_.back().get();
}

PowerMonitorItem* PowerMonitorPlugin::FindItemLocked(const std::wstring& identifier) const
{
    const auto item = std::find_if(items_.begin(), items_.end(), [&](const auto& candidate)
    {
        return candidate->Identifier() == identifier;
    });
    return item == items_.end() ? nullptr : item->get();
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

String^ PowerMonitorPlugin::SensorLabel(ISensor^ sensor) const
{
    if (sensor == nullptr)
        return L"";
    std::lock_guard lock(itemsMutex_);
    PowerMonitorItem* item = FindItemLocked(SensorIdentifier(sensor));
    return item == nullptr ? ToManagedString(DefaultSensorLabel(sensor)) : ToManagedString(item->Label());
}

String^ PowerMonitorPlugin::SensorUnit(ISensor^ sensor) const
{
    if (sensor == nullptr)
        return L"";
    std::lock_guard lock(itemsMutex_);
    PowerMonitorItem* item = FindItemLocked(SensorIdentifier(sensor));
    return item == nullptr ? ToManagedString(DefaultSensorUnit(sensor)) : ToManagedString(item->Unit());
}

String^ PowerMonitorPlugin::SensorValueText(ISensor^ sensor) const
{
    if (sensor == nullptr || !sensor->Value.HasValue)
        return L"--";
    std::lock_guard lock(itemsMutex_);
    PowerMonitorItem* item = FindItemLocked(SensorIdentifier(sensor));
    const std::wstring unit = item == nullptr ? DefaultSensorUnit(sensor) : item->Unit();
    return ToManagedString(FormatValue(sensor->Value.Value, DisplaySensorType(sensor), unit));
}

bool PowerMonitorPlugin::SetSensorDisplaySettings(ISensor^ sensor, String^ label, String^ unit)
{
    if (sensor == nullptr)
        return false;

    const std::wstring normalizedLabel = String::IsNullOrWhiteSpace(label)
        ? std::wstring()
        : ToStdString(label->Trim());
    const std::wstring normalizedUnit = String::IsNullOrWhiteSpace(unit)
        ? std::wstring()
        : ToStdString(unit->Trim());
    {
        std::lock_guard lock(itemsMutex_);
        PowerMonitorItem* item = FindItemLocked(SensorIdentifier(sensor));
        if (item == nullptr)
            return false;
        item->SetDisplaySettings(normalizedLabel, normalizedUnit);
    }
    SaveConfig();
    return true;
}

bool PowerMonitorPlugin::ResetSensorDisplaySettings(ISensor^ sensor)
{
    if (sensor == nullptr)
        return false;
    {
        std::lock_guard lock(itemsMutex_);
        PowerMonitorItem* item = FindItemLocked(SensorIdentifier(sensor));
        if (item == nullptr)
            return false;
        item->ResetDisplaySettings();
    }
    SaveConfig();
    return true;
}

void PowerMonitorPlugin::ResetAllSensorDisplaySettings()
{
    {
        std::lock_guard lock(itemsMutex_);
        for (const auto& item : items_)
            item->ResetDisplaySettings();
    }
    SaveConfig();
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

std::wstring PowerMonitorPlugin::DefaultSensorLabel(ISensor^ sensor) const
{
    if (sensor == nullptr)
        return {};

    HardwareType hardwareType = sensor->Hardware->HardwareType;
    if (hardwareType == HardwareType::Cpu && sensor->SensorType == SensorType::Power &&
        EqualsAny(sensor->Name, {L"CPU Package", L"Package"}))
        return L"CPU";

    const bool gpu = hardwareType == HardwareType::GpuNvidia ||
                     hardwareType == HardwareType::GpuAmd ||
                     hardwareType == HardwareType::GpuIntel;
    if (gpu && IsPowerLike(sensor))
        return L"GPU";

    return ToStdString(sensor->Name);
}

std::wstring PowerMonitorPlugin::DefaultSensorUnit(ISensor^ sensor) const
{
    return sensor == nullptr ? std::wstring() : UnitForType(DisplaySensorType(sensor));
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
