#pragma once

#include "../include/PluginInterface.h"

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#using <System.dll>
#using <System.Drawing.dll>
#using <System.Windows.Forms.dll>
#using "LibreHardwareMonitorLib.dll"

using namespace System;
using namespace System::Collections::Generic;
using namespace System::Windows::Forms;
using namespace LibreHardwareMonitor::Hardware;

class PowerMonitorPlugin;

public ref class PowerUpdateVisitor sealed : IVisitor
{
public:
    virtual void VisitComputer(IComputer^ computer);
    virtual void VisitHardware(IHardware^ hardware);
    virtual void VisitSensor(ISensor^) {}
    virtual void VisitParameter(IParameter^) {}
};

public ref class PowerRuntime sealed
{
public:
    static PowerRuntime^ Instance()
    {
        if (instance_ == nullptr)
            instance_ = gcnew PowerRuntime();
        return instance_;
    }

    Computer^ computer{};
    PowerUpdateVisitor^ updateVisitor{};

private:
    static PowerRuntime^ instance_{};
};

class PowerMonitorItem final : public IPluginItem
{
public:
    PowerMonitorItem(std::wstring identifier, std::wstring displayName, std::wstring defaultLabel,
                     std::wstring defaultUnit, int sensorType);

    const wchar_t* GetItemName() const override;
    const wchar_t* GetItemId() const override;
    const wchar_t* GetItemLableText() const override;
    const wchar_t* GetItemValueText() const override;
    const wchar_t* GetItemValueSampleText() const override;
    int IsDrawResourceUsageGraph() const override;
    float GetResourceUsageGraphValue() const override;

    void Update(ISensor^ sensor);
    void SetDisplaySettings(std::wstring label, std::wstring unit);
    void ResetDisplaySettings();
    const std::wstring& Identifier() const { return identifier_; }
    const std::wstring& Label() const { return label_; }
    const std::wstring& Unit() const { return unit_; }

private:
    std::wstring identifier_;
    std::wstring itemId_;
    std::wstring displayName_;
    std::wstring defaultLabel_;
    std::wstring defaultUnit_;
    std::wstring label_;
    std::wstring unit_;
    std::wstring labelText_;
    std::wstring valueText_{L"--"};
    std::wstring sampleText_{L"000.0 W"};
    int sensorType_{};
    float graphValue_{};
    mutable std::mutex valueMutex_;
};

public ref class PowerSensorTreeForm sealed : Form
{
public:
    explicit PowerSensorTreeForm(PowerMonitorPlugin* owner);
    bool WasChanged() { return changed_; }

private:
    PowerMonitorPlugin* owner_;
    TreeView^ tree_;
    TreeNode^ selectedRoot_;
    TreeNode^ allSensorsRoot_;
    Label^ status_;
    Label^ aliasLabel_;
    Label^ unitLabel_;
    TextBox^ aliasText_;
    TextBox^ unitText_;
    Button^ applyButton_;
    Button^ resetButton_;
    Button^ resetAllButton_;
    Button^ closeButton_;
    System::Windows::Forms::ContextMenuStrip^ contextMenu_;
    ToolStripMenuItem^ addMenuItem_;
    ToolStripMenuItem^ removeMenuItem_;
    ToolStripMenuItem^ showInTreeMenuItem_;
    bool changed_{};

    void BuildTree();
    void AddHardwareNode(TreeNodeCollection^ nodes, IHardware^ hardware);
    void AddSelectedNodes(TreeNodeCollection^ nodes, IHardware^ hardware);
    void UpdateSelectedNodeText(ISensor^ sensor);
    void UpdateAllSelectedNodeText();
    void UpdateEditor(ISensor^ sensor);
    TreeNode^ FindSensorNode(TreeNodeCollection^ nodes, ISensor^ sensor);
    void AddSelectedSensor();
    void RemoveSelectedSensor();
    void ShowSelectedSensorInTree();
    void OnTreeMouseDown(Object^ sender, MouseEventArgs^ e);
    void OnNodeDoubleClick(Object^ sender, TreeNodeMouseClickEventArgs^ e);
    void OnNodeSelect(Object^ sender, TreeViewEventArgs^ e);
    void OnContextMenuOpening(Object^ sender, System::ComponentModel::CancelEventArgs^ e);
    void OnAddClick(Object^ sender, EventArgs^ e);
    void OnRemoveClick(Object^ sender, EventArgs^ e);
    void OnShowInTreeClick(Object^ sender, EventArgs^ e);
    void OnApplyClick(Object^ sender, EventArgs^ e);
    void OnResetClick(Object^ sender, EventArgs^ e);
    void OnResetAllClick(Object^ sender, EventArgs^ e);
    void OnCloseClick(Object^ sender, EventArgs^ e);
    static String^ SensorText(ISensor^ sensor);
    String^ SelectedSensorText(ISensor^ sensor);
};

