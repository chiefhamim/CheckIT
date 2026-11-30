#pragma once
#include "Common.h"
#include "afxwin.h"
#include "DrawCommon.h"
#include "TaskBarDlgDrawCommon.h"
#include "TrafficMonitor.h"
#include "IniHelper.h"
#include "CommonData.h"
#include "TaskbarItemOrderHelper.h"
#include "SupportedRenderEnums.h"
#include "UiaMetricsProvider.h"
#include "TaskBarModernLayout.h"
#include <list>
#include <deque>

// CTaskBarDlg 对话框
#define TASKBAR_WND_HEIGHT DPI(32)				//任务栏窗口的高度
#define WM_TASKBAR_MENU_POPED_UP (WM_USER + 1004)		//定义任务栏窗口右键菜单弹出时发出的消息
//#define TASKBAR_GRAPH_MAX_LEN 600						//历史数据存储最大长度
#define TASKBAR_GRAPH_STEP 5							//几秒钟画一条线

class CTaskBarDlg : public CDialogEx
{
    DECLARE_DYNAMIC(CTaskBarDlg)

public:
    CTaskBarDlg(CWnd* pParent = NULL);   // 标准构造函数
    virtual ~CTaskBarDlg();

    CToolTipCtrl m_tool_tips;

    void ShowInfo(CDC* pDC); 	//将信息绘制到控件上
    void TryDrawStatusBar(IDrawCommon& drawer, const CRect& rect_bar, int usage_percent); //绘制CPU/内存状态条

    void TryDrawGraph(IDrawCommon& drawer, const CRect& value_rect, CommonDisplayItem item_type);		// 绘制CPU/内存动态图

    bool AdjustWindowPos(bool force_adjust = false);	//设置窗口在任务栏中的位置（如果force_adjust为true，则会强制调整一次任务栏窗口的位置）
    void ApplyWindowTransparentColor();

    //bool IsTaskbarChanged();

    void WidthChanged();    //调用此函数通知任务栏窗口宽度改变以强制调整一次任务栏窗口位置

    //获取用于检查DPI的矩形区域
    const CRect& GetRectForDpiCheck() const;

    UINT GetDPI() const;
    void SetDPI(UINT dpi);
    UINT DPI(UINT pixel) const;
    int DPI(int pixel) const;
    LONG DPI(LONG pixel) const;
    void DPI(CRect& rect) const;

    //下面的类定义可以看做函数定义，避免模板函数不同实例化导致静态变量不同。
    // 近似函数声明
    // template <class HanlderFunc>
    // CheckWindowMonitorDPIAndHandle(CTaskBarDlg& ref_taskbar_window, HanlderFunc handler)
    static class ClassCheckWindowMonitorDPIAndHandle
    {
    public:
        template <class HandlerFunc>
        void operator()(CTaskBarDlg& ref_taskbar_window, HandlerFunc handler)
        {
            bool rtn = theApp.DPIFromRect(ref_taskbar_window.GetRectForDpiCheck(), &dpi_x, &dpi_y);
            //只取dpi_x作为程序dpi
            if (rtn && (dpi_x != buffered_dpi_x || dpi_y != buffered_dpi_y))
            {
                //更新缓存的数据
                buffered_dpi_x = dpi_x;
                buffered_dpi_y = dpi_y;
                //调用用户自定义处理方法
                handler(dpi_x, dpi_y);
            }
        }

    private:
        static UINT buffered_dpi_x, buffered_dpi_y;
        static UINT dpi_x, dpi_y;
    } CheckWindowMonitorDPIAndHandle;

    // 对话框数据
#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_TASK_BAR_DIALOG };
#endif

protected:
    virtual void InitTaskbarWnd() = 0;
    virtual void AdjustTaskbarWndPos(bool force_adjust) = 0;
    virtual void ResetTaskbarPos() = 0;
    virtual void CheckTaskbarOnTopOrBottom() = 0;		//检查任务栏是否在屏幕的顶部或底部，并将结果保存在m_taskbar_on_top_or_bottom中
    virtual HWND GetParentHwnd() = 0;
    // The width the window may take without covering the taskbar buttons (px), or -1 when it cannot be told
    virtual int GetAvailableWidth() { return -1; }

