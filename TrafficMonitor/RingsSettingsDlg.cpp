// RingsSettingsDlg.cpp: Options > "Rings & Layout", see RingsSettingsDlg.h
#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "RingsSettingsDlg.h"
#include "TrafficMonitorDlg.h"
#include "TaskBarDlg.h"
#include "CMFCColorDialogEx.h"
#include "FileDialogEx.h"
#include "AccHelper.h"
#include <algorithm>
#include <cmath>

using OpenHardwareMonitorApi::SensorKindBit;
using SK = RingSensorKind;
using HK = RingHardwareKind;

namespace
{
    constexpr UINT_PTR TIMER_LIVE = 1;          // live values (fans, link speed, catalog)
    constexpr UINT_PTR TIMER_EDIT = 2;          // typing in an edit box: apply once it pauses
    constexpr UINT LIVE_INTERVAL_MS = 1000;
    constexpr UINT EDIT_DELAY_MS = 350;
    constexpr UINT WM_RINGS_COLUMN_WIDTHS = WM_APP + 41;
    const wchar_t* const SOURCE_NONE = L"none";
    constexpr int MAX_LABEL_LENGTH = 16;

    // NET ring full speed presets (bytes/s); 0 = the link speed
    const unsigned __int64 NET_PRESETS[]{ 0ULL, 12500000ULL, 125000000ULL, 312500000ULL, 625000000ULL, 1250000000ULL };
    const wchar_t* const NET_PRESET_TEXT[]{ nullptr, L"100 Mbit/s", L"1 Gbit/s", L"2.5 Gbit/s", L"5 Gbit/s", L"10 Gbit/s" };
    constexpr int NET_PRESET_COUNT = 6;
    constexpr int NET_PRESET_CUSTOM = NET_PRESET_COUNT;
    constexpr unsigned __int64 BYTES_PER_MB = 1048576ULL;      // "MB/s" as the taskbar shows speeds (1024 based)
    constexpr unsigned __int64 BYTES_PER_MBIT = 125000ULL;
    enum { NET_UNIT_MB, NET_UNIT_MBIT };

    // Sensor types in the order the type filter and the Add menu list them (SmallData goes with Data)
    const SK TYPE_ORDER[]{ SK::Temperature, SK::Load, SK::Clock, SK::Power, SK::Voltage, SK::Current, SK::Fan, SK::Control,
        SK::Data, SK::Throughput, SK::Level, SK::Frequency, SK::Flow, SK::Energy, SK::Factor, SK::Humidity, SK::Noise,
        SK::TimeSpan, SK::Timing, SK::Conductivity, SK::Other };

    // The kind-specific parts of the detail editor (they share the same place on the page)
    const UINT PANEL_SENSOR_IDS[]{ IDC_RING_FILTER_STATIC, IDC_RING_FILTER_COMBO, IDC_RING_SOURCE_STATIC, IDC_RING_SOURCE_COMBO,
        IDC_RING_SOURCE2_STATIC, IDC_RING_SOURCE2_COMBO, IDC_RING_RANGE_STATIC, IDC_RING_RANGE_AUTO_RADIO, IDC_RING_RANGE_CUSTOM_RADIO,
        IDC_RING_RANGE_MIN_EDIT, IDC_RING_RANGE_TO_STATIC, IDC_RING_RANGE_MAX_EDIT, IDC_RING_RANGE_UNIT_STATIC,
        IDC_RING_DECIMALS_STATIC, IDC_RING_DECIMALS_COMBO, IDC_RING_REACTIVE_CHECK };
    const UINT PANEL_FAN_IDS[]{ IDC_RING_FANS_LIST, IDC_RING_FANS_EMPTY_STATIC, IDC_RING_FAN_MODE_STATIC, IDC_RING_FAN_MODE_COMBO,
        IDC_RING_FAN_SEEN_STATIC, IDC_RING_FAN_FULL_STATIC, IDC_RING_FAN_AUTO_RADIO, IDC_RING_FAN_CUSTOM_RADIO, IDC_RING_FAN_MAX_EDIT,
        IDC_RING_FAN_RPM_STATIC };
    const UINT PANEL_NET_IDS[]{ IDC_RING_NET_FULL_STATIC, IDC_RING_NET_PRESET_COMBO, IDC_RING_NET_CUSTOM_STATIC, IDC_RING_NET_VALUE_EDIT,
        IDC_RING_NET_UNIT_COMBO, IDC_RING_NET_LINK_STATIC };

    // Row layout modes (InitializeControls)
    enum { W_KEEP, W_TEXT, W_CHECK, W_FILL };

    bool IsBuiltin(RingKind kind)
    {
        return kind != RingKind::FAN && kind != RingKind::SENSOR;
    }

    bool UsesSensorPanel(RingKind kind)
    {
        return kind == RingKind::CPU || kind == RingKind::GPU || kind == RingKind::RAM || kind == RingKind::BOARD
            || kind == RingKind::DISK || kind == RingKind::SENSOR;
    }

    bool TypeMatches(SK type, int filter)
    {
        if (filter < 0)
            return true;
        if (static_cast<SK>(filter) == SK::Data)
            return type == SK::Data || type == SK::SmallData;
        return static_cast<int>(type) == filter;
    }

    bool Contains(const std::vector<std::wstring>& list, const std::wstring& value)
    {
        return std::find(list.begin(), list.end(), value) != list.end();
    }

    CString Trimmed(CString text)
    {
        text.Trim();
        return text;
    }

    // "2.5" / "117" (no trailing zeros)
    CString NumberText(double value, int max_decimals)
    {
        CString text;
        text.Format(_T("%.*f"), max_decimals, value);
        if (text.Find(_T('.')) >= 0)
        {
            text.TrimRight(_T('0'));
            text.TrimRight(_T('.'));
        }
        return text;
    }

    // '&' shows as a mnemonic in menus
    CString MenuText(CString text)
    {
        text.Replace(_T("&"), _T("&&"));
        return text;
    }

    // The unit a custom ring range is typed in (LHM units; temperatures stay in °C)
    CString RangeUnit(SK type)
    {
        switch (type)
        {
        case SK::Temperature: return _T("°C");
        case SK::Load: case SK::Control: case SK::Level: case SK::Humidity: return _T("%");
        case SK::Clock: return _T("MHz");
        case SK::Frequency: return _T("Hz");
        case SK::Power: return _T("W");
        case SK::Voltage: return _T("V");
        case SK::Current: return _T("A");
        case SK::Fan: return _T("RPM");
        case SK::Data: return _T("GB");
        case SK::SmallData: return _T("MB");
        case SK::Throughput: return _T("B/s");
        case SK::Flow: return _T("L/h");
        default: return CString();
        }
    }
}

IMPLEMENT_DYNAMIC(CRingsSettingsDlg, CTabDlg)

CRingsSettingsDlg::CRingsSettingsDlg(CWnd* pParent /*=NULL*/)
    : CTabDlg(IDD_RINGS_SETTINGS_DIALOG, pParent)
{
}

CRingsSettingsDlg::~CRingsSettingsDlg()
{
}

void CRingsSettingsDlg::SetLinkedData(TaskBarSettingData* taskbar_data, GeneralSettingData* general_data)
{
    m_taskbar_data = taskbar_data;
    m_general_data = general_data;
}

void CRingsSettingsDlg::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_RING_COLOR_STATIC, m_color_static);
    CTabDlg::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_RINGS_LIST, m_rings_list);
    DDX_Control(pDX, IDC_RING_FANS_LIST, m_fans_list);
    DDX_Control(pDX, IDC_RING_FILTER_COMBO, m_filter_combo);
    DDX_Control(pDX, IDC_RING_SOURCE_COMBO, m_source_combo);
    DDX_Control(pDX, IDC_RING_SOURCE2_COMBO, m_source2_combo);
    DDX_Control(pDX, IDC_RING_DECIMALS_COMBO, m_decimals_combo);
    DDX_Control(pDX, IDC_RING_FAN_MODE_COMBO, m_fan_mode_combo);
    DDX_Control(pDX, IDC_RING_NET_PRESET_COMBO, m_net_preset_combo);
    DDX_Control(pDX, IDC_RING_NET_UNIT_COMBO, m_net_unit_combo);
}

BEGIN_MESSAGE_MAP(CRingsSettingsDlg, CTabDlg)
    ON_WM_DESTROY()
    ON_WM_TIMER()
    ON_WM_SIZE()
    ON_MESSAGE(WM_RINGS_COLUMN_WIDTHS, &CRingsSettingsDlg::OnColumnWidths)
    ON_MESSAGE(WM_STATIC_CLICKED, &CRingsSettingsDlg::OnStaticClicked)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_RINGS_LIST, &CRingsSettingsDlg::OnLvnItemchangedRingsList)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_RING_FANS_LIST, &CRingsSettingsDlg::OnLvnItemchangedFansList)
    ON_BN_CLICKED(IDC_RING_MOVE_UP_BUTTON, &CRingsSettingsDlg::OnBnClickedMoveUp)
    ON_BN_CLICKED(IDC_RING_MOVE_DOWN_BUTTON, &CRingsSettingsDlg::OnBnClickedMoveDown)
    ON_BN_CLICKED(IDC_RING_ADD_BUTTON, &CRingsSettingsDlg::OnBnClickedAdd)
    ON_BN_CLICKED(IDC_RING_REMOVE_BUTTON, &CRingsSettingsDlg::OnBnClickedRemove)
    ON_BN_CLICKED(IDC_RING_RESET_BUTTON, &CRingsSettingsDlg::OnBnClickedReset)
    ON_CONTROL_RANGE(EN_CHANGE, IDC_RING_LABEL_EDIT, IDC_RING_NET_VALUE_EDIT, &CRingsSettingsDlg::OnEnChangeDebounced)
    ON_BN_CLICKED(IDC_RING_CUSTOM_COLOR_CHECK, &CRingsSettingsDlg::OnBnClickedCustomColor)
    ON_CBN_SELCHANGE(IDC_RING_FILTER_COMBO, &CRingsSettingsDlg::OnCbnSelchangeFilter)
    ON_CBN_SELCHANGE(IDC_RING_SOURCE_COMBO, &CRingsSettingsDlg::OnCbnSelchangeSource)
    ON_CBN_SELCHANGE(IDC_RING_SOURCE2_COMBO, &CRingsSettingsDlg::OnCbnSelchangeSource2)
    ON_BN_CLICKED(IDC_RING_RANGE_AUTO_RADIO, &CRingsSettingsDlg::OnBnClickedRange)
    ON_BN_CLICKED(IDC_RING_RANGE_CUSTOM_RADIO, &CRingsSettingsDlg::OnBnClickedRange)
    ON_CBN_SELCHANGE(IDC_RING_DECIMALS_COMBO, &CRingsSettingsDlg::OnCbnSelchangeDecimals)
    ON_BN_CLICKED(IDC_RING_REACTIVE_CHECK, &CRingsSettingsDlg::OnBnClickedReactive)
    ON_CBN_SELCHANGE(IDC_RING_FAN_MODE_COMBO, &CRingsSettingsDlg::OnCbnSelchangeFanMode)
    ON_BN_CLICKED(IDC_RING_FAN_AUTO_RADIO, &CRingsSettingsDlg::OnBnClickedFanRange)
    ON_BN_CLICKED(IDC_RING_FAN_CUSTOM_RADIO, &CRingsSettingsDlg::OnBnClickedFanRange)
    ON_CBN_SELCHANGE(IDC_RING_NET_PRESET_COMBO, &CRingsSettingsDlg::OnCbnSelchangeNetPreset)
    ON_CBN_SELCHANGE(IDC_RING_NET_UNIT_COMBO, &CRingsSettingsDlg::OnCbnSelchangeNetUnit)
    ON_BN_CLICKED(IDC_TEMP_UNIT_C_RADIO, &CRingsSettingsDlg::OnBnClickedTempUnit)
    ON_BN_CLICKED(IDC_TEMP_UNIT_F_RADIO, &CRingsSettingsDlg::OnBnClickedTempUnit)
    ON_BN_CLICKED(IDC_RINGS_EXPORT_BUTTON, &CRingsSettingsDlg::OnBnClickedExport)
    ON_BN_CLICKED(IDC_RINGS_IMPORT_BUTTON, &CRingsSettingsDlg::OnBnClickedImport)
    ON_BN_CLICKED(IDC_RINGS_RESET_ALL_BUTTON, &CRingsSettingsDlg::OnBnClickedResetAll)
