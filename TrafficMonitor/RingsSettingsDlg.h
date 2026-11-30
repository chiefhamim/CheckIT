// RingsSettingsDlg.h: Options > "Rings & Layout": the ring model of the modern taskbar styles (CRingEngine).
//
// Every change applies to the taskbar at once (live preview through CRingEngine, which relayouts the taskbar).
// OK / Apply keep it (the options dialog saves config.ini); Cancel puts back the state the page opened with (or the
// state of the last Apply). Settings the other pages own (net_ring_full_scale and the displayed items of the taskbar
// page, the temperature unit of the general page) are mirrored into those pages' data, so OK / Apply copying the
// pages' data into theApp keeps them.
#pragma once
#include "TabDlg.h"
#include "ColorStatic.h"
#include "ComboBox2.h"
#include "CommonData.h"
#include "CheckitRings.h"

class CRingsSettingsDlg : public CTabDlg
{
    DECLARE_DYNAMIC(CRingsSettingsDlg)

public:
    CRingsSettingsDlg(CWnd* pParent = NULL);
    virtual ~CRingsSettingsDlg();

    // The other pages' data this page also writes (call before Create)
    void SetLinkedData(TaskBarSettingData* taskbar_data, GeneralSettingData* general_data);
    // Cancel: undo the live preview (nothing to do after an import, which replaced config.ini)
    void RestoreOnCancel();
    // Apply the edit box that is still waiting for its typing pause (before OK / Apply)
    void ApplyPendingEdit();
    virtual void OnSettingsApplied() override;
    virtual void OnOK() override;

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_RINGS_SETTINGS_DIALOG };
#endif

protected:
    struct Snapshot
    {
        RingSettings rings;
        bool configured{};
        bool fahrenheit{};
        unsigned __int64 net_full_scale{};
        DisplayItemSet display_items;
    };
    enum class Panel { NONE, SENSOR, FAN, NET };

    // Controls
    CListCtrl m_rings_list;
    CListCtrl m_fans_list;
    CImageList m_swatches;
    CColorStatic m_color_static;
    CComboBox2 m_filter_combo;
    CComboBox2 m_source_combo;
    CComboBox2 m_source2_combo;
    CComboBox2 m_decimals_combo;
    CComboBox2 m_fan_mode_combo;
    CComboBox2 m_net_preset_combo;
    CComboBox2 m_net_unit_combo;

    // State
    TaskBarSettingData* m_taskbar_data{};
    GeneralSettingData* m_general_data{};
    Snapshot m_original;
    bool m_changed{};               // the preview differs from m_original (something was changed on this page)
    bool m_config_written{};        // config.ini was written with the preview (export)
    bool m_imported{};
    int m_loading{};                // > 0: controls are being filled, ignore their notifications
    std::vector<int> m_row_group;   // list row -> group index
    int m_group{ -1 };              // selected group index
    Panel m_panel{ Panel::NONE };
    std::vector<std::wstring> m_source_ids;     // source combos: item data -> sensor identifier
    std::vector<std::wstring> m_fan_ids;        // fans list rows
    std::vector<CatalogSensor> m_add_menu_sensors;
    size_t m_catalog_size{};
    RingSensorState m_catalog_state{ RingSensorState::Unknown };
    RingSensorState m_fan_state{ RingSensorState::Unknown };
    UINT m_pending_edit{};          // the edit control whose change is waiting for the debounce timer
    int m_detail_orig_bottom{};
    int m_note_orig_height{};
    std::vector<std::pair<HWND, int>> m_below_detail;   // controls below IDC_RING_DETAIL_GROUP and their unscrolled top

    // Helpers
    void TakeSnapshot();
    void MarkChanged() { m_changed = true; }
    bool IsLight() const;
    COLORREF EffectiveColor(const RingGroupConfig& group) const;
    static bool HasDisplayedItem(RingKind kind);
    static std::vector<DisplayItem> ItemsOfKind(RingKind kind);
    static unsigned int SourceKindMask(RingKind kind);
    static bool HardwareMatches(RingKind kind, RingHardwareKind hardware);
    static CString SensorTypeName(RingSensorKind type);
    CString SensorText(const CatalogSensor& sensor, bool with_value) const;
    CString FindSensorName(const std::wstring& identifier, const std::vector<CatalogSensor>& catalog) const;
    CString PrimaryText(int index, const RingGroupConfig& group, const std::vector<CatalogSensor>& catalog) const;
    CString SecondText(const RingGroupConfig& group, const std::vector<CatalogSensor>& catalog) const;
    CString NetFullScaleText(unsigned __int64 bytes) const;
    static CString BitsText(ULONG64 bits);

    void RefreshList(int select_group = -2);    // -2: keep the selection
    void UpdateColumnWidths();
    void LoadDetail();
    void ShowPanel(Panel panel);
    void FitDetailGroup();
    void FillFilterCombo(const RingGroupConfig& group);
    void FillSourceCombos(const RingGroupConfig& group);
    void FillFansList(const RingGroupConfig& group, bool rebuild);
    void UpdateFanTexts(const RingGroupConfig& group);
    void UpdateRangeControls(const RingGroupConfig& group);
    void UpdateNetControls();
    void UpdateNote(const RingGroupConfig& group);
    void UpdateButtons();
    bool GetCurrentGroup(RingGroupConfig& group) const;
    void ApplyGroup(const RingGroupConfig& group, bool refresh_detail = false);
    void SetGroupEnabled(int group_index, bool enabled);
    void SetNetFullScale(unsigned __int64 bytes);
    void SetFahrenheit(bool fahrenheit);
    static void RedrawTaskbar();
    bool PickColor();
    void OnLiveTimer();

    // Layout (InitializeControls only: measures the translated texts)
    int MeasureCtrl(UINT id, int extra);
    void PlaceCtrl(UINT id, int x, int width);
    int AlignRow(UINT label_id, int column_x, const std::vector<std::pair<UINT, int>>& controls, int right);

    virtual void SetControlMouseWheelEnable(bool enable) override;
    virtual bool InitializeControls() override;
    virtual void DoDataExchange(CDataExchange* pDX);

    DECLARE_MESSAGE_MAP()
public:
    virtual BOOL OnInitDialog();
    afx_msg void OnDestroy();
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    afx_msg LRESULT OnColumnWidths(WPARAM wParam, LPARAM lParam);
    afx_msg void OnLvnItemchangedRingsList(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLvnItemchangedFansList(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnBnClickedMoveUp();
    afx_msg void OnBnClickedMoveDown();
    afx_msg void OnBnClickedAdd();
    afx_msg void OnBnClickedRemove();
    afx_msg void OnBnClickedReset();
    afx_msg void OnEnChangeDebounced(UINT id);
    afx_msg void OnBnClickedCustomColor();
    afx_msg LRESULT OnStaticClicked(WPARAM wParam, LPARAM lParam);
    afx_msg void OnCbnSelchangeFilter();
    afx_msg void OnCbnSelchangeSource();
    afx_msg void OnCbnSelchangeSource2();
    afx_msg void OnBnClickedRange();
    afx_msg void OnCbnSelchangeDecimals();
    afx_msg void OnBnClickedReactive();
    afx_msg void OnCbnSelchangeFanMode();
    afx_msg void OnBnClickedFanRange();
    afx_msg void OnCbnSelchangeNetPreset();
    afx_msg void OnCbnSelchangeNetUnit();
    afx_msg void OnBnClickedTempUnit();
    afx_msg void OnBnClickedExport();
    afx_msg void OnBnClickedImport();
    afx_msg void OnBnClickedResetAll();
};