    virtual void DoDataExchange(CDataExchange* pDX);    // DDX/DDV 支持

    HWND m_hTaskbar;	//任务栏窗口句柄
    CRect m_rcTaskbar;  //任务栏的矩形区域
    CRect m_rect;		//当前窗口的矩形区域
    int m_window_width{};   //保存计算得到的窗口宽度
    int m_window_height{};  //保存计算得到的宽度高度
    CSupportedRenderEnums m_supported_render_enums{};
    DefaultCLazyConstructableWithInitializer<
        CTaskBarDlgDrawCommonWindowSupport,
        CTaskBarDlgDrawCommonSupport&>
        m_taskbar_draw_common_window_support{[]() -> std::tuple<CTaskBarDlgDrawCommonSupport&>
                                             { return {theApp.m_d2d_taskbar_draw_common_support.Get()}; }}; //提供D2D1绘图支持
    DefaultCLazyConstructableWithInitializer<
        CD2D1DeviceContextWindowSupport,
        CTaskBarDlgDrawCommonSupport&>
        m_d2d1_device_context_support{[]() -> std::tuple<CTaskBarDlgDrawCommonSupport&>
                                      { return {theApp.m_d2d_taskbar_draw_common_support.Get()}; }};

    //任务栏各个部分的宽度
    struct ItemWidth
    {
        int label_width{};      //标签部分宽度
        int value_width{};      //数值部分宽度

        int TotalWidth() const  //总宽度
        {
            return label_width + value_width;
        }

        int MaxWidth() const	//最大宽度
        {
            return max(label_width, value_width);
        }
    };

    struct ItemWidthInfo : public CommonDisplayItem
    {
        ItemWidth item_width;
        bool is_double_line{};  //项目是否占两行

        ItemWidthInfo()
        {}

        ItemWidthInfo(const CommonDisplayItem& item)
            : CommonDisplayItem(item)
        {}
    };

    std::vector<ItemWidthInfo> m_item_widths;   //任务栏窗口实际显示的每个部分的宽度
    std::map<CommonDisplayItem, CRect> m_item_rects;    //任务栏窗口每个部分的矩形区域
    CommonDisplayItem m_clicked_item;           //鼠标点击的任务栏项目

    std::map<CommonDisplayItem, std::list<int>> m_map_history_data;  //保存各项数据历史数据的链表，链表保存按照时间顺序，越靠近头部数据越新
    std::map<CommonDisplayItem, int> m_history_data_count;            //统计添加到历史数据链表的次数

    bool m_connot_insert_to_task_bar{ false };	//如果窗口无法嵌入任务栏，则为true
    bool m_taskbar_on_top_or_bottom{ true };		//如果任务栏在屏幕顶部或底部，则为ture
    int m_error_code{};
    bool m_menu_popuped{ false };               //指示当前是否有菜单处于弹出状态
    bool m_is_secondary_display{ false };       //是否显示在副显示器中
    bool m_is_width_changed{ false };

    UINT m_taskbar_dpi{};//TaskBarDlg自身专用dpi

    CFont m_font;			//字体

    CDC* m_pDC{};		//窗口的DC，用来计算窗口的宽度

    //查找任务栏的句柄
    //is_scendary_display：找到的是否为副显示器的任务栏
    HWND FindTaskbarHandle(bool& is_scendary_display);
    CString GetMouseTipsInfo();		//获取鼠标提示

    void AddHisToList(CommonDisplayItem item_type, int current_usage_percent);		//将当前利用率数值添加进链表

    int CalculateNetspeedPercent(unsigned __int64 net_speed);     //计算网速占网速占用图的最大值的百分比

    //判断一个点在哪个显示项目的区域内，并保存到m_clicked_item。如果返回false，则该点不在任何一个项目的区域内，否则返回true
    bool CheckClickedItem(CPoint point);