END_MESSAGE_MAP()

/////////////////////////////////////////////////////////////////////////////
// Layout

int CRingsSettingsDlg::MeasureCtrl(UINT id, int extra)
{
    CString text;
    GetDlgItemText(id, text);
    return GetTextExtent(text).Width() + extra;
}

void CRingsSettingsDlg::PlaceCtrl(UINT id, int x, int width)
{
    CWnd* pCtrl = GetDlgItem(id);
    if (pCtrl == nullptr)
        return;
    CRect rect = GetControlRect(pCtrl);
    int height = rect.Height();
    TCHAR class_name[32]{};
    ::GetClassName(pCtrl->GetSafeHwnd(), class_name, 32);
    if (_tcsicmp(class_name, _T("ComboBox")) == 0)
    {
        //The window height of a combo box includes its drop-down list
        CRect dropped;
        static_cast<CComboBox*>(pCtrl)->GetDroppedControlRect(dropped);
        height = (std::max)(height, dropped.Height());
    }
    pCtrl->SetWindowPos(nullptr, x, rect.top, (std::max)(1, width), height, SWP_NOZORDER | SWP_NOACTIVATE);
}

int CRingsSettingsDlg::AlignRow(UINT label_id, int column_x, const std::vector<std::pair<UINT, int>>& controls, int right)
{
    UNREFERENCED_PARAMETER(label_id);
    const int gap = DPI(6);
    int x = column_x;
    for (const auto& item : controls)
    {
        const CRect rect = GetControlRect(item.first);
        int width = rect.Width();
        switch (item.second)
        {
        case W_TEXT: width = MeasureCtrl(item.first, DPI(2)); break;
        case W_CHECK: width = MeasureCtrl(item.first, DPI(22)); break;
        case W_FILL: width = right - x; break;
        default: break;
        }
        if (x + width > right)
            width = (std::max)(DPI(8), right - x);      //never past the group box
        PlaceCtrl(item.first, x, width);
        const bool tight = (item.first == IDC_RING_RANGE_MIN_EDIT || item.first == IDC_RING_RANGE_TO_STATIC);
        x += width + (tight ? DPI(4) : gap);
    }
    return x;
}

bool CRingsSettingsDlg::InitializeControls()
{
    const CRect list = GetControlRect(IDC_RINGS_LIST);
    const int left = list.left;
    const int right = list.right;
    const int gap = DPI(6);

    //Buttons under a list: equal widths over the whole width when their texts fit, else as wide as their texts
    auto spread_buttons = [&](const std::vector<UINT>& ids)
    {
        const int count = static_cast<int>(ids.size());
        int needed = 0, total = 0;
        std::vector<int> widths;
        for (UINT id : ids)
        {
            const int width = (std::max)(GetControlRect(id).Width(), MeasureCtrl(id, DPI(20)));
            widths.push_back(width);
            needed = (std::max)(needed, width);
            total += width;
        }
        const int equal = (right - left - gap * (count - 1)) / count;
        int x = left;
        for (int i = 0; i < count; i++)
        {
            const int width = (needed <= equal ? equal : widths[static_cast<size_t>(i)]);
            PlaceCtrl(ids[static_cast<size_t>(i)], x, width);
            x += width + gap;
        }
    };
    spread_buttons({ IDC_RING_MOVE_UP_BUTTON, IDC_RING_MOVE_DOWN_BUTTON, IDC_RING_ADD_BUTTON, IDC_RING_REMOVE_BUTTON, IDC_RING_RESET_BUTTON });
    spread_buttons({ IDC_RINGS_EXPORT_BUTTON, IDC_RINGS_IMPORT_BUTTON, IDC_RINGS_RESET_ALL_BUTTON });

    //Detail editor: one label column, as wide as the longest label of this language
    const UINT labels[]{ IDC_RING_LABEL_STATIC, IDC_RING_FILTER_STATIC, IDC_RING_SOURCE_STATIC, IDC_RING_SOURCE2_STATIC, IDC_RING_RANGE_STATIC,
        IDC_RING_DECIMALS_STATIC, IDC_RING_FAN_MODE_STATIC, IDC_RING_FAN_FULL_STATIC, IDC_RING_NET_FULL_STATIC, IDC_RING_NET_CUSTOM_STATIC };
    int label_width = 0;
    for (UINT id : labels)
        label_width = (std::max)(label_width, MeasureCtrl(id, DPI(2)));
    for (UINT id : labels)
        PlaceCtrl(id, left, label_width);
    const int column = left + label_width + DPI(8);

    AlignRow(IDC_RING_LABEL_STATIC, column, { { IDC_RING_LABEL_EDIT, W_KEEP }, { IDC_RING_COLOR_LABEL_STATIC, W_TEXT },
        { IDC_RING_COLOR_STATIC, W_KEEP }, { IDC_RING_CUSTOM_COLOR_CHECK, W_CHECK } }, right);
    AlignRow(IDC_RING_FILTER_STATIC, column, { { IDC_RING_FILTER_COMBO, W_FILL } }, right);
    AlignRow(IDC_RING_SOURCE_STATIC, column, { { IDC_RING_SOURCE_COMBO, W_FILL } }, right);
    AlignRow(IDC_RING_SOURCE2_STATIC, column, { { IDC_RING_SOURCE2_COMBO, W_FILL } }, right);
    AlignRow(IDC_RING_RANGE_STATIC, column, { { IDC_RING_RANGE_AUTO_RADIO, W_CHECK }, { IDC_RING_RANGE_CUSTOM_RADIO, W_CHECK },
        { IDC_RING_RANGE_MIN_EDIT, W_KEEP }, { IDC_RING_RANGE_TO_STATIC, W_TEXT }, { IDC_RING_RANGE_MAX_EDIT, W_KEEP },
        { IDC_RING_RANGE_UNIT_STATIC, W_FILL } }, right);
    AlignRow(IDC_RING_DECIMALS_STATIC, column, { { IDC_RING_DECIMALS_COMBO, W_KEEP }, { IDC_RING_REACTIVE_CHECK, W_CHECK } }, right);
    AlignRow(IDC_RING_FAN_MODE_STATIC, column, { { IDC_RING_FAN_MODE_COMBO, W_KEEP }, { IDC_RING_FAN_SEEN_STATIC, W_FILL } }, right);
    AlignRow(IDC_RING_FAN_FULL_STATIC, column, { { IDC_RING_FAN_AUTO_RADIO, W_CHECK }, { IDC_RING_FAN_CUSTOM_RADIO, W_CHECK },
        { IDC_RING_FAN_MAX_EDIT, W_KEEP }, { IDC_RING_FAN_RPM_STATIC, W_TEXT } }, right);
    AlignRow(IDC_RING_NET_FULL_STATIC, column, { { IDC_RING_NET_PRESET_COMBO, W_KEEP } }, right);
    AlignRow(IDC_RING_NET_CUSTOM_STATIC, column, { { IDC_RING_NET_VALUE_EDIT, W_KEEP }, { IDC_RING_NET_UNIT_COMBO, W_KEEP } }, right);
    PlaceCtrl(IDC_RING_NET_LINK_STATIC, column, right - column);

    //General: temperature unit
    const int unit_label = MeasureCtrl(IDC_TEMP_UNIT_STATIC, DPI(2));
    PlaceCtrl(IDC_TEMP_UNIT_STATIC, left, unit_label);
    AlignRow(IDC_TEMP_UNIT_STATIC, left + unit_label + DPI(8), { { IDC_TEMP_UNIT_C_RADIO, W_CHECK }, { IDC_TEMP_UNIT_F_RADIO, W_CHECK } }, right);
    return true;
}

void CRingsSettingsDlg::SetControlMouseWheelEnable(bool enable)
{
    m_filter_combo.SetMouseWheelEnable(enable);
    m_source_combo.SetMouseWheelEnable(enable);
    m_source2_combo.SetMouseWheelEnable(enable);
    m_decimals_combo.SetMouseWheelEnable(enable);
    m_fan_mode_combo.SetMouseWheelEnable(enable);
    m_net_preset_combo.SetMouseWheelEnable(enable);
    m_net_unit_combo.SetMouseWheelEnable(enable);
}

void CRingsSettingsDlg::UpdateColumnWidths()
{
    auto fit = [](CListCtrl& list, std::initializer_list<int> percents)
    {
        if (list.GetSafeHwnd() == NULL)
            return;
        CRect rect;
        list.GetClientRect(rect);
        const int width = rect.Width();
        int used = 0, column = 0;
        const int count = static_cast<int>(percents.size());
        for (int percent : percents)
        {
            const int column_width = (column == count - 1) ? (width - used) : width * percent / 100;
            list.SetColumnWidth(column, (std::max)(1, column_width));
            used += column_width;
            column++;
        }
    };
    fit(m_rings_list, { 30, 42, 28 });
    fit(m_fans_list, { 38, 34, 28 });
}

/////////////////////////////////////////////////////////////////////////////
// Init / teardown