class PowerMonitorPlugin final : public ITMPlugin
{
public:
    static PowerMonitorPlugin& Instance();

    IPluginItem* GetItem(int index) override;
    void DataRequired() override;
    OptionReturn ShowOptionsDialog(void* hParent) override;
    const wchar_t* GetInfo(PluginInfoIndex index) override;
    const wchar_t* GetTooltipInfo() override;
    int GetCommandCount() override { return 1; }
    const wchar_t* GetCommandName(int commandIndex) override;
    void OnPluginCommand(int commandIndex, void* hWnd, void* para) override;
    void OnInitialize(ITrafficMonitor* app) override { app_ = app; }
    void OnExtenedInfo(ExtendedInfoIndex index, const wchar_t* data) override;

    Computer^ GetComputer() const { return PowerRuntime::Instance()->computer; }
    bool AddSensor(ISensor^ sensor);
    bool RemoveSensor(ISensor^ sensor);
    bool ContainsSensor(ISensor^ sensor) const;
    int ItemCount() const;
    String^ SensorDisplayName(ISensor^ sensor) const;
    String^ SensorLabel(ISensor^ sensor) const;
    String^ SensorUnit(ISensor^ sensor) const;
    String^ SensorValueText(ISensor^ sensor) const;
    bool IsPowerLike(ISensor^ sensor) const;
    int DisplaySensorType(ISensor^ sensor) const;
    bool SetSensorDisplaySettings(ISensor^ sensor, String^ label, String^ unit);
    bool ResetSensorDisplaySettings(ISensor^ sensor);
    void ResetAllSensorDisplaySettings();

private:
    PowerMonitorPlugin();
    ~PowerMonitorPlugin() = default;

    void EnsureInitialized();
    void LoadConfig();
    void SaveConfig() const;
    void AddAutomaticDefaults();
    PowerMonitorItem* AddSensorLocked(ISensor^ sensor);
    PowerMonitorItem* FindItemLocked(const std::wstring& identifier) const;
    ISensor^ FindSensor(const std::wstring& identifier) const;
    static ISensor^ FindSensorInHardware(IHardware^ hardware, const std::wstring& identifier);
    static std::wstring SensorIdentifier(ISensor^ sensor);
    std::wstring HardwareSensorName(ISensor^ sensor) const;
    std::wstring DefaultSensorLabel(ISensor^ sensor) const;
    std::wstring DefaultSensorUnit(ISensor^ sensor) const;
    static std::wstring ToStdString(String^ value);
    static String^ ToManagedString(const std::wstring& value);
    static bool IsHardwareGroup(IHardware^ hardware, HardwareType type);

    static PowerMonitorPlugin* instance_;
    ITrafficMonitor* app_{};
    std::wstring configPath_;
    mutable std::mutex itemsMutex_;
    std::vector<std::unique_ptr<PowerMonitorItem>> items_;
    std::vector<std::unique_ptr<PowerMonitorItem>> retiredItems_;
    bool configLoaded_{};
};