    //绘制任务栏窗口中的一个显示项目
    //  drawer: 绘图类的对象
    //  type: 项目的类型
    //  rect: 绘制矩形区域
    //  label_width: 标签区域的宽度
    //  vertical: 如果为true，则标签和数值上下显示
    void DrawDisplayItem(IDrawCommon& drawer, DisplayItem type, CRect rect, int label_width, bool vertical = false);

    //绘制任务栏窗口中的一个插件项目
   //  drawer: 绘图类的对象
   //  item: 插件显示项目的指针
   //  rect: 绘制矩形区域
   //  label_width: 标签区域的宽度
   //  vertical: 如果为true，则标签和数值上下显示
    void DrawPluginItem(IDrawCommon& drawer, IPluginItem* item, CRect rect, int label_width, bool vertical = false);

    void MoveWindow(CRect rect);

    // Draws the window content (the modern style, or the classic items) with `draw` (ShowInfo, the render test)
    void DrawItems(IDrawCommon& draw);

public:
    static void DisableRenderFeatureIfNecessary(CSupportedRenderEnums& ref_supported_render_enums);
    void SetTextFont();
    void ApplySettings();
    void CalculateWindowSize();		//计算窗口每部分的大小，及各个部分的宽度。窗口大小保存到m_window_width和m_window_height中，各部分宽度保存到m_item_widths中，各部分的矩形区域保存到m_item_rects中

    void SetToolTipsTopMost();			//设置鼠标提示置顶
    void UpdateToolTips();
    // Hover card (replaces the plain tooltip): the hovered group, shown after a short rest
    int m_hover_key{ -1 };
    CRect m_hover_rect;
    DetailDevice m_hover_device{};
    int m_hover_group{ -1 };
    bool m_hover_summary{};
    CPoint m_hover_rest{ -10000, -10000 };    // where the cursor came to rest; the hover delay restarts when it moves away
    bool m_hover_tracking{};
    void OnHoverMove(CPoint point);
    void ShowHoverCard();
    void HideHoverCard();

    bool GetCannotInsertToTaskBar() const { return m_connot_insert_to_task_bar; }
    int GetErrorCode() const { return m_error_code; }
    bool IsTasksbarOnTopOrBottom() const { return m_taskbar_on_top_or_bottom; }

    static bool IsItemShow(DisplayItem item);
    static bool IsShowCpuMemory();
    static bool IsShowNetSpeed();

    CommonDisplayItem GetClickedItem() const { return m_clicked_item; }

    //是否允许“任务栏窗口靠近图标而不是任务栏的两侧”选项
    //taskbar_wnd_on_left: 任务栏窗口是否在任务栏左侧
    static bool IsTaskbarCloseToIconEnable(bool taskbar_wnd_on_left);

    DECLARE_MESSAGE_MAP()

public:
    virtual BOOL OnInitDialog();
    virtual void OnCancel();
    afx_msg void OnRButtonUp(UINT nFlags, CPoint point);
    //afx_msg void OnSetBackgroundColor();
    //afx_msg void OnSetTextColor();
    afx_msg void OnInitMenu(CMenu* pMenu);
    virtual BOOL PreTranslateMessage(MSG* pMsg);
    //afx_msg void OnSetFont();
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnLButtonDblClk(UINT nFlags, CPoint point);
    afx_msg void OnTimer(UINT_PTR nIDEvent);
    virtual BOOL OnCommand(WPARAM wParam, LPARAM lParam);
    afx_msg void OnPaint();
    afx_msg void OnClose();
    afx_msg void OnLButtonUp(UINT nFlags, CPoint point);
protected:
    afx_msg LRESULT OnExitmenuloop(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnTabletQuerysystemgesturestatus(WPARAM wParam, LPARAM lParam);
public:
    afx_msg BOOL OnMouseWheel(UINT nFlags, short zDelta, CPoint pt);

    // Accessibility (UI Automation provider, keyboard context menu)
public:
    void BuildUiaItems(std::vector<UiaMetricItem>& items) const;    // collect the displayed items for UI Automation
    void UpdateUiaSnapshot();       // refresh the UI Automation snapshot (only after a client asked for it)
    void AnnounceReadings();        // speak the displayed values through a UIA notification
protected:
    CUiaMetricsRoot* m_uia_root{};
    bool m_menu_from_keyboard{ false };     // the context menu was opened with Shift+F10 / the Menu key
    afx_msg LRESULT OnGetObject(WPARAM wParam, LPARAM lParam);
    afx_msg LRESULT OnCheckitThemeChanged(WPARAM wParam, LPARAM lParam);     // Fluent::ThemeChangedMessage: repaint
    afx_msg void OnContextMenu(CWnd* pWnd, CPoint point);
    afx_msg void OnDestroy();
    afx_msg void OnAnnounceReadings();
    // The Fluent context menu (CheckitMenu.h) is owner-drawn
    afx_msg void OnMeasureItem(int nIDCtl, LPMEASUREITEMSTRUCT lpMeasureItemStruct);
    afx_msg void OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct);
    afx_msg LRESULT OnMenuChar(UINT nChar, UINT nFlags, CMenu* pMenu);