BOOL CRingsSettingsDlg::OnInitDialog()
{
    CTabDlg::OnInitDialog();

    CRingEngine& engine = CRingEngine::Instance();
    engine.SetCatalogWanted(true);      //the sensor catalog and every fan, from the next monitor tick
    TakeSnapshot();

    //Ring list: check box = shown, colour swatch, name, value, second line
    m_rings_list.SetExtendedStyle(m_rings_list.GetExtendedStyle() | LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_rings_list.InsertColumn(0, CCommon::LoadText(IDS_RINGS_COL_RING));
    m_rings_list.InsertColumn(1, CCommon::LoadText(IDS_RINGS_COL_VALUE));
    m_rings_list.InsertColumn(2, CCommon::LoadText(IDS_RINGS_COL_SECOND));
    m_swatches.Create(DPI(16), DPI(16), ILC_COLOR24 | ILC_MASK, 0, 16);
    m_rings_list.SetImageList(&m_swatches, LVSIL_SMALL);

    m_fans_list.SetExtendedStyle(m_fans_list.GetExtendedStyle() | LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
    m_fans_list.InsertColumn(0, CCommon::LoadText(IDS_RINGS_COL_FAN));
    m_fans_list.InsertColumn(1, CCommon::LoadText(IDS_RING_HARDWARE));
    m_fans_list.InsertColumn(2, CCommon::LoadText(IDS_RING_SPEED));
    //The check boxes were added after the theme was applied: theme them again (dark check boxes in the dark theme)
    ApplyTheme(true);

    m_decimals_combo.AddString(CCommon::LoadText(IDS_RINGS_DEFAULT));
    for (int i = 0; i <= 3; i++)
        m_decimals_combo.AddString(std::to_wstring(i).c_str());
    m_fan_mode_combo.AddString(CCommon::LoadText(IDS_RINGS_FAN_MODE_SPEED));
    m_fan_mode_combo.AddString(CCommon::LoadText(IDS_RINGS_FAN_MODE_DUTY));
    m_fan_mode_combo.AddString(CCommon::LoadText(IDS_RINGS_FAN_MODE_NONE));
    m_net_preset_combo.AddString(CCommon::LoadText(IDS_RINGS_NET_AUTO));
    for (int i = 1; i < NET_PRESET_COUNT; i++)
        m_net_preset_combo.AddString(NET_PRESET_TEXT[i]);
    m_net_preset_combo.AddString(CCommon::LoadText(IDS_RINGS_CUSTOM));
    m_net_unit_combo.AddString(_T("MB/s"));
    m_net_unit_combo.AddString(_T("Mbit/s"));

    SendDlgItemMessage(IDC_RING_LABEL_EDIT, EM_LIMITTEXT, MAX_LABEL_LENGTH, 0);
    m_color_static.SetLinkCursor();
    CheckRadioButton(IDC_TEMP_UNIT_C_RADIO, IDC_TEMP_UNIT_F_RADIO, CRingEngine::IsFahrenheit() ? IDC_TEMP_UNIT_F_RADIO : IDC_TEMP_UNIT_C_RADIO);

    //Screen reader names of the controls without a label right before them
    CAccHelper::SetName(m_rings_list.GetSafeHwnd(), CCommon::LoadText(IDS_RINGS_ACC_LIST));
    CAccHelper::SetName(m_fans_list.GetSafeHwnd(), CCommon::LoadText(IDS_RINGS_ACC_FANS));
    CAccHelper::SetName(GetDlgItem(IDC_RING_RANGE_MIN_EDIT)->GetSafeHwnd(), CCommon::LoadText(IDS_RINGS_ACC_MIN));
    CAccHelper::SetName(GetDlgItem(IDC_RING_RANGE_MAX_EDIT)->GetSafeHwnd(), CCommon::LoadText(IDS_RINGS_ACC_MAX));
    CAccHelper::SetName(GetDlgItem(IDC_RING_FAN_MAX_EDIT)->GetSafeHwnd(), CCommon::LoadText(IDS_RINGS_ACC_FAN_MAX));
    CAccHelper::SetName(GetDlgItem(IDC_RING_NET_UNIT_COMBO)->GetSafeHwnd(), CCommon::LoadText(IDS_RINGS_ACC_NET_UNIT));

#ifdef WITHOUT_TEMPERATURE
    EnableDlgCtrl(IDC_RING_ADD_BUTTON, false);      //FAN / SENSOR rings need LibreHardwareMonitor
#endif

    m_catalog_state = engine.GetCatalogState();
    m_catalog_size = engine.GetCatalog().size();
    m_fan_state = engine.GetFanState();
    RefreshList(0);
    UpdateColumnWidths();
    SetTimer(TIMER_LIVE, LIVE_INTERVAL_MS, nullptr);
    return TRUE;
}

void CRingsSettingsDlg::OnDestroy()
{
    KillTimer(TIMER_LIVE);
    KillTimer(TIMER_EDIT);
    CRingEngine::Instance().SetCatalogWanted(false);
    CTabDlg::OnDestroy();
}

void CRingsSettingsDlg::OnSize(UINT nType, int cx, int cy)
{
    CTabDlg::OnSize(nType, cx, cy);
    //The dynamic layout resizes the lists after this: fit their columns afterwards
    if (m_rings_list.GetSafeHwnd() != NULL)
        PostMessage(WM_RINGS_COLUMN_WIDTHS);
}

LRESULT CRingsSettingsDlg::OnColumnWidths(WPARAM, LPARAM)
{
    UpdateColumnWidths();
    return 0;
}

void CRingsSettingsDlg::TakeSnapshot()
{
    const CRingEngine& engine = CRingEngine::Instance();
    m_original.configured = engine.IsConfigured();
    m_original.rings = engine.GetSettings();
    m_original.fahrenheit = CRingEngine::IsFahrenheit();
    m_original.net_full_scale = theApp.m_taskbar_data.net_ring_full_scale;
    m_original.display_items = theApp.m_taskbar_data.display_item;
    m_changed = false;
    m_config_written = false;
}

void CRingsSettingsDlg::RestoreOnCancel()
{
    KillTimer(TIMER_EDIT);
    m_pending_edit = 0;
    if (m_imported || !m_changed)
        return;
    CRingEngine& engine = CRingEngine::Instance();
    theApp.m_taskbar_data.net_ring_full_scale = m_original.net_full_scale;
    theApp.m_taskbar_data.display_item = m_original.display_items;
    theApp.m_general_data.temperature_fahrenheit = m_original.fahrenheit;
    if (m_original.configured)
        engine.SetSettings(m_original.rings);
    else
        engine.ResetAll();      //back to the list derived from the item order (nothing in config.ini)
    RedrawTaskbar();
    if (m_config_written)
        theApp.SaveConfig();    //an export wrote the preview to config.ini
    m_changed = false;
}

void CRingsSettingsDlg::OnSettingsApplied()
{
    //Apply: the options dialog copied the pages into theApp and saved; this is the state Cancel goes back to now
    ApplyPendingEdit();
    TakeSnapshot();
    RefreshList();
}

void CRingsSettingsDlg::OnOK()
{
    ApplyPendingEdit();
    CTabDlg::OnOK();
}

/////////////////////////////////////////////////////////////////////////////
// Helpers

bool CRingsSettingsDlg::IsLight() const
{
    CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
    if (dlg != nullptr && ::IsWindow(dlg->GetSafeHwnd()) && dlg->IsTaskbarWndValid())
        return dlg->GetTaskbarWindow()->IsTaskbarLight();
    return false;
}

COLORREF CRingsSettingsDlg::EffectiveColor(const RingGroupConfig& group) const
{
    return group.custom_color ? group.color : CRingEngine::DefaultColor(group.kind, IsLight());
}

std::vector<DisplayItem> CRingsSettingsDlg::ItemsOfKind(RingKind kind)
{
    switch (kind)
    {
    case RingKind::CPU: return { TDI_CPU, TDI_CPU_TEMP, TDI_CPU_FREQ };
    case RingKind::GPU: return { TDI_GPU_USAGE, TDI_GPU_TEMP, TDI_GPU_VRAM };
    case RingKind::RAM: return { TDI_MEMORY };
    case RingKind::BOARD: return { TDI_MAIN_BOARD_TEMP };
    case RingKind::NET: return { TDI_UP, TDI_DOWN, TDI_TOTAL_SPEED };
    case RingKind::DISK: return { TDI_HDD_USAGE, TDI_HDD_TEMP };
    case RingKind::TODAY: return { TDI_TODAY_TRAFFIC };
    default: return {};
    }
}

bool CRingsSettingsDlg::HasDisplayedItem(RingKind kind)
{
    if (!IsBuiltin(kind))
        return true;
    for (DisplayItem item : ItemsOfKind(kind))
    {
        if (theApp.m_taskbar_data.display_item.Contains(item))
            return true;
    }
    return false;
}

unsigned int CRingsSettingsDlg::SourceKindMask(RingKind kind)
{
    auto bits = [](std::initializer_list<SK> types)
    {
        unsigned int mask = 0;
        for (SK type : types)
            mask |= SensorKindBit(type);
        return mask;
    };
    switch (kind)
    {
    case RingKind::CPU: case RingKind::GPU:
        return bits({ SK::Load, SK::Temperature, SK::Clock, SK::Power, SK::Voltage, SK::Current, SK::Fan, SK::Control, SK::Frequency,
            SK::Data, SK::SmallData });
    case RingKind::RAM: return bits({ SK::Load, SK::Data, SK::SmallData, SK::Temperature, SK::Clock, SK::Voltage, SK::Power });
    case RingKind::BOARD: return bits({ SK::Temperature, SK::Fan, SK::Control, SK::Voltage, SK::Power, SK::Current });
    case RingKind::DISK: return bits({ SK::Load, SK::Temperature, SK::Throughput, SK::Data, SK::Level });
    default: return ~0u;
    }
}

bool CRingsSettingsDlg::HardwareMatches(RingKind kind, RingHardwareKind hardware)
{
    switch (kind)
    {
    case RingKind::CPU: return hardware == HK::Cpu;
    case RingKind::GPU: return hardware == HK::GpuNvidia || hardware == HK::GpuAmd || hardware == HK::GpuIntel;
    case RingKind::RAM: return hardware == HK::Memory;
    case RingKind::BOARD: return hardware == HK::Motherboard || hardware == HK::SuperIO || hardware == HK::EmbeddedController;
    case RingKind::DISK: return hardware == HK::Storage;
    case RingKind::NET: return hardware == HK::Network;
    default: return false;
    }
}

CString CRingsSettingsDlg::SensorTypeName(RingSensorKind type)
{
    return CRingEngine::SensorKindDisplayName(type);
}

CString CRingsSettingsDlg::SensorText(const CatalogSensor& sensor, bool with_value) const
{
    CString text = sensor.name.c_str();
    if (!sensor.hardware_name.empty())
    {
        text += _T(" — ");
        text += sensor.hardware_name.c_str();
    }
    if (with_value && sensor.value.valid)
    {
        text += _T("  (");
        text += CRingEngine::FormatValueText(sensor.type, sensor.value.value, -1).c_str();
        text += _T(")");
    }
    return text;
}

CString CRingsSettingsDlg::FindSensorName(const std::wstring& identifier, const std::vector<CatalogSensor>& catalog) const
{
    for (const auto& sensor : catalog)
    {
        if (sensor.identifier == identifier)
            return SensorText(sensor, false);
    }
    for (const auto& fan : CRingEngine::Instance().GetFans())
    {
        if (fan.identifier == identifier)
            return fan.name.c_str();
    }
    return identifier.c_str();
}

namespace
{
    // What a built-in group shows by default: its first displayed item ("Usage", "Temperature", "Clock")
    CString DefaultValueName(RingKind kind)
    {
        DisplayItem shown = TDI_CPU;
        bool found = false;
        static const std::pair<RingKind, DisplayItem> ITEMS[]{
            { RingKind::CPU, TDI_CPU }, { RingKind::CPU, TDI_CPU_TEMP }, { RingKind::CPU, TDI_CPU_FREQ },
            { RingKind::GPU, TDI_GPU_USAGE }, { RingKind::GPU, TDI_GPU_TEMP }, { RingKind::RAM, TDI_MEMORY },
            { RingKind::BOARD, TDI_MAIN_BOARD_TEMP }, { RingKind::DISK, TDI_HDD_USAGE }, { RingKind::DISK, TDI_HDD_TEMP } };
        for (const auto& item : ITEMS)
        {
            if (item.first == kind && theApp.m_taskbar_data.display_item.Contains(item.second))
            {
                shown = item.second;
                found = true;
                break;
            }
        }
        if (!found)
        {
            for (const auto& item : ITEMS)
            {
                if (item.first == kind)
                {
                    shown = item.second;
                    break;
                }
            }
        }
        switch (shown)
        {
        case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_MAIN_BOARD_TEMP: case TDI_HDD_TEMP:
            return CCommon::LoadText(IDS_SENSOR_TYPE_TEMPERATURE);
        case TDI_CPU_FREQ:
            return CCommon::LoadText(IDS_SENSOR_TYPE_CLOCK);
        default:
            return CCommon::LoadText(IDS_RINGS_USAGE);
        }
    }
}

CString CRingsSettingsDlg::NetFullScaleText(unsigned __int64 bytes) const
{
    if (bytes == 0)
        return CCommon::LoadText(IDS_RINGS_LINK_SPEED);
    for (int i = 1; i < NET_PRESET_COUNT; i++)
    {
        if (NET_PRESETS[i] == bytes)
            return NET_PRESET_TEXT[i];
    }
    if (bytes % BYTES_PER_MB == 0 || bytes % BYTES_PER_MBIT != 0)
        return NumberText(static_cast<double>(bytes) / BYTES_PER_MB, 2) + _T(" MB/s");
    return NumberText(static_cast<double>(bytes) / BYTES_PER_MBIT, 2) + _T(" Mbit/s");
}

CString CRingsSettingsDlg::BitsText(ULONG64 bits)
{
    if (bits >= 1000000000ULL)
        return NumberText(static_cast<double>(bits) / 1e9, 1) + _T(" Gbit/s");
    return NumberText(static_cast<double>(bits) / 1e6, 0) + _T(" Mbit/s");
}

CString CRingsSettingsDlg::PrimaryText(int index, const RingGroupConfig& group, const std::vector<CatalogSensor>& catalog) const
{
    UNREFERENCED_PARAMETER(index);
    switch (group.kind)
    {
    case RingKind::FAN:
        if (group.sources.empty())
            return CCommon::LoadText(IDS_RINGS_EVERY_FAN);
        if (group.sources.size() == 1)
            return FindSensorName(group.sources.front(), catalog);
        return CCommon::LoadTextFormat(IDS_RINGS_N_FANS, { static_cast<int>(group.sources.size()) });
    case RingKind::SENSOR:
        if (group.sources.empty())
            return CCommon::LoadText(IDS_RINGS_NOT_SET);
        return FindSensorName(group.sources.front(), catalog);
    case RingKind::NET:
        return CCommon::LoadTextFormat(IDS_RINGS_FULL_AT, { NetFullScaleText(theApp.m_taskbar_data.net_ring_full_scale) });
    case RingKind::TODAY:
        return CCommon::LoadText(IDS_RINGS_TODAY);
    default:
        if (!HasDisplayedItem(group.kind))
            return CCommon::LoadText(IDS_RINGS_NOT_SHOWN);
#ifndef WITHOUT_TEMPERATURE
        if (!group.sources.empty())
            return FindSensorName(group.sources.front(), catalog);
#endif
        return DefaultValueName(group.kind);
    }
}

CString CRingsSettingsDlg::SecondText(const RingGroupConfig& group, const std::vector<CatalogSensor>& catalog) const
{
    switch (group.kind)
    {
    case RingKind::FAN:
    {
        const UINT mode = (group.fan_mode == RingFanMode::DUTY ? 1 : (group.fan_mode == RingFanMode::NONE ? 2 : 0));
        const wchar_t* MODES[]{ IDS_RINGS_FAN_MODE_SPEED, IDS_RINGS_FAN_MODE_DUTY, IDS_RINGS_FAN_MODE_NONE };
        return CCommon::LoadTextFormat(IDS_RINGS_RING_FMT, { CCommon::LoadText(MODES[mode]) });
    }
    case RingKind::NET:
        return CCommon::LoadText(IDS_RINGS_UP_DOWN);
    case RingKind::TODAY: case RingKind::SENSOR:
        return _T("—");
    default:
        if (group.source2.empty())
            return CCommon::LoadText(IDS_RINGS_DEFAULT);
        if (group.source2 == SOURCE_NONE)
            return CCommon::LoadText(IDS_RINGS_HIDDEN);
        return FindSensorName(group.source2, catalog);
    }
}

bool CRingsSettingsDlg::GetCurrentGroup(RingGroupConfig& group) const
{
    return m_group >= 0 && CRingEngine::Instance().GetGroup(m_group, group);
}

void CRingsSettingsDlg::RedrawTaskbar()
{
    CTrafficMonitorDlg* dlg = CTrafficMonitorDlg::Instance();
    if (dlg == nullptr || !::IsWindow(dlg->GetSafeHwnd()))
        return;
    dlg->Invalidate(FALSE);
    if (dlg->IsTaskbarWndValid())
    {
        CTaskBarDlg* taskbar = dlg->GetTaskbarWindow();
        taskbar->ApplySettings();
        taskbar->WidthChanged();
        taskbar->AdjustWindowPos();
        taskbar->Invalidate(FALSE);
    }
}

/////////////////////////////////////////////////////////////////////////////
// Ring list

void CRingsSettingsDlg::RefreshList(int select_group)
{
    const CRingEngine& engine = CRingEngine::Instance();
    const RingSettings settings = engine.GetSettings();
    const std::vector<CatalogSensor> catalog = engine.GetCatalog();
    std::vector<int> rows;
    for (size_t i = 0; i < settings.groups.size(); i++)
    {
#ifdef WITHOUT_TEMPERATURE
        if (!IsBuiltin(settings.groups[i].kind))
            continue;       //FAN / SENSOR rings are not drawn by the lite build
#endif
        rows.push_back(static_cast<int>(i));
    }
    int selected = (select_group == -2 ? m_group : select_group);
    if (std::find(rows.begin(), rows.end(), selected) == rows.end())
        selected = rows.empty() ? -1 : rows.front();

    m_loading++;
    //One colour swatch per row
    m_swatches.SetImageCount(0);
    CClientDC screen_dc(this);
    const int size = DPI(16);
    const COLORREF MASK = RGB(255, 0, 255);
    for (int group_index : rows)
    {
        COLORREF color = EffectiveColor(settings.groups[static_cast<size_t>(group_index)]);
        if (color == MASK)
            color = RGB(254, 0, 255);
        CDC mem_dc;
        mem_dc.CreateCompatibleDC(&screen_dc);
        CBitmap bitmap;
        bitmap.CreateCompatibleBitmap(&screen_dc, size, size);
        CBitmap* old_bitmap = mem_dc.SelectObject(&bitmap);
        mem_dc.FillSolidRect(0, 0, size, size, MASK);
        const int inset = DPI(2);
        CBrush brush(color);
        CPen pen(PS_SOLID, 1, RGB(GetRValue(color) * 3 / 4, GetGValue(color) * 3 / 4, GetBValue(color) * 3 / 4));
        CBrush* old_brush = mem_dc.SelectObject(&brush);
        CPen* old_pen = mem_dc.SelectObject(&pen);
        mem_dc.RoundRect(inset, inset, size - inset, size - inset, DPI(4), DPI(4));
        mem_dc.SelectObject(old_brush);
        mem_dc.SelectObject(old_pen);
        mem_dc.SelectObject(old_bitmap);
        m_swatches.Add(&bitmap, MASK);
    }

    m_rings_list.SetRedraw(FALSE);
    if (m_rings_list.GetItemCount() != static_cast<int>(rows.size()))
    {
        m_rings_list.DeleteAllItems();
        for (int r = 0; r < static_cast<int>(rows.size()); r++)
            m_rings_list.InsertItem(r, _T(""), r);
    }
    for (int r = 0; r < static_cast<int>(rows.size()); r++)
    {
        const int group_index = rows[static_cast<size_t>(r)];
        const RingGroupConfig& group = settings.groups[static_cast<size_t>(group_index)];
        const CString name = group.label.empty() ? CString(engine.GetDefaultLabel(group_index).c_str()) : CString(group.label.c_str());
        LVITEM item{};
        item.mask = LVIF_TEXT | LVIF_IMAGE;
        item.iItem = r;
        item.pszText = const_cast<LPTSTR>(name.GetString());
        item.iImage = r;
        m_rings_list.SetItem(&item);
        m_rings_list.SetItemText(r, 1, PrimaryText(group_index, group, catalog));
        m_rings_list.SetItemText(r, 2, SecondText(group, catalog));
        m_rings_list.SetCheck(r, group.enabled && HasDisplayedItem(group.kind));
        const bool is_selected = (group_index == selected);
        m_rings_list.SetItemState(r, is_selected ? (LVIS_SELECTED | LVIS_FOCUSED) : 0, LVIS_SELECTED | LVIS_FOCUSED);
        if (is_selected)
            m_rings_list.EnsureVisible(r, FALSE);
    }
    m_row_group = rows;
    m_rings_list.SetRedraw(TRUE);
    m_rings_list.Invalidate(FALSE);
    m_loading--;

    if (selected != m_group)
    {
        m_group = selected;
        LoadDetail();
    }
    UpdateButtons();
}

void CRingsSettingsDlg::UpdateButtons()
{
    const auto it = std::find(m_row_group.begin(), m_row_group.end(), m_group);
    const int row = (it == m_row_group.end()) ? -1 : static_cast<int>(it - m_row_group.begin());
    RingGroupConfig group;
    const bool has_group = GetCurrentGroup(group);
    EnableDlgCtrl(IDC_RING_MOVE_UP_BUTTON, row > 0);
    EnableDlgCtrl(IDC_RING_MOVE_DOWN_BUTTON, row >= 0 && row + 1 < static_cast<int>(m_row_group.size()));
    EnableDlgCtrl(IDC_RING_REMOVE_BUTTON, has_group && !IsBuiltin(group.kind));
    EnableDlgCtrl(IDC_RING_RESET_BUTTON, has_group);
}

void CRingsSettingsDlg::OnLvnItemchangedRingsList(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMLISTVIEW pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    *pResult = 0;
    if (m_loading > 0 || (pNMLV->uChanged & LVIF_STATE) == 0 || pNMLV->iItem < 0 || pNMLV->iItem >= static_cast<int>(m_row_group.size()))
        return;
    const int group_index = m_row_group[static_cast<size_t>(pNMLV->iItem)];
    const UINT old_check = pNMLV->uOldState & LVIS_STATEIMAGEMASK;
    const UINT new_check = pNMLV->uNewState & LVIS_STATEIMAGEMASK;
    if (old_check != 0 && new_check != 0 && old_check != new_check)
    {
        SetGroupEnabled(group_index, new_check == INDEXTOSTATEIMAGEMASK(2));
        return;
    }
    if ((pNMLV->uNewState & LVIS_SELECTED) != 0 && (pNMLV->uOldState & LVIS_SELECTED) == 0 && group_index != m_group)
    {
        ApplyPendingEdit();
        m_group = group_index;
        LoadDetail();
        UpdateButtons();
    }
}

void CRingsSettingsDlg::SetGroupEnabled(int group_index, bool enabled)
{
    CRingEngine& engine = CRingEngine::Instance();
    RingGroupConfig group;
    if (!engine.GetGroup(group_index, group))
        return;
    group.enabled = enabled;
    if (enabled && !HasDisplayedItem(group.kind))
    {
        //A device ring with nothing on the taskbar: turn on its main item(s), so ticking it shows it
        const std::vector<DisplayItem> items = ItemsOfKind(group.kind);
        std::vector<DisplayItem> turn_on;
        if (group.kind == RingKind::NET)
            turn_on = { TDI_UP, TDI_DOWN };
        else if (!items.empty())
            turn_on = { items.front() };
        for (DisplayItem item : turn_on)
        {
            theApp.m_taskbar_data.display_item.Add(item);
            if (m_taskbar_data != nullptr)
                m_taskbar_data->display_item.Add(item);
        }
    }
    engine.SetGroup(group_index, group);        //relayouts the taskbar (with the new items too)
    MarkChanged();
    RefreshList();
    if (group_index == m_group)
    {
        RingGroupConfig current;
        if (GetCurrentGroup(current))
            UpdateNote(current);
    }
}

void CRingsSettingsDlg::OnBnClickedMoveUp()
{
    const auto it = std::find(m_row_group.begin(), m_row_group.end(), m_group);
    if (it == m_row_group.end() || it == m_row_group.begin())
        return;
    ApplyPendingEdit();
    const int target = *(it - 1);
    if (CRingEngine::Instance().MoveGroup(m_group, target))
    {
        MarkChanged();
        m_group = target;
        RefreshList(target);
        m_rings_list.SetFocus();
    }
}

void CRingsSettingsDlg::OnBnClickedMoveDown()
{
    const auto it = std::find(m_row_group.begin(), m_row_group.end(), m_group);
    if (it == m_row_group.end() || it + 1 == m_row_group.end())
        return;
    ApplyPendingEdit();
    const int target = *(it + 1);
    if (CRingEngine::Instance().MoveGroup(m_group, target))
    {
        MarkChanged();
        m_group = target;
        RefreshList(target);
        m_rings_list.SetFocus();
    }
}

void CRingsSettingsDlg::OnBnClickedAdd()
{
#ifndef WITHOUT_TEMPERATURE
    ApplyPendingEdit();
    CRingEngine& engine = CRingEngine::Instance();
    enum : UINT { CMD_FAN = 1, CMD_SENSOR_FIRST = 1000 };
    CMenu menu;
    menu.CreatePopupMenu();
    menu.AppendMenu(MF_STRING, CMD_FAN, MenuText(CCommon::LoadText(IDS_RINGS_ADD_FAN)));
    menu.AppendMenu(MF_SEPARATOR);
    m_add_menu_sensors = engine.GetCatalog();
    const RingSensorState state = engine.GetCatalogState();
    if (state == RingSensorState::Found && !m_add_menu_sensors.empty())
    {
        menu.AppendMenu(MF_STRING | MF_GRAYED, 0, MenuText(CCommon::LoadText(IDS_RINGS_ADD_SENSOR)));
        for (SK type : TYPE_ORDER)
        {
            CMenu sub;
            sub.CreatePopupMenu();
            int count = 0;
            for (size_t i = 0; i < m_add_menu_sensors.size() && i < 4000; i++)
            {
                const CatalogSensor& sensor = m_add_menu_sensors[i];
                if (!TypeMatches(sensor.type, static_cast<int>(type)))
                    continue;
                CString text = MenuText(SensorText(sensor, false));
                if (sensor.value.valid)
                    text += CString(_T("\t")) + CRingEngine::FormatValueText(sensor.type, sensor.value.value, -1).c_str();
                sub.AppendMenu(MF_STRING, CMD_SENSOR_FIRST + static_cast<UINT>(i), text);
                count++;
            }
            if (count > 0)
                menu.AppendMenu(MF_POPUP, reinterpret_cast<UINT_PTR>(sub.Detach()), MenuText(_T("    ") + SensorTypeName(type)));
        }
    }
    else
    {
        menu.AppendMenu(MF_STRING | MF_GRAYED, 0, MenuText(CRingEngine::GetStateText(state == RingSensorState::Found ? RingSensorState::NotFound : state, false)));
    }
    CRect rect;
    GetDlgItem(IDC_RING_ADD_BUTTON)->GetWindowRect(rect);
    const UINT command = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY | TPM_RIGHTBUTTON, rect.left, rect.bottom, this);
    int added = -1;
    if (command == CMD_FAN)
        added = engine.AddGroup(RingKind::FAN);
    else if (command >= CMD_SENSOR_FIRST && command - CMD_SENSOR_FIRST < m_add_menu_sensors.size())
        added = engine.AddGroup(RingKind::SENSOR, { m_add_menu_sensors[command - CMD_SENSOR_FIRST].identifier });
    if (added >= 0)
    {
        MarkChanged();
        m_group = -1;
        RefreshList(added);
        m_rings_list.SetFocus();
    }
#endif
}

void CRingsSettingsDlg::OnBnClickedRemove()
{
    RingGroupConfig group;
    if (!GetCurrentGroup(group) || IsBuiltin(group.kind))
        return;
    KillTimer(TIMER_EDIT);
    m_pending_edit = 0;
    const auto it = std::find(m_row_group.begin(), m_row_group.end(), m_group);
    const int row = (it == m_row_group.end()) ? 0 : static_cast<int>(it - m_row_group.begin());
    const int removed = m_group;
    if (!CRingEngine::Instance().RemoveGroup(removed))
        return;
    MarkChanged();
    //Select the row that takes its place (or the one before it)
    int select = -1;
    if (row + 1 < static_cast<int>(m_row_group.size()))
        select = m_row_group[static_cast<size_t>(row + 1)] - 1;
    else if (row > 0)
        select = m_row_group[static_cast<size_t>(row - 1)];
    m_group = -1;
    RefreshList(select);
    m_rings_list.SetFocus();
}

void CRingsSettingsDlg::OnBnClickedReset()
{
    if (m_group < 0)
        return;
    KillTimer(TIMER_EDIT);
    m_pending_edit = 0;
    if (CRingEngine::Instance().ResetGroup(m_group))
    {
        MarkChanged();
        RefreshList();
        LoadDetail();
    }
}

/////////////////////////////////////////////////////////////////////////////
// Detail editor

void CRingsSettingsDlg::ShowPanel(Panel panel)
{
    m_panel = panel;
    for (UINT id : PANEL_SENSOR_IDS)
        ShowDlgCtrl(id, panel == Panel::SENSOR);
    for (UINT id : PANEL_FAN_IDS)
        ShowDlgCtrl(id, panel == Panel::FAN);
    for (UINT id : PANEL_NET_IDS)
        ShowDlgCtrl(id, panel == Panel::NET);
    FitDetailGroup();
}

void CRingsSettingsDlg::FitDetailGroup()
{
    CWnd* pGroup = GetDlgItem(IDC_RING_DETAIL_GROUP);
    CWnd* pNote = GetDlgItem(IDC_RING_NOTE_STATIC);
    if (pGroup == nullptr || pNote == nullptr)
        return;

    SCROLLINFO si{ sizeof(si), SIF_POS };
    const int scroll_y = GetVScrollInfo(si) ? si.nPos : 0;

    if (m_detail_orig_bottom == 0)
    {
        const CRect rc_grp = GetControlRect(pGroup);
        m_detail_orig_bottom = rc_grp.bottom + scroll_y;
        m_note_orig_height = GetControlRect(pNote).Height();
        for (HWND hChild = ::GetWindow(m_hWnd, GW_CHILD); hChild != NULL; hChild = ::GetWindow(hChild, GW_HWNDNEXT))
        {
            if (hChild == pGroup->GetSafeHwnd() || hChild == pNote->GetSafeHwnd())
                continue;
            CRect rc;
            ::GetWindowRect(hChild, rc);
            ScreenToClient(rc);
            if (rc.top + scroll_y >= m_detail_orig_bottom - DPI(2))
                m_below_detail.emplace_back(hChild, rc.top + scroll_y);
        }
    }

    const CRect rc_grp = GetControlRect(pGroup);
    int content_bottom = rc_grp.top + scroll_y + DPI(32);
    auto include_visible = [&](UINT id)
    {
        CWnd* pCtrl = GetDlgItem(id);
        if (pCtrl == nullptr || (pCtrl->GetStyle() & WS_VISIBLE) == 0)
            return;
        const CRect rc = GetControlRect(pCtrl);
        content_bottom = (std::max)(content_bottom, static_cast<int>(rc.bottom) + scroll_y);
    };
    for (UINT id : { IDC_RING_LABEL_STATIC, IDC_RING_LABEL_EDIT, IDC_RING_COLOR_LABEL_STATIC, IDC_RING_COLOR_STATIC, IDC_RING_CUSTOM_COLOR_CHECK })
        include_visible(id);
    if (m_panel == Panel::SENSOR)
    {
        for (UINT id : PANEL_SENSOR_IDS)
            include_visible(id);
    }
    else if (m_panel == Panel::FAN)
    {
        for (UINT id : PANEL_FAN_IDS)
            include_visible(id);
    }
    else if (m_panel == Panel::NET)
    {
        for (UINT id : PANEL_NET_IDS)
            include_visible(id);
    }

    CString note;
    GetDlgItemText(IDC_RING_NOTE_STATIC, note);
    const bool has_note = !note.IsEmpty();
    int detail_bottom = content_bottom + DPI(12);
    if (has_note)
    {
        const CRect rc_note = GetControlRect(pNote);
        const int note_top = content_bottom + DPI(6);
        pNote->SetWindowPos(nullptr, rc_note.left, note_top - scroll_y, rc_note.Width(), m_note_orig_height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        detail_bottom = note_top + m_note_orig_height + DPI(10);
    }
    else
    {
        pNote->ShowWindow(SW_HIDE);
    }

    const int grp_top_unscrolled = rc_grp.top + scroll_y;
    pGroup->SetWindowPos(nullptr, rc_grp.left, rc_grp.top, rc_grp.Width(), (std::max)(DPI(40), detail_bottom - grp_top_unscrolled), SWP_NOZORDER | SWP_NOACTIVATE);

    // Keep the usual space between cards: the controls below start one card gap under the resized group
    int first_below_top = INT_MAX;
    for (const auto& item : m_below_detail)
        first_below_top = (std::min)(first_below_top, item.second);
    const int delta = (first_below_top == INT_MAX) ? 0 : (detail_bottom + DPI(14)) - first_below_top;
    for (const auto& item : m_below_detail)
    {
        CRect rc;
        ::GetWindowRect(item.first, rc);
        ScreenToClient(rc);
        ::SetWindowPos(item.first, nullptr, rc.left, item.second + delta - scroll_y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (m_scroll_enable)
    {
        CRect rc_client;
        GetClientRect(rc_client);
        SetScrollbarInfo(rc_client.Height(), (std::max)(GetContentHeight(), DPI(40)) - 1);
    }
    Invalidate();
}

void CRingsSettingsDlg::LoadDetail()
{
    KillTimer(TIMER_EDIT);
    m_pending_edit = 0;
    RingGroupConfig group;
    const bool has_group = GetCurrentGroup(group);
    const UINT common[]{ IDC_RING_LABEL_STATIC, IDC_RING_LABEL_EDIT, IDC_RING_COLOR_LABEL_STATIC, IDC_RING_COLOR_STATIC, IDC_RING_CUSTOM_COLOR_CHECK };
    for (UINT id : common)
        EnableDlgCtrl(id, has_group);
    m_color_static.EnableWindow(has_group);
    if (!has_group)
    {
        ShowPanel(Panel::NONE);
        SetDlgItemText(IDC_RING_NOTE_STATIC, _T(""));
        return;
    }
    m_loading++;
    const CString default_label = CRingEngine::Instance().GetDefaultLabel(m_group).c_str();
    const CString name = group.label.empty() ? default_label : CString(group.label.c_str());
    SetDlgItemText(IDC_RING_DETAIL_GROUP, CCommon::LoadTextFormat(IDS_RINGS_DETAILS_FMT, { name }));
    SetDlgItemText(IDC_RING_LABEL_EDIT, group.label.c_str());
    SendDlgItemMessage(IDC_RING_LABEL_EDIT, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(default_label.GetString()));
    m_color_static.SetFillColor(EffectiveColor(group));
    CheckDlgButton(IDC_RING_CUSTOM_COLOR_CHECK, group.custom_color ? BST_CHECKED : BST_UNCHECKED);

    if (UsesSensorPanel(group.kind))
    {
        ShowPanel(Panel::SENSOR);
        m_filter_combo.SetCurSel(-1);
        FillFilterCombo(group);
        FillSourceCombos(group);
        UpdateRangeControls(group);
        m_decimals_combo.SetCurSel((std::max)(0, (std::min)(4, group.decimals + 1)));
        CheckDlgButton(IDC_RING_REACTIVE_CHECK, group.reactive ? BST_CHECKED : BST_UNCHECKED);
    }
    else if (group.kind == RingKind::FAN)
    {
        ShowPanel(Panel::FAN);
        FillFansList(group, true);
        m_fan_mode_combo.SetCurSel(group.fan_mode == RingFanMode::DUTY ? 1 : (group.fan_mode == RingFanMode::NONE ? 2 : 0));
        CheckRadioButton(IDC_RING_FAN_AUTO_RADIO, IDC_RING_FAN_CUSTOM_RADIO, group.custom_range ? IDC_RING_FAN_CUSTOM_RADIO : IDC_RING_FAN_AUTO_RADIO);
        UpdateFanTexts(group);
    }
    else if (group.kind == RingKind::NET)
    {
        ShowPanel(Panel::NET);
        UpdateNetControls();
    }
    else
    {
        ShowPanel(Panel::NONE);
    }
    UpdateNote(group);
    m_loading--;
}

void CRingsSettingsDlg::FillFilterCombo(const RingGroupConfig& group)
{
    const int previous = (m_filter_combo.GetCurSel() >= 0) ? static_cast<int>(m_filter_combo.GetItemData(m_filter_combo.GetCurSel())) : -1;
    const std::vector<CatalogSensor> catalog = CRingEngine::Instance().GetCatalog(SourceKindMask(group.kind));
    m_loading++;
    m_filter_combo.ResetContent();
    m_filter_combo.SetItemData(m_filter_combo.AddString(CCommon::LoadText(IDS_RINGS_ALL_TYPES)), static_cast<DWORD_PTR>(-1));
    int select = 0;
    for (SK type : TYPE_ORDER)
    {
        const bool present = std::any_of(catalog.begin(), catalog.end(), [type](const CatalogSensor& sensor) { return TypeMatches(sensor.type, static_cast<int>(type)); });
        if (!present)
            continue;
        const int index = m_filter_combo.AddString(SensorTypeName(type));
        m_filter_combo.SetItemData(index, static_cast<DWORD_PTR>(type));
        if (static_cast<int>(type) == previous)
            select = index;
    }
    m_filter_combo.SetCurSel(select);
    m_loading--;
}

void CRingsSettingsDlg::FillSourceCombos(const RingGroupConfig& group)
{
    const int filter = (m_filter_combo.GetCurSel() >= 0) ? static_cast<int>(m_filter_combo.GetItemData(m_filter_combo.GetCurSel())) : -1;
    std::vector<CatalogSensor> catalog = CRingEngine::Instance().GetCatalog(SourceKindMask(group.kind));
    //The device's own sensors first
    std::stable_partition(catalog.begin(), catalog.end(), [&group](const CatalogSensor& sensor) { return HardwareMatches(group.kind, sensor.hardware_type); });
    const bool sensor_kind = (group.kind == RingKind::SENSOR);
    m_loading++;
    m_source_ids.clear();
    m_source_combo.ResetContent();
    m_source2_combo.ResetContent();
    const CString default_text = sensor_kind ? CCommon::LoadText(IDS_RINGS_NOT_SET) : CCommon::LoadTextFormat(IDS_RINGS_DEFAULT_FMT, { DefaultValueName(group.kind) });
    m_source_combo.SetItemData(m_source_combo.AddString(default_text), static_cast<DWORD_PTR>(-1));
    m_source2_combo.SetItemData(m_source2_combo.AddString(CCommon::LoadText(IDS_RINGS_DEFAULT)), static_cast<DWORD_PTR>(-1));
    m_source2_combo.SetItemData(m_source2_combo.AddString(CCommon::LoadText(IDS_RINGS_HIDDEN)), static_cast<DWORD_PTR>(-2));
#ifndef WITHOUT_TEMPERATURE
    for (const auto& sensor : catalog)
    {
        if (!TypeMatches(sensor.type, filter))
            continue;
        const DWORD_PTR data = m_source_ids.size();
        m_source_ids.push_back(sensor.identifier);
        const CString text = SensorText(sensor, true);
        m_source_combo.SetItemData(m_source_combo.AddString(text), data);
        m_source2_combo.SetItemData(m_source2_combo.AddString(text), data);
    }
#endif
    //Select the current sources (a sensor that is not there right now, or filtered out, keeps an entry of its own)
    auto select = [this](CComboBox2& combo, const std::wstring& id, DWORD_PTR fallback, const std::vector<CatalogSensor>& all)
    {
        if (id.empty())
        {
            for (int i = 0; i < combo.GetCount(); i++)
            {
                if (combo.GetItemData(i) == fallback)
                    combo.SetCurSel(i);
            }
            return;
        }
        for (int i = 0; i < combo.GetCount(); i++)
        {
            const DWORD_PTR data = combo.GetItemData(i);
            if (data < m_source_ids.size() && m_source_ids[data] == id)
            {
                combo.SetCurSel(i);
                return;
            }
        }
        const DWORD_PTR data = m_source_ids.size();
        m_source_ids.push_back(id);
        bool known = false;
        CString text;
        for (const auto& sensor : all)
        {
            if (sensor.identifier == id)
            {
                text = SensorText(sensor, true);
                known = true;
            }
        }
        if (!known)
            text = CCommon::LoadTextFormat(IDS_RINGS_UNAVAILABLE, { id });
        const int index = combo.AddString(text);
        combo.SetItemData(index, data);
        combo.SetCurSel(index);
    };
    const std::vector<CatalogSensor> all = CRingEngine::Instance().GetCatalog();
    select(m_source_combo, group.sources.empty() ? std::wstring() : group.sources.front(), static_cast<DWORD_PTR>(-1), all);
    if (group.source2 == SOURCE_NONE)
        select(m_source2_combo, std::wstring(), static_cast<DWORD_PTR>(-2), all);
    else
        select(m_source2_combo, group.source2, static_cast<DWORD_PTR>(-1), all);

    //Drop-down lists as wide as their longest entry
    auto drop_width = [this](CComboBox2& combo)
    {
        CClientDC dc(&combo);
        CFont* old_font = dc.SelectObject(combo.GetFont());
        int width = 0;
        CString text;
        for (int i = 0; i < combo.GetCount(); i++)
        {
            combo.GetLBText(i, text);
            width = (std::max)(width, static_cast<int>(dc.GetTextExtent(text).cx));
        }
        dc.SelectObject(old_font);
        CRect rect;
        combo.GetWindowRect(rect);
        combo.SetDroppedWidth((std::max)(rect.Width(), (std::min)(width + DPI(28), DPI(640))));
    };
    drop_width(m_source_combo);
    drop_width(m_source2_combo);

    //A SENSOR ring has one value: no second line
    m_source2_combo.EnableWindow(!sensor_kind);
    const bool has_sensors = CRingEngine::Instance().GetCatalogState() == RingSensorState::Found;
    m_filter_combo.EnableWindow(has_sensors);
    m_loading--;
}

void CRingsSettingsDlg::UpdateRangeControls(const RingGroupConfig& group)
{
    //The range and the decimals format a sensor value (the built-in usage rings keep their own 0-100 % scale)
    const bool sensor_value = !group.sources.empty();
    SK type = SK::Other;
    float max_seen = group.max_seen;
    for (const auto& sensor : CRingEngine::Instance().GetCatalog())
    {
        if (sensor_value && sensor.identifier == group.sources.front())
            type = sensor.type;
    }
    RingGroupValue value;
    if (CRingEngine::Instance().GetGroupValue(m_group, value))
    {
        if (value.valid)
            type = value.type;
        max_seen = (std::max)(max_seen, value.max_seen);
    }
    m_loading++;
    CheckRadioButton(IDC_RING_RANGE_AUTO_RADIO, IDC_RING_RANGE_CUSTOM_RADIO, group.custom_range ? IDC_RING_RANGE_CUSTOM_RADIO : IDC_RING_RANGE_AUTO_RADIO);
    float shown_min = group.range_min, shown_max = group.range_max;
    if (!group.custom_range)
    {
        //Show what Auto means for this value
        const bool percent_like = (type == SK::Load || type == SK::Control || type == SK::Level || type == SK::Humidity || type == SK::Temperature);
        shown_min = 0.f;
        shown_max = percent_like ? 100.f : max_seen;
    }
    SetDlgItemText(IDC_RING_RANGE_MIN_EDIT, NumberText(shown_min, 2));
    SetDlgItemText(IDC_RING_RANGE_MAX_EDIT, (shown_max > 0.f || group.custom_range) ? NumberText(shown_max, 2) : CString());
    SetDlgItemText(IDC_RING_RANGE_UNIT_STATIC, RangeUnit(type));
    EnableDlgCtrl(IDC_RING_RANGE_AUTO_RADIO, sensor_value);
    EnableDlgCtrl(IDC_RING_RANGE_CUSTOM_RADIO, sensor_value);
    EnableDlgCtrl(IDC_RING_RANGE_MIN_EDIT, sensor_value && group.custom_range);
    EnableDlgCtrl(IDC_RING_RANGE_MAX_EDIT, sensor_value && group.custom_range);
    m_decimals_combo.EnableWindow(sensor_value);
    m_loading--;
}

void CRingsSettingsDlg::FillFansList(const RingGroupConfig& group, bool rebuild)
{
    const CRingEngine& engine = CRingEngine::Instance();
    const std::vector<FanInfo> fans = engine.GetFans();
    const RingSensorState state = engine.GetFanState();
    const bool any = !fans.empty();
    ShowDlgCtrl(IDC_RING_FANS_LIST, any);
    ShowDlgCtrl(IDC_RING_FANS_EMPTY_STATIC, !any);
    if (!any)
    {
        //"No fan sensors found on this PC" (or why there is no list yet), plus the laptop note
        CString text = CRingEngine::GetStateText(state == RingSensorState::Found ? RingSensorState::NotFound : state, true);
        if (state == RingSensorState::NotFound || state == RingSensorState::Found)
            text += _T("\r\n\r\n") + CCommon::LoadText(IDS_RINGS_FAN_LAPTOP_NOTE);
        SetDlgItemText(IDC_RING_FANS_EMPTY_STATIC, text);
        m_fans_list.DeleteAllItems();
        m_fan_ids.clear();
        return;
    }
    std::vector<std::wstring> ids;
    for (const auto& fan : fans)
        ids.push_back(fan.identifier);
    m_loading++;
    if (rebuild || ids != m_fan_ids)
    {
        m_fans_list.SetRedraw(FALSE);
        m_fans_list.DeleteAllItems();
        for (int i = 0; i < static_cast<int>(fans.size()); i++)
        {
            m_fans_list.InsertItem(i, fans[static_cast<size_t>(i)].name.c_str());
            m_fans_list.SetItemText(i, 1, fans[static_cast<size_t>(i)].hardware_name.c_str());
        }
        m_fans_list.SetRedraw(TRUE);
        m_fan_ids = ids;
    }
    for (int i = 0; i < static_cast<int>(m_fan_ids.size()); i++)
        m_fans_list.SetCheck(i, group.sources.empty() || Contains(group.sources, m_fan_ids[static_cast<size_t>(i)]));
    m_loading--;
}

void CRingsSettingsDlg::UpdateFanTexts(const RingGroupConfig& group)
{
    const std::vector<FanInfo> fans = CRingEngine::Instance().GetFans();
    float max_rpm = group.max_seen;
    for (int i = 0; i < static_cast<int>(fans.size()) && i < m_fans_list.GetItemCount(); i++)
    {
        const FanInfo& fan = fans[static_cast<size_t>(i)];
        CString text;
        if (fan.stopped)
            text = CCommon::LoadText(IDS_RING_STOPPED);
        else if (fan.rpm.valid)
        {
            text = CCommon::IntToString(static_cast<int>(std::lround(fan.rpm.value)), true) + _T(" RPM");
            if (fan.idle_stop)
                text += CString(_T(" · ")) + CCommon::LoadText(IDS_RING_IDLE_STOP);
        }
        else
            text = _T("—");
        if (fan.duty.valid && !fan.stopped)
            text += CString(_T(" · ")) + NumberText(fan.duty.value, 0) + _T(" %");
        if (m_fans_list.GetItemText(i, 2) != text)
            m_fans_list.SetItemText(i, 2, text);
        if (group.sources.empty() || Contains(group.sources, fan.identifier))
            max_rpm = (std::max)(max_rpm, fan.max_rpm);
    }
    RingGroupValue value;
    if (CRingEngine::Instance().GetGroupValue(m_group, value))
        max_rpm = (std::max)(max_rpm, value.max_seen);
    CString seen;
    if (max_rpm > 0.f)
        seen = CCommon::LoadTextFormat(IDS_RINGS_HIGHEST_SEEN_FMT, { CCommon::IntToString(static_cast<int>(std::lround(max_rpm)), true) });
    CString old_seen;
    GetDlgItemText(IDC_RING_FAN_SEEN_STATIC, old_seen);
    if (old_seen != seen)
        SetDlgItemText(IDC_RING_FAN_SEEN_STATIC, seen);
    //Full at: the custom RPM, else the highest seen (Auto)
    const bool speed_ring = (group.fan_mode == RingFanMode::SPEED);
    if (GetFocus() != GetDlgItem(IDC_RING_FAN_MAX_EDIT) && m_pending_edit != IDC_RING_FAN_MAX_EDIT)
    {
        const int full = static_cast<int>(std::lround(group.custom_range ? group.range_max : max_rpm));
        CString text = (full > 0) ? CString(std::to_wstring(full).c_str()) : CString();
        CString old_text;
        GetDlgItemText(IDC_RING_FAN_MAX_EDIT, old_text);
        if (old_text != text)
        {
            m_loading++;
            SetDlgItemText(IDC_RING_FAN_MAX_EDIT, text);
            m_loading--;
        }
    }
    EnableDlgCtrl(IDC_RING_FAN_AUTO_RADIO, speed_ring);
    EnableDlgCtrl(IDC_RING_FAN_CUSTOM_RADIO, speed_ring);
    EnableDlgCtrl(IDC_RING_FAN_MAX_EDIT, speed_ring && group.custom_range);
}

void CRingsSettingsDlg::UpdateNetControls()
{
    const unsigned __int64 bytes = theApp.m_taskbar_data.net_ring_full_scale;
    int preset = NET_PRESET_CUSTOM;
    for (int i = 0; i < NET_PRESET_COUNT; i++)
    {
        if (NET_PRESETS[i] == bytes)
            preset = i;
    }
    if (m_net_preset_combo.GetCurSel() == NET_PRESET_CUSTOM && bytes != 0)
        preset = NET_PRESET_CUSTOM;     //keep "Custom" while a custom value happens to equal a preset
    m_loading++;
    m_net_preset_combo.SetCurSel(preset);
    if (m_pending_edit != IDC_RING_NET_VALUE_EDIT)
    {
        //MB/s when it is a whole number of MB/s (or not a whole number of Mbit/s), else Mbit/s
        const bool mbit = (bytes != 0 && bytes % BYTES_PER_MB != 0 && bytes % BYTES_PER_MBIT == 0);
        m_net_unit_combo.SetCurSel(mbit ? NET_UNIT_MBIT : NET_UNIT_MB);
        const double value = (bytes == 0) ? 0.0 : static_cast<double>(bytes) / (mbit ? BYTES_PER_MBIT : BYTES_PER_MB);
        SetDlgItemText(IDC_RING_NET_VALUE_EDIT, bytes == 0 ? CString() : NumberText(value, 2));
    }
    const bool custom = (preset == NET_PRESET_CUSTOM);
    EnableDlgCtrl(IDC_RING_NET_VALUE_EDIT, custom);
    m_net_unit_combo.EnableWindow(custom);
    m_loading--;
    //The link speed Auto uses
    CString link;
    if (theApp.m_link_rx_bps > 0 || theApp.m_link_tx_bps > 0)
        link = CCommon::LoadTextFormat(IDS_RINGS_LINK_NOW, { BitsText(theApp.m_link_rx_bps), BitsText(theApp.m_link_tx_bps) });
    else
        link = CCommon::LoadText(IDS_RINGS_LINK_UNKNOWN);
    CString old_link;
    GetDlgItemText(IDC_RING_NET_LINK_STATIC, old_link);
    if (old_link != link)
        SetDlgItemText(IDC_RING_NET_LINK_STATIC, link);
}

void CRingsSettingsDlg::UpdateNote(const RingGroupConfig& group)
{
    CString note;
    if (IsBuiltin(group.kind) && !HasDisplayedItem(group.kind))
        note = CCommon::LoadText(IDS_RINGS_NOTE_NO_ITEMS);
    else if (group.kind == RingKind::TODAY)
        note = CCommon::LoadText(IDS_RINGS_NOTE_TODAY);
    else if (m_panel == Panel::SENSOR)
    {
        const RingSensorState state = CRingEngine::Instance().GetCatalogState();
        if (state != RingSensorState::Found)
            note = CRingEngine::GetStateText(state, false);
        else if (group.kind != RingKind::SENSOR && group.sources.empty())
            note = CCommon::LoadText(IDS_RINGS_NOTE_SENSOR_ONLY);
    }
    else if (m_panel == Panel::FAN)
    {
        //Fans were found, but none on the mainboard: its SuperIO chip needs the driver
        const std::vector<FanInfo> fans = CRingEngine::Instance().GetFans();
        const bool board_fan = std::any_of(fans.begin(), fans.end(), [](const FanInfo& fan)
            { return fan.hardware_type == HK::SuperIO || fan.hardware_type == HK::Motherboard || fan.hardware_type == HK::EmbeddedController; });
        if (!fans.empty() && !board_fan)
            note = CCommon::LoadText(IDS_RING_FANS_NEED_DRIVER);
    }
    CString old_note;
    GetDlgItemText(IDC_RING_NOTE_STATIC, old_note);
    if (old_note != note)
    {
        SetDlgItemText(IDC_RING_NOTE_STATIC, note);
        FitDetailGroup();
    }
}

void CRingsSettingsDlg::ApplyGroup(const RingGroupConfig& group, bool refresh_detail)
{
    if (m_group < 0)
        return;
    CRingEngine::Instance().SetGroup(m_group, group);       //relayouts and redraws the taskbar (live preview)
    MarkChanged();
    RefreshList();
    if (refresh_detail)
        LoadDetail();
}

void CRingsSettingsDlg::OnEnChangeDebounced(UINT id)
{
    if (m_loading > 0)
        return;
    if (m_pending_edit != 0 && m_pending_edit != id)
        ApplyPendingEdit();
    m_pending_edit = id;
    SetTimer(TIMER_EDIT, EDIT_DELAY_MS, nullptr);
}

void CRingsSettingsDlg::ApplyPendingEdit()
{
    KillTimer(TIMER_EDIT);
    const UINT id = m_pending_edit;
    m_pending_edit = 0;
    if (id == 0)
        return;
    if (id == IDC_RING_NET_VALUE_EDIT)
    {
        CString text;
        GetDlgItemText(id, text);
        const double value = _wtof(Trimmed(text));
        if (value > 0.0 && value < 1e7)
        {
            const unsigned __int64 unit = (m_net_unit_combo.GetCurSel() == NET_UNIT_MBIT) ? BYTES_PER_MBIT : BYTES_PER_MB;
            SetNetFullScale(static_cast<unsigned __int64>(std::llround(value * static_cast<double>(unit))));
        }
        return;
    }
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    switch (id)
    {
    case IDC_RING_LABEL_EDIT:
    {
        CString text;
        GetDlgItemText(id, text);
        text = Trimmed(text);
        if (group.label == text.GetString())
            return;
        group.label = text.GetString();
        ApplyGroup(group);
        const CString name = group.label.empty() ? CString(CRingEngine::Instance().GetDefaultLabel(m_group).c_str()) : CString(group.label.c_str());
        SetDlgItemText(IDC_RING_DETAIL_GROUP, CCommon::LoadTextFormat(IDS_RINGS_DETAILS_FMT, { name }));
        break;
    }
    case IDC_RING_RANGE_MIN_EDIT: case IDC_RING_RANGE_MAX_EDIT:
    {
        CString min_text, max_text;
        GetDlgItemText(IDC_RING_RANGE_MIN_EDIT, min_text);
        GetDlgItemText(IDC_RING_RANGE_MAX_EDIT, max_text);
        const float min_value = static_cast<float>(_wtof(Trimmed(min_text)));
        const float max_value = static_cast<float>(_wtof(Trimmed(max_text)));
        if (max_value > min_value && (!group.custom_range || group.range_min != min_value || group.range_max != max_value))
        {
            group.custom_range = true;
            group.range_min = min_value;
            group.range_max = max_value;
            ApplyGroup(group);
        }
        break;
    }
    case IDC_RING_FAN_MAX_EDIT:
    {
        CString text;
        GetDlgItemText(id, text);
        const int rpm = _wtoi(Trimmed(text));
        if (rpm > 0 && (!group.custom_range || group.range_max != static_cast<float>(rpm) || group.range_min != 0.f))
        {
            group.custom_range = true;
            group.range_min = 0.f;
            group.range_max = static_cast<float>(rpm);
            ApplyGroup(group);
        }
        break;
    }
    default:
        break;
    }
}

bool CRingsSettingsDlg::PickColor()
{
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return false;
    CMFCColorDialogEx dlg(EffectiveColor(group), 0, this);
    if (dlg.DoModal() != IDOK)
        return false;
    group.custom_color = true;
    group.color = dlg.GetColor();
    ApplyGroup(group);
    m_color_static.SetFillColor(group.color);
    CheckDlgButton(IDC_RING_CUSTOM_COLOR_CHECK, BST_CHECKED);
    return true;
}

void CRingsSettingsDlg::OnBnClickedCustomColor()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    if (IsDlgButtonChecked(IDC_RING_CUSTOM_COLOR_CHECK) == BST_CHECKED)
    {
        if (!PickColor())
            CheckDlgButton(IDC_RING_CUSTOM_COLOR_CHECK, BST_UNCHECKED);
    }
    else if (group.custom_color)
    {
        group.custom_color = false;
        ApplyGroup(group);
        m_color_static.SetFillColor(EffectiveColor(group));
    }
}

LRESULT CRingsSettingsDlg::OnStaticClicked(WPARAM wParam, LPARAM)
{
    CWnd* pCtrl = reinterpret_cast<CWnd*>(wParam);
    if (pCtrl != nullptr && pCtrl->GetSafeHwnd() == m_color_static.GetSafeHwnd())
        PickColor();
    return 0;
}

void CRingsSettingsDlg::OnCbnSelchangeFilter()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (GetCurrentGroup(group))
        FillSourceCombos(group);
}

void CRingsSettingsDlg::OnCbnSelchangeSource()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    const int sel = m_source_combo.GetCurSel();
    if (!GetCurrentGroup(group) || sel < 0)
        return;
    const DWORD_PTR data = m_source_combo.GetItemData(sel);
    group.sources.clear();
    if (data < m_source_ids.size())
        group.sources.push_back(m_source_ids[data]);
    if (group.custom_range)
        group.custom_range = false;     //a range typed for another value would not fit
    ApplyGroup(group);
    m_loading++;
    UpdateRangeControls(group);
    UpdateNote(group);
    const CString default_label = CRingEngine::Instance().GetDefaultLabel(m_group).c_str();
    SendDlgItemMessage(IDC_RING_LABEL_EDIT, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(default_label.GetString()));
    m_loading--;
}

void CRingsSettingsDlg::OnCbnSelchangeSource2()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    const int sel = m_source2_combo.GetCurSel();
    if (!GetCurrentGroup(group) || sel < 0)
        return;
    const DWORD_PTR data = m_source2_combo.GetItemData(sel);
    if (data == static_cast<DWORD_PTR>(-2))
        group.source2 = SOURCE_NONE;
    else if (data < m_source_ids.size())
        group.source2 = m_source_ids[data];
    else
        group.source2.clear();
    ApplyGroup(group);
}