    // "Vivid" design: semibold labels, tabular digits, rounded usage bars and the network sparkline
public:
    void AddSparklineSample();          // record the current up/down speed (once per monitor update)
protected:
    CFont m_label_font;                 // semibold variant of m_font, used to measure the labels Direct2D draws semibold
    std::deque<unsigned __int64> m_sparkline_up;      // recent upload speeds in bytes/s, oldest first
    std::deque<unsigned __int64> m_sparkline_down;    // recent download speeds in bytes/s, oldest first
    std::vector<float> m_sparkline_up_values;         // normalised samples (0..1), reused every frame
    std::vector<float> m_sparkline_down_values;
    CRect m_sparkline_up_rect;          // background area of the upload series (empty when it is not shown)
    CRect m_sparkline_down_rect;        // background area of the download series (empty when it is not shown)
    int m_value_text_ascent{};          // metrics of m_font (set by CalculateWindowSize), to put the usage underline below the baseline
    int m_value_text_height{};

    bool IsD2DRenderer() const;         // Direct2D draws the window (supports semibold labels and tabular digits)
public:
    bool IsTaskbarLight() const;        // the window background (or colour key) is light (the options' ring swatches use it too)
protected:
    bool HasRoundedUsageBar(const CommonDisplayItem& item) const;   // the item shows a rounded usage underline (no extra width)
    COLORREF GetItemAccentColor(const CommonDisplayItem& item) const;
    // Thin rounded usage underline across item_rect, just below the baseline of the value drawn in value_rect
    void DrawRoundedUsageBar(IDrawCommon& drawer, const CRect& item_rect, const CRect& value_rect, int usage_percent, COLORREF color);
    void LayoutNetSparkline();          // background areas of the sparkline inside the network items (end of CalculateWindowSize, no extra size)
    void DrawNetSparkline(IDrawCommon& drawer);
    bool NormalizeSparklineValues();    // fill m_sparkline_up_values / m_sparkline_down_values; false when there is no history

    // Taskbar styles "Tiles", "Rings" and "Capsule" (theApp.m_taskbar_data.taskbar_style, see TaskBarModernLayout.h)
public:
    bool IsModernStyleActive() const { return m_modern_style_active; }
    bool IsModernStyleAvailable() const;    // Direct2D renders the window (the styles fall back to Classic otherwise)
protected:
    struct ModernPluginSlot
    {
        CommonDisplayItem item;
        int label_width{};
        bool double_line{};
    };
    CTaskBarModernLayout m_modern_layout;
    bool m_modern_style_active{};           // the current layout is a non-classic style (set by CalculateWindowSize)
    std::vector<ModernPluginSlot> m_modern_plugins;    // plugin items, drawn the classic way after the groups
    int m_modern_log_state{ -1 };           // last state written to the log (style * 10 + tighten level [+ 100 over the budget], or -1)
    int m_modern_level{ -1 };               // tighten level of the last style layout (-1: classic)
    // Beside the taskbar buttons, past the last tighten level (ApplyModernLayout): the compact form (devices show their usage
    // only: no temperature, no frequency), then without the plugin items, then whole groups left out from the end
    bool m_modern_compact{};
    bool m_modern_drop_plugins{};
    int m_modern_dropped{};                 // groups left out of the last style layout
    int m_modern_available{ -1 };           // the room beside the taskbar buttons at the last layout (px, -1: unknown)
    int m_modern_classic_width{};           // the last layout: classic width, budget and the style's width (px; render test)
    int m_modern_budget{};
    int m_modern_width{};
    int m_classic_dropped{};                // classic columns left out for want of room beside the taskbar buttons
    bool m_classic_compact{};               // CalculateWindowSize: lay out without temperatures and frequency (no room beside the taskbar buttons)
    bool m_classic_compact_used{};          // the last layout is that compact one
    int m_classic_log_state{ -1 };
    int m_light_override{ -1 };             // style previews (RenderStylePreviews): 1 light / 0 dark palette; -1: the Windows theme
    static bool s_modern_fallback;          // the selected style did not fit and the classic layout is used (Settings > Taskbar says so)
public:
    static bool IsModernStyleFallback() { return s_modern_fallback; }
    // Style previews: the network sparkline as `source` shows it now
    void CopySparklineSamples(const CTaskBarDlg& source)
    {
        m_sparkline_up = source.m_sparkline_up;
        m_sparkline_down = source.m_sparkline_down;
    }
protected:

    bool ApplyModernLayout();               // replaces the classic layout computed by CalculateWindowSize; false: keep Classic
    void FitClassicToAvailableWidth();      // Classic wider than the room beside the taskbar buttons: leave out its last columns
    int LayoutModernItems(const CTaskBarModernLayout::Settings& settings);     // returns the window width, or -1
    bool DrawModernStyle(IDrawCommon& drawer);
    void DrawModernSparkline(IDrawCommon& drawer, const CRect& rect, BYTE fill_alpha, BYTE stroke_alpha);

    // Details flyout (DetailFlyout.h): a click on a device group of a modern style toggles its details
protected:
    bool HitTestDetailGroup(CPoint point, DetailDevice& device, CPoint& anchor, int* group = nullptr) const;
    bool HitTestClassicDevice(CPoint point, DetailDevice& device, CRect& group_rect, CPoint& anchor) const;     // Classic: the device under the point, all its items' area     // anchor: client px
    bool ToggleDetailFlyout(CPoint point);      // on a left-button up; true: the click opened or closed a flyout
public:
    // The context menu's Details > item: the flyout of `device` at its ring (or where the menu opened, `menu_point`, screen px)
    bool OpenDetailsFromMenu(DetailDevice device, int group, CPoint menu_point);
protected:
    bool m_flyout_open_at_down{};               // a flyout was open (or this click's mouse-down closed it)...
    DetailDevice m_flyout_device_at_down{};     // ...for this device
    int m_flyout_group_at_down{ -1 };           // ...and this ring settings group (FAN / SENSOR)
    bool m_lbutton_down_seen{};                 // this click's mouse-down reached the taskbar window
    bool m_ignore_next_lbutton_up{};            // the button-up after a double-click on a group

    // Repaint scheduling: a Direct2D window keeps its content (layered window / DirectComposition), so it is drawn when
    // something changed instead of on every 100 ms taskbar timer. The GDI renderer keeps the periodic repaint.
public:
    bool IsContentRetained() const;             // Direct2D renderer: the system keeps the last frame
    void OnTaskbarTimer();                      // 100 ms timer of the main window: follow the taskbar, repaint when needed
protected:
    static const ULONGLONG REPAINT_SAFETY_MS = 1500;    // a retained window is still redrawn at least this often
    ULONGLONG m_last_paint_tick{};              // GetTickCount64() of the last WM_PAINT
    CRect m_last_paint_window_rect;             // window rect (screen) at the last WM_PAINT
};