void CRingsSettingsDlg::OnBnClickedRange()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    const bool custom = (IsDlgButtonChecked(IDC_RING_RANGE_CUSTOM_RADIO) == BST_CHECKED);
    if (custom == group.custom_range)
        return;
    if (custom)
    {
        //Start from what Auto showed
        CString min_text, max_text;
        GetDlgItemText(IDC_RING_RANGE_MIN_EDIT, min_text);
        GetDlgItemText(IDC_RING_RANGE_MAX_EDIT, max_text);
        const float min_value = static_cast<float>(_wtof(min_text));
        float max_value = static_cast<float>(_wtof(max_text));
        if (max_value <= min_value)
            max_value = min_value + 100.f;
        group.range_min = min_value;
        group.range_max = max_value;
    }
    group.custom_range = custom;
    ApplyGroup(group);
    UpdateRangeControls(group);
    if (custom)
        GetDlgItem(IDC_RING_RANGE_MAX_EDIT)->SetFocus();
}

void CRingsSettingsDlg::OnCbnSelchangeDecimals()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    group.decimals = m_decimals_combo.GetCurSel() - 1;
    ApplyGroup(group);
}

void CRingsSettingsDlg::OnBnClickedReactive()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    group.reactive = (IsDlgButtonChecked(IDC_RING_REACTIVE_CHECK) == BST_CHECKED);
    ApplyGroup(group);
}

void CRingsSettingsDlg::OnLvnItemchangedFansList(NMHDR* pNMHDR, LRESULT* pResult)
{
    LPNMLISTVIEW pNMLV = reinterpret_cast<LPNMLISTVIEW>(pNMHDR);
    *pResult = 0;
    if (m_loading > 0 || (pNMLV->uChanged & LVIF_STATE) == 0 || pNMLV->iItem < 0 || pNMLV->iItem >= static_cast<int>(m_fan_ids.size()))
        return;
    const UINT old_check = pNMLV->uOldState & LVIS_STATEIMAGEMASK;
    const UINT new_check = pNMLV->uNewState & LVIS_STATEIMAGEMASK;
    if (old_check == 0 || new_check == 0 || old_check == new_check)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    //The ticked fans; fans chosen before that are not there right now stay chosen
    std::vector<std::wstring> sources;
    bool all = true;
    for (int i = 0; i < static_cast<int>(m_fan_ids.size()); i++)
    {
        if (m_fans_list.GetCheck(i))
            sources.push_back(m_fan_ids[static_cast<size_t>(i)]);
        else
            all = false;
    }
    std::vector<std::wstring> missing;
    for (const auto& id : group.sources)
    {
        if (!Contains(m_fan_ids, id))
            missing.push_back(id);
    }
    if (sources.empty() && missing.empty())
    {
        //At least one fan: a FAN ring without fans is removed instead
        m_loading++;
        m_fans_list.SetCheck(pNMLV->iItem, TRUE);
        m_loading--;
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (all && missing.empty())
        sources.clear();        //every fan (also fans found later)
    else
        sources.insert(sources.end(), missing.begin(), missing.end());
    group.sources = sources;
    ApplyGroup(group);
    UpdateFanTexts(group);
}

void CRingsSettingsDlg::OnCbnSelchangeFanMode()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    const int sel = m_fan_mode_combo.GetCurSel();
    group.fan_mode = (sel == 1 ? RingFanMode::DUTY : (sel == 2 ? RingFanMode::NONE : RingFanMode::SPEED));
    ApplyGroup(group);
    UpdateFanTexts(group);
}

void CRingsSettingsDlg::OnBnClickedFanRange()
{
    if (m_loading > 0)
        return;
    RingGroupConfig group;
    if (!GetCurrentGroup(group))
        return;
    const bool custom = (IsDlgButtonChecked(IDC_RING_FAN_CUSTOM_RADIO) == BST_CHECKED);
    if (custom == group.custom_range)
        return;
    group.custom_range = custom;
    if (custom)
    {
        CString text;
        GetDlgItemText(IDC_RING_FAN_MAX_EDIT, text);
        int rpm = _wtoi(text);
        if (rpm <= 0)
            rpm = 2000;
        group.range_min = 0.f;
        group.range_max = static_cast<float>(rpm);
    }
    ApplyGroup(group);
    UpdateFanTexts(group);
    if (custom)
        GetDlgItem(IDC_RING_FAN_MAX_EDIT)->SetFocus();
}

void CRingsSettingsDlg::SetNetFullScale(unsigned __int64 bytes)
{
    if (theApp.m_taskbar_data.net_ring_full_scale == bytes)
        return;
    theApp.m_taskbar_data.net_ring_full_scale = bytes;
    if (m_taskbar_data != nullptr)
        m_taskbar_data->net_ring_full_scale = bytes;
    MarkChanged();
    RedrawTaskbar();
    RefreshList();
}

void CRingsSettingsDlg::OnCbnSelchangeNetPreset()
{
    if (m_loading > 0)
        return;
    const int sel = m_net_preset_combo.GetCurSel();
    if (sel >= 0 && sel < NET_PRESET_COUNT)
    {
        KillTimer(TIMER_EDIT);
        m_pending_edit = 0;
        SetNetFullScale(NET_PRESETS[sel]);
        UpdateNetControls();
    }
    else if (sel == NET_PRESET_CUSTOM)
    {
        //Custom: start from the current full speed (Auto: the link speed, else 1 Gbit/s)
        unsigned __int64 bytes = theApp.m_taskbar_data.net_ring_full_scale;
        if (bytes == 0)
            bytes = (theApp.m_link_rx_bps > 0) ? theApp.m_link_rx_bps / 8 : NET_PRESETS[2];
        SetNetFullScale(bytes);
        UpdateNetControls();
        GetDlgItem(IDC_RING_NET_VALUE_EDIT)->SetFocus();
        static_cast<CEdit*>(GetDlgItem(IDC_RING_NET_VALUE_EDIT))->SetSel(0, -1);
    }
}

void CRingsSettingsDlg::OnCbnSelchangeNetUnit()
{
    if (m_loading > 0)
        return;
    //Same speed in the other unit
    KillTimer(TIMER_EDIT);
    m_pending_edit = 0;
    const unsigned __int64 bytes = theApp.m_taskbar_data.net_ring_full_scale;
    const bool mbit = (m_net_unit_combo.GetCurSel() == NET_UNIT_MBIT);
    m_loading++;
    SetDlgItemText(IDC_RING_NET_VALUE_EDIT, bytes == 0 ? CString() : NumberText(static_cast<double>(bytes) / (mbit ? BYTES_PER_MBIT : BYTES_PER_MB), 2));
    m_loading--;
}

void CRingsSettingsDlg::SetFahrenheit(bool fahrenheit)
{
    if (CRingEngine::IsFahrenheit() == fahrenheit)
        return;
    CRingEngine::Instance().SetFahrenheit(fahrenheit);      //redraws the taskbar
    if (m_general_data != nullptr)
        m_general_data->temperature_fahrenheit = fahrenheit;
    MarkChanged();
    RefreshList();
    LoadDetail();           //the sensor lists show temperatures in the unit
}

void CRingsSettingsDlg::OnBnClickedTempUnit()
{
    if (m_loading > 0)
        return;
    SetFahrenheit(IsDlgButtonChecked(IDC_TEMP_UNIT_F_RADIO) == BST_CHECKED);
}

/////////////////////////////////////////////////////////////////////////////
// Export / import / reset all

void CRingsSettingsDlg::OnBnClickedExport()
{
    ApplyPendingEdit();
    CFileDialogEx dlg(FALSE, L"ini", CCommon::LoadText(IDS_RINGS_FILE_FILTER));
    if (dlg.DoModal(m_hWnd) != IDOK)
        return;
    if (CRingEngine::Instance().ExportSettings(dlg.GetPathName()))
    {
        if (m_changed)
            m_config_written = true;
    }
    else
    {
        CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_RINGS_EXPORT_FAILED), MB_ICONWARNING | MB_OK);
    }
}

void CRingsSettingsDlg::OnBnClickedImport()
{
    ApplyPendingEdit();
    CFileDialogEx dlg(TRUE, L"ini", CCommon::LoadText(IDS_RINGS_FILE_FILTER));
    if (dlg.DoModal(m_hWnd) != IDOK)
        return;
    if (CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_RINGS_IMPORT_CONFIRM), MB_ICONQUESTION | MB_YESNO) != IDYES)
        return;
    bool restart_needed = false;
    if (!CRingEngine::Instance().ImportSettings(dlg.GetPathName(), restart_needed))
    {
        CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_RINGS_IMPORT_FAILED), MB_ICONWARNING | MB_OK);
        return;
    }
    //config.ini was replaced and reloaded: the options dialog's copies are out of date, close it without applying them
    m_imported = true;
    CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_RINGS_IMPORT_DONE), MB_ICONINFORMATION | MB_OK);
    CWnd* options = GetParentWindow();
    if (options != nullptr)
        options->PostMessage(WM_COMMAND, IDCANCEL);
}

void CRingsSettingsDlg::OnBnClickedResetAll()
{
    if (CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_RINGS_RESET_ALL_CONFIRM), MB_ICONQUESTION | MB_YESNO) != IDYES)
        return;
    KillTimer(TIMER_EDIT);
    m_pending_edit = 0;
    CRingEngine::Instance().ResetAll();
    MarkChanged();
    SetNetFullScale(0);
    SetFahrenheit(false);
    m_loading++;
    CheckRadioButton(IDC_TEMP_UNIT_C_RADIO, IDC_TEMP_UNIT_F_RADIO, IDC_TEMP_UNIT_C_RADIO);
    m_loading--;
    m_group = -1;
    RefreshList(0);
}

/////////////////////////////////////////////////////////////////////////////
// Live values

void CRingsSettingsDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == TIMER_EDIT)
    {
        ApplyPendingEdit();
        return;
    }
    if (nIDEvent == TIMER_LIVE)
    {
        OnLiveTimer();
        return;
    }
    CTabDlg::OnTimer(nIDEvent);
}

void CRingsSettingsDlg::OnLiveTimer()
{
    if (!IsWindowVisible())
        return;
    const CRingEngine& engine = CRingEngine::Instance();
    const RingSensorState catalog_state = engine.GetCatalogState();
    const size_t catalog_size = engine.GetCatalog().size();
    const RingSensorState fan_state = engine.GetFanState();
    const bool catalog_changed = (catalog_state != m_catalog_state || catalog_size != m_catalog_size || fan_state != m_fan_state);
    m_catalog_state = catalog_state;
    m_catalog_size = catalog_size;
    m_fan_state = fan_state;
    RingGroupConfig group;
    const bool has_group = GetCurrentGroup(group);
    if (catalog_changed)
    {
        RefreshList();      //sensor names, default labels
        if (has_group && m_panel == Panel::SENSOR && !m_source_combo.GetDroppedState() && !m_source2_combo.GetDroppedState()
            && !m_filter_combo.GetDroppedState())
        {
            m_loading++;
            FillFilterCombo(group);
            FillSourceCombos(group);
            UpdateRangeControls(group);
            m_loading--;
        }
    }
    if (!has_group)
        return;
    if (m_panel == Panel::FAN)
    {
        FillFansList(group, false);
        UpdateFanTexts(group);
    }
    else if (m_panel == Panel::NET)
    {
        if (!m_net_preset_combo.GetDroppedState() && !m_net_unit_combo.GetDroppedState())
            UpdateNetControls();
    }
    UpdateNote(group);
}
