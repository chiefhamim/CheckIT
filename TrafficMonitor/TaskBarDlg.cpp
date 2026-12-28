// TaskBarDlg.cpp : 实现文件
//

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "TaskBarDlg.h"
#include "HoverCard.h"
#include <windowsx.h>
#include "afxdialogex.h"
#include "TrafficMonitorDlg.h"
#include "WindowsSettingHelper.h"
#include "WIC.h"
#include "Nullable.hpp"
#include "DrawCommonFactory.h"
#include "WindowsWebExperienceDetector.h"
#include "TaskbarHelper.h"

#ifdef DEBUG
// DX调试信息捕获
#include "dxgi1_3.h"
#include "DXProgrammableCapture.h"
#endif
#include "DarkModeHelper.h"
#include "DetailFlyout.h"
#include "CheckitMenu.h"
#include "FluentControls.h"

namespace
{
    const UINT s_taskbar_theme_message = Fluent::ThemeChangedMessage();

    // High contrast: with "follow high contrast" on (the default), the taskbar window is drawn in the system
    // high contrast colours at paint time. Nothing is written to the settings.
    bool UseHighContrastColors()
    {
        return theApp.m_taskbar_data.follow_high_contrast && CDarkModeHelper::IsHighContrast();
    }

    void ApplyHighContrastTextColors(COLORREF& label_color, COLORREF& value_color)
    {
        if (UseHighContrastColors())
            label_color = value_color = GetSysColor(COLOR_WINDOWTEXT);
    }

    // Background for the GDI renderer. A transparent window keeps its colour key, so the (high contrast)
    // taskbar shows through; an opaque background becomes the high contrast window colour.
    COLORREF GetTaskbarBackColorForDraw()
    {
        if (UseHighContrastColors() && !theApp.m_taskbar_data.IsTaskbarTransparent())
            return GetSysColor(COLOR_WINDOW);
        return theApp.m_taskbar_data.back_color;
    }
}

// CTaskBarDlg 对话框

IMPLEMENT_DYNAMIC(CTaskBarDlg, CDialogEx)

CTaskBarDlg::CTaskBarDlg(CWnd* pParent /*=NULL*/)
    : CDialogEx(IDD_TASK_BAR_DIALOG, pParent)
{
}

CTaskBarDlg::~CTaskBarDlg()
{
    if (m_uia_root != nullptr)
    {
        m_uia_root->Disconnect();
        m_uia_root->Release();
        m_uia_root = nullptr;
    }
    for (auto iter = m_map_history_data.begin(); iter != m_map_history_data.end(); ++iter)
    {
        iter->second.clear();
    }
}

void CTaskBarDlg::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
}

BEGIN_MESSAGE_MAP(CTaskBarDlg, CDialogEx)
    ON_WM_RBUTTONUP()
    ON_WM_INITMENU()
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_TIMER()
    ON_WM_PAINT()
    ON_WM_CLOSE()
    ON_WM_LBUTTONUP()
    ON_MESSAGE(WM_EXITMENULOOP, &CTaskBarDlg::OnExitmenuloop)
    ON_MESSAGE(WM_TABLET_QUERYSYSTEMGESTURESTATUS, &CTaskBarDlg::OnTabletQuerysystemgesturestatus)
    ON_WM_MOUSEWHEEL()
    ON_MESSAGE(WM_GETOBJECT, &CTaskBarDlg::OnGetObject)
    ON_WM_CONTEXTMENU()
    ON_WM_DESTROY()
    ON_COMMAND(ID_ANNOUNCE_READINGS, &CTaskBarDlg::OnAnnounceReadings)
ON_WM_MEASUREITEM()
ON_WM_DRAWITEM()
ON_WM_MENUCHAR()
    ON_REGISTERED_MESSAGE(s_taskbar_theme_message, &CTaskBarDlg::OnCheckitThemeChanged)
END_MESSAGE_MAP()

// The Windows appearance changed (Fluent::ThemeChangedMessage, from CTrafficMonitorDlg::ApplySystemThemeChange, which
// has already refreshed the cached theme, high contrast state and taskbar colours): repaint with them
LRESULT CTaskBarDlg::OnCheckitThemeChanged(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    if (theApp.m_taskbar_data.IsTaskbarTransparent())
        ApplyWindowTransparentColor();
    Invalidate(FALSE);
    return 0;
}

// CTaskBarDlg 消息处理程序

void CTaskBarDlg::ShowInfo(CDC* pDC)
{
    HWND current_hwnd = this->GetSafeHwnd();
    if (current_hwnd == NULL || !IsWindow(this->GetSafeHwnd()))
        return;
    if (m_rect.IsRectEmpty() || m_rect.IsRectNull())
        return;
    if (m_supported_render_enums.IsD2D1Enabled())
    {
        auto last_update_layered_window_error =
            theApp.m_taskbar_data.update_layered_window_error_code;
        if (last_update_layered_window_error)
        {
            m_supported_render_enums.DisableD2D1();
            if (!m_supported_render_enums.IsD2D1WithDCompositionEnabled())
            {
                m_supported_render_enums.EnableDefaultOnly();
                LogWin32ApiErrorMessage(last_update_layered_window_error);
                CString error_info{};
                error_info.Format(
                    _T("Call UpdateLayeredWindowIndirect failed. Use GDI render instead. Error code = %ld."),
                    last_update_layered_window_error);
                CCommon::WriteLog(error_info, theApp.m_log_path.c_str());
                // 禁用D2D
                theApp.m_taskbar_data.disable_d2d = true;
                // 展示错误信息
                CheckitMessageBox(nullptr, CCommon::LoadText(IDS_UPDATE_TASKBARDLG_FAILED_TIP), MB_OK | MB_ICONWARNING);
            }
        }
    }
    // A style laid out for Direct2D cannot be drawn by GDI (the renderer changed): lay out the classic window again
    if (m_modern_style_active && !IsModernStyleAvailable())
    {
        CalculateWindowSize();
        if (m_rect.IsRectEmpty())
            return;
    }
    auto render_type = m_supported_render_enums.GetAutoFitEnum();
    CRect draw_rect{m_rect}; // 绘图的矩形区域
    draw_rect.MoveToXY(0, 0);

#ifdef DEBUG
    Microsoft::WRL::ComPtr<IDXGraphicsAnalysis> p_dxgi_analysis{};
#endif
    // 初始化DrawBuffer和DrawCommon栈内存
    AllInvolvedDrawCommonObjectsStorage all_involved_draw_common_objects{};
    IDrawCommon* draw_common_interface{nullptr};
    std::tie(std::ignore, draw_common_interface) =
        GetInterfaceFromAllInvolvedDrawCommonObjects(
            all_involved_draw_common_objects,
            render_type,
            {{DrawCommonHelper::RenderType::DEFAULT,
              [&](IDrawBuffer* p_draw_buffer_interface, IDrawCommon* p_draw_common_interface)
              {
                  auto p_draw_buffer = static_cast<CDrawDoubleBuffer*>(p_draw_buffer_interface);
                  auto p_draw_common = static_cast<CDrawCommon*>(p_draw_common_interface);

                  // 必须先于绘图对象构造
                  EmplaceAt(p_draw_buffer, pDC, draw_rect);
                  // 这里构造绘图对象
                  EmplaceAt(p_draw_common);
                  p_draw_common->Create(p_draw_buffer->GetMemDC(), nullptr);
                  p_draw_common->FillRect(draw_rect, GetTaskbarBackColorForDraw()); // 填充背景色
                  p_draw_common->SetFont(&m_font);
                  p_draw_common->SetBackColor(GetTaskbarBackColorForDraw());
              }},
             {DrawCommonHelper::RenderType::D2D1_WITH_DCOMPOSITION,
              [&](IDrawBuffer* p_draw_buffer_interface, IDrawCommon* p_draw_common_interface)
              {
                  auto p_draw_buffer = static_cast<CTaskBarDlgDrawBufferUseDComposition*>(p_draw_buffer_interface);
                  auto p_draw_common = static_cast<CTaskBarDlgDrawCommon*>(p_draw_common_interface);

                  auto& ref_d2d1_app_support = theApp.m_d2d_taskbar_draw_common_support.Get();
                  m_d2d1_device_context_support.Get().SetWorkingDevice(
                      ref_d2d1_app_support.GetDCompositionDevice(),
                      ref_d2d1_app_support.GetD3D10Device1(),
                      m_hWnd);
                  // 这里与上面相反，是先构造DrawCommon再构造Buffer
                  // 这里构造绘图对象
                  EmplaceAt(p_draw_common);
                  D2D1_SIZE_U d2d_size;
                  d2d_size.width = draw_rect.Width();
                  d2d_size.height = draw_rect.Height();
                  p_draw_common->Create(
                      this->m_taskbar_draw_common_window_support.Get(),
                      this->m_d2d1_device_context_support.Get(),
                      d2d_size);
                  // 仅透明时，且UpdateLayeredWindowIndirect失败时，启用此渲染器，默认初始化为全黑，alpha=1
                  p_draw_common->FillRect(draw_rect, 0x00000000, 1);
                  p_draw_common->SetFont(&m_font);
                  p_draw_common->SetBackColor(theApp.m_taskbar_data.back_color);
                  // 构造buffer
                  EmplaceAt(p_draw_buffer, this->m_d2d1_device_context_support.Get());
              }},
             {DrawCommonHelper::RenderType::D2D1,
              [&](IDrawBuffer* p_draw_buffer_interface, IDrawCommon* p_draw_common_interface)
              {
                  auto p_draw_buffer = static_cast<CTaskBarDlgDrawBuffer*>(p_draw_buffer_interface);
                  auto p_draw_common = static_cast<CTaskBarDlgDrawCommon*>(p_draw_common_interface);

                  auto& ref_d2d1_app_support = theApp.m_d2d_taskbar_draw_common_support.Get();
                  m_d2d1_device_context_support.Get().SetWorkingDevice(ref_d2d1_app_support.GetD3D10Device1());
                  // 这里与上面相反，是先构造DrawCommon再构造Buffer
                  // 这里构造绘图对象
                  EmplaceAt(p_draw_common);
                  D2D1_SIZE_U d2d_size;
                  d2d_size.width = draw_rect.Width();
                  d2d_size.height = draw_rect.Height();
                  p_draw_common->Create(
                      this->m_taskbar_draw_common_window_support.Get(),
                      this->m_d2d1_device_context_support.Get(),
                      d2d_size);
                  // 仅透明时启用此渲染器，默认初始化为全黑，alpha=1
                  p_draw_common->FillRect(draw_rect, 0x00000000, 1);
                  p_draw_common->SetFont(&m_font);
                  p_draw_common->SetBackColor(theApp.m_taskbar_data.back_color);
                  // 构造buffer
                  CSize draw_size{draw_rect.Width(), draw_rect.Height()};
                  EmplaceAt(p_draw_buffer,
                            this->m_taskbar_draw_common_window_support.Get(),
                            this->m_d2d1_device_context_support.Get(),
                            draw_size,
                            current_hwnd);

#ifdef DEBUG
                  DXGIGetDebugInterface1(0, IID_PPV_ARGS(&p_dxgi_analysis));
                  if (p_dxgi_analysis)
                  {
                      p_dxgi_analysis->BeginCapture();
                  }
#endif
              }}});
    IDrawCommon& draw = *draw_common_interface;
    DrawItems(draw);

#ifdef DEBUG
    if (p_dxgi_analysis)
    {
        p_dxgi_analysis->EndCapture();
    }
#endif
}

void CTaskBarDlg::DrawItems(IDrawCommon& draw)
{
    // Taskbar styles "Tiles", "Rings" and "Capsule"; Classic otherwise
    if (m_modern_style_active && DrawModernStyle(draw))
        return;
    // Classic: the original TrafficMonitor taskbar text, two rows, labels and values only (no graphics)
    // 绘制任务栏项目
    for (auto iter = m_item_widths.begin(); iter != m_item_widths.end(); ++iter)
    {
        CRect item_rect = m_item_rects[*iter];
        if (!item_rect.IsRectEmpty())
        {
            if (iter->IsPlugin())
                DrawPluginItem(draw, iter->PluginItem(), item_rect, iter->item_width.label_width, iter->is_double_line);
            else
                DrawDisplayItem(draw, iter->ItemType(), item_rect, iter->item_width.label_width, iter->is_double_line);
        }
    }
}

void CTaskBarDlg::DrawDisplayItem(IDrawCommon& drawer, DisplayItem type, CRect rect, int label_width, bool vertical)
{
    //设置要绘制的文本颜色
    COLORREF label_color{};
    COLORREF text_color{};
    if (theApp.m_taskbar_data.specify_each_item_color)
    {
        label_color = theApp.m_taskbar_data.text_colors[type].label;
        text_color = theApp.m_taskbar_data.text_colors[type].value;
    }
    else if (!theApp.m_taskbar_data.text_colors.empty())
    {
        label_color = theApp.m_taskbar_data.text_colors.begin()->second.label;
        text_color = theApp.m_taskbar_data.text_colors.begin()->second.label;
    }
    //The upload / download triangles ("▲" / "▼") always take the speed colour: the item's own label colour, or the
    //default upload / download colour when one colour is used for all the text (high contrast: the system colour)
    const bool net_item = (type == TDI_UP || type == TDI_DOWN || type == TDI_TOTAL_SPEED);
    if (net_item && !theApp.m_taskbar_data.specify_each_item_color)
        label_color = CTaskbarDefaultStyle::GetVividMetricColor(type, IsTaskbarLight());
    //The speeds follow their triangle colour too, unless the user gave the value a colour of its own
    if (net_item && (text_color == CTaskbarDefaultStyle::GetVividValueColor(false) || text_color == CTaskbarDefaultStyle::GetVividValueColor(true)))
        text_color = label_color;
    ApplyHighContrastTextColors(label_color, text_color);

    //设置标签和数值的矩形区域
    CRect rect_label{ rect };
    CRect rect_value{ rect };
    if (!vertical)
    {
        rect_label.right = rect_label.left + label_width;
        rect_value.left = rect_label.right;
    }
    else if (label_width != 0)
    {
        rect_label.bottom = rect_label.top + (rect_label.Height() / 2);
        rect_value.top = rect_label.bottom;
    }

    //Classic is the original TrafficMonitor taskbar look: text only. No usage bars, graphs or speed figures (the
    //show_status_bar / show_netspeed_figure / rounded_usage_bar / show_net_sparkline settings no longer draw anything here).

    //绘制标签
    if (label_width > 0)
    {
        wstring str_label = theApp.m_taskbar_data.disp_str.GetConst(type);
        drawer.DrawWindowTextEx(rect_label, str_label.c_str(), label_color, (vertical ? IDrawCommon::Alignment::CENTER : IDrawCommon::Alignment::LEFT), IDrawCommon::TextOptions{ true, false });
    }

    //绘制数值
    IDrawCommon::Alignment value_alignment{ theApp.m_taskbar_data.value_right_align ? IDrawCommon::Alignment::RIGHT : IDrawCommon::Alignment::LEFT };      //数值的对齐方式
    if (vertical)
        value_alignment = IDrawCommon::Alignment::CENTER;
    CString str_value = CommonDisplayItem(type).GetItemValueText(false);
    drawer.DrawWindowTextEx(rect_value, str_value, text_color, value_alignment, IDrawCommon::TextOptions{ false, true });
}

void CTaskBarDlg::DrawPluginItem(IDrawCommon& drawer, IPluginItem* item, CRect rect, int label_width, bool vertical)
{
    if (item == nullptr)
        return;

    //Classic draws text only (no resource usage graph or bar), as the plugin's own text items in TrafficMonitor do by default
    ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(item);

    //设置要绘制的文本颜色
    COLORREF label_text_color{};
    COLORREF value_text_color{};
    if (theApp.m_taskbar_data.specify_each_item_color)
    {
        label_text_color = theApp.m_taskbar_data.text_colors[item].label;
        value_text_color = theApp.m_taskbar_data.text_colors[item].value;
    }
    else if (!theApp.m_taskbar_data.text_colors.empty())
    {
        label_text_color = theApp.m_taskbar_data.text_colors.begin()->second.label;
        value_text_color = theApp.m_taskbar_data.text_colors.begin()->second.label;
    }
    ApplyHighContrastTextColors(label_text_color, value_text_color);

    if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
    {
        plugin->OnExtenedInfo(ITMPlugin::EI_DRAW_TASKBAR_WND, L"1");
    }
    if (item->IsCustomDraw())
    {
        //根据背景色的亮度判断深色还是浅色模式
        const COLORREF& bk{ theApp.m_taskbar_data.back_color };
        int background_brightness{ (GetRValue(bk) + GetGValue(bk) + GetBValue(bk)) / 3 };
        //由插件自绘
        if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
        {
            plugin->OnExtenedInfo(ITMPlugin::EI_LABEL_TEXT_COLOR, std::to_wstring(label_text_color).c_str());
            plugin->OnExtenedInfo(ITMPlugin::EI_VALUE_TEXT_COLOR, std::to_wstring(value_text_color).c_str());
        }
        drawer.SetTextColor(value_text_color);
        //需要rtti
        if (typeid(drawer) == typeid(CDrawCommon))
        {
            auto* p_dc = static_cast<CDrawCommon&>(drawer).GetDC();
            item->DrawItem(p_dc->GetSafeHdc(), rect.left, rect.top, rect.Width(), rect.Height(), background_brightness < 128);
            p_dc->SelectObject(&m_font);
        }
        else if (typeid(drawer) == typeid(CTaskBarDlgDrawCommon))
        {
            auto& ref_d2d1_drawer = static_cast<CTaskBarDlgDrawCommon&>(drawer);
            ref_d2d1_drawer.ExecuteGdiOperation(rect,
                [item, rect, background_brightness](HDC gdi_dc)
                { item->DrawItem(gdi_dc,
                    rect.left,
                    rect.top,
                    rect.Width(),
                    rect.Height(),
                    background_brightness < 128); });
        }
        if (plugin != nullptr && plugin->GetAPIVersion() >= 8)
            item->DrawItemEx(&drawer, rect.left, rect.top, rect.Width(), rect.Height(), background_brightness < 128);
    }
    else
    {
        CRect rect_label, rect_value;
        rect_label = rect_value = rect;
        if (label_width > 0)
        {
            if (!vertical)
            {
                rect_label = rect_value = rect;
                rect_label.right = rect_label.left + label_width;
                rect_value.left = rect_label.right;
            }
            else
            {
                rect_label.bottom = rect_label.top + rect.Height() / 2;
                rect_value.top = rect_label.bottom;
            }
        }
        //画标签
        CString lable_text = theApp.m_taskbar_data.disp_str.GetConst(item).c_str();
        drawer.DrawWindowTextEx(rect_label, lable_text, label_text_color, (vertical ? IDrawCommon::Alignment::CENTER : IDrawCommon::Alignment::LEFT), IDrawCommon::TextOptions{ true, false });
        //画数值
        IDrawCommon::Alignment value_alignment{ theApp.m_taskbar_data.value_right_align ? IDrawCommon::Alignment::RIGHT : IDrawCommon::Alignment::LEFT };      //数值的对齐方式
        if (vertical)
            value_alignment = IDrawCommon::Alignment::CENTER;
        drawer.DrawWindowTextEx(rect_value, item->GetItemValueText(), value_text_color, value_alignment, IDrawCommon::TextOptions{ false, true });
    }
}

void CTaskBarDlg::MoveWindow(CRect rect)
{
    if (IsWindow(GetSafeHwnd()))
    {
        ::MoveWindow(GetSafeHwnd(), rect.left, rect.top, rect.Width(), rect.Height(), TRUE);
    }
}

void CTaskBarDlg::DisableRenderFeatureIfNecessary(CSupportedRenderEnums& ref_supported_render_enums)
{
    bool is_transparent = theApp.m_taskbar_data.IsTaskbarTransparent();
    // UpdateLayeredWindowIndirect失败则禁用D2D
    if (theApp.m_taskbar_data.update_layered_window_error_code)
    {
        ref_supported_render_enums.DisableD2D1();
    }
    // 不符合条件则启用Default（MFC）
    if (!is_transparent || theApp.m_taskbar_data.auto_set_background_color || theApp.m_taskbar_data.disable_d2d)
    {
        ref_supported_render_enums.EnableDefaultOnly();
    }
}

void CTaskBarDlg::TryDrawStatusBar(IDrawCommon& drawer, const CRect& rect_bar, int usage_percent)
{
    //限制范围
    if (usage_percent > 100)
        usage_percent = 100;
    if (usage_percent < 0)
        usage_percent = 0;
    COLORREF graph_color = theApp.m_taskbar_data.GetUsageGraphColor();
    CSize fill_size = CSize(rect_bar.Width() * usage_percent / 100, rect_bar.Height());
    CRect rect_fill(rect_bar.TopLeft(), fill_size);
    if (theApp.m_taskbar_data.show_graph_dashed_box)
        drawer.DrawRectOutLine(rect_bar, graph_color, 1, true);
    drawer.FillRect(rect_fill, graph_color);
}

bool CTaskBarDlg::AdjustWindowPos(bool force_adjust)
{
    if (this->GetSafeHwnd() == NULL || !IsWindow(this->GetSafeHwnd()))
        return false;

    if (m_is_width_changed)
        force_adjust = true;

    if (force_adjust)
        ResetTaskbarPos();

    ::GetWindowRect(m_hTaskbar, m_rcTaskbar);   //获得任务栏的矩形区域

    static bool last_taskbar_on_top_or_bottom;
    CheckTaskbarOnTopOrBottom();
    if (force_adjust || m_taskbar_on_top_or_bottom != last_taskbar_on_top_or_bottom)
    {
        CalculateWindowSize();
        last_taskbar_on_top_or_bottom = m_taskbar_on_top_or_bottom;
        force_adjust = true;
    }

    AdjustTaskbarWndPos(force_adjust);

    //如果窗口没有被成功嵌入到任务栏，窗口移动到了基于屏幕左上角的绝对位置，则修正窗口的位置
    if (m_connot_insert_to_task_bar)
    {
        CRect rc_parent;
        ::GetWindowRect(GetParentHwnd(), rc_parent);
        CRect rect{ m_rect };
        rect.MoveToXY(rect.left + rc_parent.left, rect.top + rc_parent.top);
        this->MoveWindow(rect);

        if (::GetForegroundWindow() == m_hTaskbar)   //在窗口无法嵌入任务栏时，如果焦点设置在了任务栏上，则让窗口置顶
        {
            SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);         //设置置顶
        }
    }

    m_is_width_changed = false;     //调整完窗口位置重置标志
    return true;
}

void CTaskBarDlg::ApplyWindowTransparentColor()
{
#ifndef COMPILE_FOR_WINXP
    if (theApp.IsWindows11Taskbar())      //Windows11下背景色不使用纯黑色，以解决深色模式下右键菜单无法弹出的问题
    {
        if (theApp.m_taskbar_data.transparent_color == 0 && theApp.m_taskbar_data.back_color == 0)
        {
            theApp.m_taskbar_data.transparent_color = 1;
            theApp.m_taskbar_data.back_color = 1;
        }
    }
    if ((theApp.m_taskbar_data.transparent_color != 0) && theApp.m_taksbar_transparent_color_enable)
    {
        auto render_type = m_supported_render_enums.GetAutoFitEnum();
        switch (render_type)
        {
            using namespace DrawCommonHelper;
        case RenderType::D2D1_WITH_DCOMPOSITION:
            // D2D绘图并使用DComposition混合，不设置任何属性
            break;
        case RenderType::D2D1:
            // D2D绘图直接使用alpha混合，只设置 WS_EX_LAYERED
            SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) | WS_EX_LAYERED);
            break;
        case RenderType::DEFAULT:
            // GDI绘图使用色键抠像
            // 仅在透明且不使用自动决定背景颜色时启动D2D渲染器
            SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) | WS_EX_LAYERED);
            SetLayeredWindowAttributes(theApp.m_taskbar_data.transparent_color, 0, LWA_COLORKEY);
        }
    }
    else
    {
        SetWindowLong(m_hWnd, GWL_EXSTYLE, GetWindowLong(m_hWnd, GWL_EXSTYLE) & ~WS_EX_LAYERED);
    }
#endif // !COMPILE_FOR_WINXP
    if (::IsWindow(m_hWnd))
        Invalidate(FALSE);      //new colours: draw now (a Direct2D window is otherwise only drawn when something changes)
}

//bool CTaskBarDlg::IsTaskbarChanged()
//{
//    bool is_scendary_display;
//    static HWND last_taskbar_handle{};
//    HWND taskbar_handle = FindTaskbarHandle(is_scendary_display);
//    bool changed{ false };
//    if (last_taskbar_handle != taskbar_handle)
//    {
//        changed = true;
//        last_taskbar_handle = taskbar_handle;
//    }
//    return changed;
//}

void CTaskBarDlg::WidthChanged()
{
    m_is_width_changed = true;
}

const CRect& CTaskBarDlg::GetRectForDpiCheck() const
{
    return m_rcTaskbar;
}

UINT CTaskBarDlg::GetDPI() const
{
    return m_taskbar_dpi;
}

void CTaskBarDlg::SetDPI(UINT dpi)
{
    m_taskbar_dpi = dpi;
    //Tooltip width is in pixels, so it follows the DPI of the taskbar window
    if (IsWindow(m_tool_tips.GetSafeHwnd()))
        m_tool_tips.SetMaxTipWidth(DPI(600));
}

UINT CTaskBarDlg::DPI(UINT pixel) const
{
    return m_taskbar_dpi * pixel / 96;
}

int CTaskBarDlg::DPI(int pixel) const
{
    return static_cast<int>(m_taskbar_dpi) * pixel / 96;
}

LONG CTaskBarDlg::DPI(LONG pixel) const
{
    return static_cast<LONG>(m_taskbar_dpi) * pixel / 96;
}

void CTaskBarDlg::DPI(CRect& rect) const
{
    rect.left = DPI(rect.left);
    rect.right = DPI(rect.right);
    rect.top = DPI(rect.top);
    rect.bottom = DPI(rect.bottom);
}

CTaskBarDlg::ClassCheckWindowMonitorDPIAndHandle CTaskBarDlg::CheckWindowMonitorDPIAndHandle{};

UINT CTaskBarDlg::ClassCheckWindowMonitorDPIAndHandle::buffered_dpi_x{0};
UINT CTaskBarDlg::ClassCheckWindowMonitorDPIAndHandle::buffered_dpi_y{0};
UINT CTaskBarDlg::ClassCheckWindowMonitorDPIAndHandle::dpi_x{0};
UINT CTaskBarDlg::ClassCheckWindowMonitorDPIAndHandle::dpi_y{0};

HWND CTaskBarDlg::FindTaskbarHandle(bool& is_scendary_display)
{
    is_scendary_display = false;
    HWND hTaskbar = nullptr;
    //显示在副显示器上
    if (theApp.m_taskbar_data.show_taskbar_wnd_in_secondary_display && CWindowsSettingHelper::IsTaskbarShowingInAllDisplays())
    {
        //获取所有副显示器的任务栏
        std::vector<HWND> secondary_taskbars;
        CTaskbarHelper::GetAllSecondaryDisplayTaskbar(secondary_taskbars);
        if (!secondary_taskbars.empty())
        {
            int index = theApp.m_taskbar_data.secondary_display_index;
            if (index < 0)
                index = 0;
            if (index >= static_cast<int>(secondary_taskbars.size()))
                index = static_cast<int>(secondary_taskbars.size()) - 1;
            hTaskbar = secondary_taskbars[index];
            if (hTaskbar != nullptr)
                is_scendary_display = true;
        }
    }
    if (hTaskbar == nullptr)
        hTaskbar = ::FindWindow(_T("Shell_TrayWnd"), NULL);

    return hTaskbar;
}

CString CTaskBarDlg::GetMouseTipsInfo()
{
    CString tip_info;
    CString temp;
    temp.Format(_T("%s: %s\r\n (%s: %s/%s: %s)"), CCommon::LoadText(IDS_TRAFFIC_USED_TODAY),
        CCommon::KBytesToString((theApp.m_today_up_traffic + theApp.m_today_down_traffic) / 1024u),
        CCommon::LoadText(IDS_UPLOAD), CCommon::KBytesToString(theApp.m_today_up_traffic / 1024u),
        CCommon::LoadText(IDS_DOWNLOAD), CCommon::KBytesToString(theApp.m_today_down_traffic / 1024u)
    );
    tip_info += temp;
    if (!IsItemShow(TDI_UP))
    {
        temp.Format(_T("\r\n%s: %s/s"), CCommon::LoadText(IDS_UPLOAD),
            CCommon::DataSizeToString(theApp.m_out_speed, theApp.m_taskbar_data));
        tip_info += temp;
    }
    if (!IsItemShow(TDI_DOWN))
    {
        temp.Format(_T("\r\n%s: %s/s"), CCommon::LoadText(IDS_DOWNLOAD),
            CCommon::DataSizeToString(theApp.m_in_speed, theApp.m_taskbar_data));
        tip_info += temp;
    }
    if (!IsItemShow(TDI_CPU))
    {
        temp.Format(_T("\r\n%s: %d %%"), CCommon::LoadText(IDS_CPU_USAGE), theApp.m_cpu_usage);
        tip_info += temp;
    }
    if (!IsShowCpuMemory())
    {
        temp.Format(_T("\r\n%s: %s/%s"),
            CCommon::LoadText(IDS_MEMORY_USAGE),
            CCommon::KBytesToString(theApp.m_used_memory), CCommon::KBytesToString(theApp.m_total_memory));
    }
    if (!IsItemShow(TDI_MEMORY))
    {
        temp.Format(_T("\r\n%s: %s/%s (%d %%)"), CCommon::LoadText(IDS_MEMORY_USAGE),
            CCommon::KBytesToString(theApp.m_used_memory),
            CCommon::KBytesToString(theApp.m_total_memory), theApp.m_memory_usage);
        tip_info += temp;
    }
    else
    {
        temp.Format(_T("\r\n%s: %s/%s"), CCommon::LoadText(IDS_MEMORY_USAGE),
            CCommon::KBytesToString(theApp.m_used_memory),
            CCommon::KBytesToString(theApp.m_total_memory));
        tip_info += temp;
    }
    if (!IsItemShow(TDI_CPU_FREQ) && theApp.m_cpu_freq > 0)
    {
        temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_CPU_FREQ), CCommon::FreqToString(theApp.m_cpu_freq, theApp.m_taskbar_data));
        tip_info += temp;
    }

    if (!IsItemShow(TDI_GPU_USAGE) && theApp.m_gpu_usage >= 0)
    {
        temp.Format(_T("\r\n%s: %d %%"), CCommon::LoadText(IDS_GPU_USAGE), theApp.m_gpu_usage);
        tip_info += temp;
    }
    if (!IsItemShow(TDI_GPU_VRAM) && theApp.m_gpu_vram_usage >= 0)
    {
        temp.Format(_T("\r\n%s: %s / %s"), CommonDisplayItem(TDI_GPU_VRAM).GetItemName().GetString(),
            CCommon::DataSizeToString(theApp.m_gpu_vram_used).GetString(), CCommon::DataSizeToString(theApp.m_gpu_vram_total).GetString());
        tip_info += temp;
    }

#ifndef WITHOUT_TEMPERATURE
    CTrafficMonitorDlg* pMainWnd = dynamic_cast<CTrafficMonitorDlg*>(theApp.m_pMainWnd);
    if (pMainWnd->IsTemperatureNeeded())
    {
        if (!IsItemShow(TDI_CPU_TEMP) && theApp.m_cpu_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_CPU_TEMPERATURE), CCommon::TemperatureToString(theApp.m_cpu_temperature, theApp.m_taskbar_data));
            tip_info += temp;
        }
        if (!IsItemShow(TDI_GPU_TEMP) && theApp.m_gpu_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_GPU_TEMPERATURE), CCommon::TemperatureToString(theApp.m_gpu_temperature, theApp.m_taskbar_data));
            tip_info += temp;
        }
        if (!IsItemShow(TDI_HDD_TEMP) && theApp.m_hdd_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_HDD_TEMPERATURE), CCommon::TemperatureToString(theApp.m_hdd_temperature, theApp.m_taskbar_data));
            tip_info += temp;
        }
        if (!IsItemShow(TDI_MAIN_BOARD_TEMP) && theApp.m_main_board_temperature > 0)
        {
            temp.Format(_T("\r\n%s: %s"), CCommon::LoadText(IDS_MAINBOARD_TEMPERATURE), CCommon::TemperatureToString(theApp.m_main_board_temperature, theApp.m_taskbar_data));
            tip_info += temp;
        }
    }
#endif
    if (!IsItemShow(TDI_HDD_USAGE) && theApp.m_hdd_usage >= 0)
    {
        temp.Format(_T("\r\n%s: %d %%"), CCommon::LoadText(IDS_HDD_USAGE), theApp.m_hdd_usage);
        tip_info += temp;
    }

    //添加插件项目的鼠标提示
    tip_info += theApp.GetPlauginTooltipInfo().c_str();

    return tip_info;
}

void CTaskBarDlg::SetTextFont()
{
    //如果m_font已经关联了一个字体资源对象，则释放它
    if (m_font.m_hObject)
    {
        m_font.DeleteObject();
    }
    //创建新的字体
    theApp.m_taskbar_data.font.Create(m_font, GetDPI());
    //Semibold variant used to measure labels (Direct2D draws them semibold)
    if (m_label_font.m_hObject)
        m_label_font.DeleteObject();
    LOGFONT label_log_font{};
    if (m_font.GetLogFont(&label_log_font) != 0)
    {
        if (label_log_font.lfWeight < FW_SEMIBOLD)
            label_log_font.lfWeight = FW_SEMIBOLD;
        m_label_font.CreateFontIndirect(&label_log_font);
    }
}

void CTaskBarDlg::ApplySettings()
{
    SetTextFont();
    CalculateWindowSize();
    Invalidate(FALSE);
}

void CTaskBarDlg::CalculateWindowSize()
{
    bool horizontal_arrange = theApp.m_taskbar_data.horizontal_arrange && m_taskbar_on_top_or_bottom;
    if (!theApp.m_taskbar_data.laptop_mode && theApp.m_taskbar_data.display_item.IsEmpty() && theApp.m_taskbar_data.plugin_display_item.data().empty())
        theApp.m_taskbar_data.display_item.Add(TDI_UP);        //至少显示一项

    m_item_widths.clear();
    //显示项目的宽度
    std::map<CommonDisplayItem, ItemWidth> item_widths;

    m_pDC->SelectObject(&m_font);
    //Value font metrics: the usage underline goes just below the baseline (drawing only, no size change)
    TEXTMETRIC value_text_metric{};
    if (m_pDC->GetTextMetrics(&value_text_metric))
    {
        m_value_text_ascent = value_text_metric.tmAscent;
        m_value_text_height = value_text_metric.tmHeight;
    }
    //Labels drawn semibold (Direct2D) are measured with the semibold font so they are not clipped
    CFont* label_font = (IsD2DRenderer() && m_label_font.m_hObject != NULL) ? &m_label_font : &m_font;
    auto get_label_width = [&](LPCTSTR label_text)
    {
        m_pDC->SelectObject(label_font);
        int width = m_pDC->GetTextExtent(label_text).cx;
        m_pDC->SelectObject(&m_font);
        return width;
    };
    //计算标签和数值的宽度
    //const auto& item_map = theApp.m_taskbar_data.disp_str.GetAllItems();
    for (auto iter = theApp.m_plugins.AllDisplayItemsWithPlugins().begin(); iter != theApp.m_plugins.AllDisplayItemsWithPlugins().end(); ++iter)
    {
        if (iter->IsPlugin())
        {
            auto plugin = iter->PluginItem();
            if (plugin != nullptr && theApp.m_taskbar_data.plugin_display_item.Contains(plugin->GetItemId()))
            {
                //标签宽度
                int& label_width{ item_widths[*iter].label_width };
                //数值宽度
                int& value_width{ item_widths[plugin].value_width };
                if (plugin->IsCustomDraw())
                {
                    label_width = 0;
                    value_width = theApp.m_plugins.GetItemWidth(plugin, m_pDC);
                }
                else
                {
                    CString lable_text = theApp.m_taskbar_data.disp_str.GetConst(plugin).c_str();
                    label_width = get_label_width(lable_text);
                    value_width = m_pDC->GetTextExtent(plugin->GetItemValueSampleText()).cx;
                }
            }
        }
        else
        {
            //标签宽度
            item_widths[*iter].label_width = get_label_width(theApp.m_taskbar_data.disp_str.GetConst(*iter).c_str());
            //数值宽度
            CString sample_str = iter->GetItemValueSampleText(false);
            //Direct2D draws values with tabular figures, where every digit is as wide as the widest one. Measure the
            //sample the same way, otherwise values with wide digits (e.g. "4.46GHz" vs the "1.00GHz" sample) are clipped.
            if (IsD2DRenderer())
            {
                static const TCHAR digits[] = _T("0123456789");
                TCHAR widest_digit = _T('0');
                int widest_width = 0;
                for (int i = 0; i < 10; i++)
                {
                    int w = m_pDC->GetTextExtent(CString(digits[i])).cx;
                    if (w > widest_width)
                    {
                        widest_width = w;
                        widest_digit = digits[i];
                    }
                }
                for (int i = 0; i < sample_str.GetLength(); i++)
                {
                    if (sample_str[i] >= _T('0') && sample_str[i] <= _T('9'))
                        sample_str.SetAt(i, widest_digit);
                }
            }
            item_widths[*iter].value_width = m_pDC->GetTextExtent(sample_str).cx;
        }
    }

    m_classic_compact_used = m_classic_compact;
    auto item_order{ theApp.m_taskbar_data.item_order.GetAllDisplayItemsWithOrder() };
    for (const auto& item : item_order)
    {
        //The compact form (no room beside the taskbar buttons): each device shows its usage only
        if (m_classic_compact && !item.IsPlugin())
        {
            const DisplayItem type = item.ItemType();
            if (type == TDI_CPU_TEMP || type == TDI_GPU_TEMP || type == TDI_HDD_TEMP || type == TDI_CPU_FREQ || type == TDI_GPU_VRAM)
                continue;
        }
        if (theApp.IsTaksbarItemDisplayed(item))
        {
            ItemWidthInfo width_info = item;
            width_info.item_width = item_widths[item];
            m_item_widths.push_back(width_info);
        }
    }

    int item_count = static_cast<int>(m_item_widths.size());

    auto last_window_width{ m_window_width };
    auto last_window_height{ m_window_height };

    //计算窗口总宽度/高度和矩形区域
    if (IsTasksbarOnTopOrBottom())  //任务栏在桌面的顶部或底部时
    {
        if (!horizontal_arrange)
            m_window_height = TASKBAR_WND_HEIGHT;
        else
            m_window_height = TASKBAR_WND_HEIGHT * 2 / 3;

        m_window_width = 0;
        if (theApp.m_taskbar_data.horizontal_arrange)   //水平排列时
        {
            CRect item_rect{};
            int index = 0;
            for (auto iter = m_item_widths.begin(); iter != m_item_widths.end(); ++iter)
            {
                m_window_width += iter->item_width.TotalWidth();
                if (index > 0)
                    item_rect.MoveToX(item_rect.right + DPI(theApp.m_taskbar_data.item_space));
                item_rect.right = item_rect.left + iter->item_width.TotalWidth();
                item_rect.bottom = item_rect.top + m_window_height;
                m_item_rects[*iter] = item_rect;
                index++;
            }
            m_window_width += DPI(theApp.m_taskbar_data.item_space) * item_count;   //加上每个标签间的空隙
        }
        else        //非水平排列时，每两个一组排列
        {
            int current_x = DPI(theApp.m_taskbar_data.item_space); // 初始 X 坐标为左侧空隙
            int item_space = DPI(theApp.m_taskbar_data.item_space);

            //计算两个一组时上下区域的垂直位置
            int item_height = m_window_height / 2;
            int y_pos_up = -DPI(theApp.m_taskbar_data.vertical_margin) / 2;
            int y_pos_down = y_pos_up + item_height + DPI(theApp.m_taskbar_data.vertical_margin);

            int width0 = 0;
            int max_width0 = 0;
            bool has_first_item = false;
            auto first_iter = m_item_widths.end(); // 用于保存当前列第一个项目的迭代器，以便后续修正其宽度

            for (auto iter = m_item_widths.begin(); iter != m_item_widths.end(); ++iter)
            {
                if (iter->IsDoubleLineExclusive())
                {
                    // 如果前面有未配对的单行项目，它现在被迫单独成列，应该占两行
                    if (has_first_item)
                    {
                        int col_width = max_width0; // 占两行时，宽度使用 MaxWidth()
                        m_item_rects[*first_iter].SetRect(current_x, 0, current_x + col_width, m_window_height);
                        first_iter->is_double_line = true;

                        current_x += col_width + item_space;
                        has_first_item = false;
                    }

                    // 处理当前的独占双行项目，单独成列，占两行
                    int col_width = iter->item_width.MaxWidth();
                    m_item_rects[*iter].SetRect(current_x, 0, current_x + col_width, m_window_height);
                    iter->is_double_line = true;

                    current_x += col_width + item_space;
                }
                else
                {
                    iter->is_double_line = false;
                    if (!has_first_item)
                    {
                        // 当前列的第一个项目（上半部分），占一行
                        width0 = iter->item_width.TotalWidth();
                        max_width0 = iter->item_width.MaxWidth();

                        first_iter = iter;
                        // 暂时设置 rect，right 边界会在配对成功或循环结束时根据列最大宽度进行修正
                        m_item_rects[*iter].SetRect(current_x, y_pos_up, current_x + width0, y_pos_up + item_height);

                        has_first_item = true;
                    }
                    else
                    {
                        // 当前列的第二个项目（下半部分），占一行，与第一个项目组成一列
                        int col_width = max(width0, iter->item_width.TotalWidth());

                        // 修正第一个项目的右边界，确保同一列的两个项目宽度一致
                        m_item_rects[*first_iter].right = current_x + col_width;

                        // 设置第二个项目的矩形区域
                        m_item_rects[*iter].SetRect(current_x, y_pos_down, current_x + col_width, y_pos_down + item_height);

                        current_x += col_width + item_space;
                        has_first_item = false;
                    }
                }
            }

            // 循环结束后，如果还有未配对的单行项目（例如项目总数为奇数，且最后一个不是独占双行），它单独成列，应该占两行
            if (has_first_item)
            {
                int col_width = max_width0; // 占两行时，宽度使用 MaxWidth()
                m_item_rects[*first_iter].SetRect(current_x, 0, current_x + col_width, m_window_height);
                first_iter->is_double_line = true;

                current_x += col_width + item_space;
            }

            // 保存总宽度
            m_window_width = current_x;
        }
    }
    else        //任务栏在桌面两侧时
    {
        m_window_width = 0;
        m_window_height = 0;
        CRect item_rect;
        for (auto iter = m_item_widths.begin(); iter != m_item_widths.end(); ++iter)
        {
            //所有标签中最大的宽度即为窗口宽度
            if (m_window_width < iter->item_width.TotalWidth())
                m_window_width = iter->item_width.TotalWidth();

            int item_height = TASKBAR_WND_HEIGHT / 2;
            if (iter->IsDoubleLineExclusive())
                item_height = TASKBAR_WND_HEIGHT;

            //计算矩形区域
            item_rect.top = m_window_height;
            item_rect.bottom = item_rect.top + item_height;
            int item_width = min(m_window_width, m_rcTaskbar.Width() - DPI(2));
            item_rect.left = 0;
            item_rect.right = item_rect.left + item_width;
            m_item_rects[*iter] = item_rect;

            m_window_height += item_height;
            m_window_height += DPI(theApp.m_taskbar_data.item_space);
        }
        //Never wider than the vertical taskbar itself (the items are already cut to it)
        if (m_rcTaskbar.Width() > DPI(2))
            m_window_width = min(m_window_width, static_cast<int>(m_rcTaskbar.Width()) - DPI(2));
    }

    // Taskbar styles: group the items by device (replaces the layout above when the style can be used)
    m_modern_style_active = false;
    if (theApp.m_taskbar_data.taskbar_style != TASKBAR_STYLE_CLASSIC)
        m_modern_style_active = ApplyModernLayout();
    //Classic has no network sparkline (the original TrafficMonitor look); the styles draw their own speed history
    m_sparkline_up_rect.SetRectEmpty();
    m_sparkline_down_rect.SetRectEmpty();
    //Never over the taskbar buttons: a classic layout wider than the room beside them is laid out again in the compact form
    //(usage only), then leaves out columns from the end (the network last, the first column never)
    if (!m_modern_style_active)
    {
        const int available = GetAvailableWidth();
        if (!m_classic_compact && available > 0 && m_window_width > available && IsTasksbarOnTopOrBottom())
        {
            m_classic_compact = true;
            CalculateWindowSize();
            m_classic_compact = false;
            return;
        }
        FitClassicToAvailableWidth();
    }

    // 如果窗口尺寸发生变化，则重新调整任务栏窗口位置
    if (last_window_width != m_window_width || last_window_height != m_window_height) {
        WidthChanged();
    }

    m_rect.right = m_rect.left + m_window_width;
    m_rect.bottom = m_rect.top + m_window_height;

}

void CTaskBarDlg::SetToolTipsTopMost()
{
}

namespace
{
    constexpr UINT_PTR HOVER_TIMER = 0x484F;       // the mouse rested on a group: show its card
    // The card opens after the mouse has rested on a group for 1.5 s (owner's choice); once a card is open, the next
    // ring's card follows after the Windows tooltip reshow delay (a fifth of the double-click time, 100 ms by default)
    UINT HoverDelay() { return 1500; }
    UINT HoverReshowDelay() { return (std::max)(50u, ::GetDoubleClickTime() / 5); }
    // half the system hover rectangle (4 x 4 px by default): moving less than this still counts as resting
    int HoverSlop(UINT spi) { UINT v = 4; ::SystemParametersInfoW(spi, 0, &v, 0); return static_cast<int>((std::max)(1u, v / 2)); }
    constexpr UINT_PTR HOVER_POLL_TIMER = 0x4850;  // while hovering: is the cursor still over the window?
    // (The window is layered with per-pixel alpha: between the drawn pixels the mouse is "outside", so WM_MOUSELEAVE
    // comes all the time and cannot end the hover. The cursor position is polled instead.)
}

void CTaskBarDlg::OnHoverMove(CPoint point)
{
    SetTimer(HOVER_POLL_TIMER, 100, NULL);
    if (!theApp.m_taskbar_data.show_tool_tip || m_menu_popuped || CDetailFlyout::IsOpen())
    {
        HideHoverCard();
        return;
    }
    DetailDevice device{};
    CRect group_rect;
    CPoint anchor;
    int group = -1;
    int key = -1;
    bool summary = false;
    if (m_modern_style_active)
    {
        if (m_modern_layout.HitTestDevice(point, device, group_rect, anchor, &group))
            key = static_cast<int>(device) * 1000 + group + 1;
    }
    else if (HitTestClassicDevice(point, device, group_rect, anchor))
    {
        key = static_cast<int>(device) * 1000;
    }
    else
    {
        GetClientRect(group_rect);
        key = 999999;
        summary = true;
    }
    if (key == m_hover_key)
    {
        //Still moving over the same group with no card yet: the delay counts from where the mouse stops
        if (key >= 0 && !CheckitHoverCard::IsVisible()
            && (std::abs(point.x - m_hover_rest.x) > HoverSlop(SPI_GETMOUSEHOVERWIDTH) || std::abs(point.y - m_hover_rest.y) > HoverSlop(SPI_GETMOUSEHOVERHEIGHT)))
        {
            m_hover_rest = point;
            SetTimer(HOVER_TIMER, HoverDelay(), NULL);
        }
        return;
    }
    m_hover_key = key;
    m_hover_rest = point;
    if (key < 0)
    {
        HideHoverCard();
        return;
    }
    m_hover_rect = group_rect;
    ClientToScreen(m_hover_rect);
    m_hover_device = device;
    m_hover_group = group;
    m_hover_summary = summary;
    SetTimer(HOVER_TIMER, CheckitHoverCard::IsVisible() ? HoverReshowDelay() : HoverDelay(), NULL);
}

void CTaskBarDlg::ShowHoverCard()
{
    KillTimer(HOVER_TIMER);
    if (m_hover_key < 0 || m_menu_popuped || CDetailFlyout::IsOpen() || !theApp.m_taskbar_data.show_tool_tip)
        return;
    // Only while the mouse is still over this window
    CPoint cursor;
    ::GetCursorPos(&cursor);
    CRect rc_wnd;
    GetWindowRect(rc_wnd);
    if (!rc_wnd.PtInRect(cursor))
    {
        m_hover_key = -1;
        return;
    }
    const bool hint = !m_hover_summary && theApp.m_taskbar_data.click_details;
    CheckitHoverCard::Show(m_hWnd, m_hover_summary ? CheckitHoverCard::Kind::Summary : CheckitHoverCard::Kind::Device,
        m_hover_device, m_hover_group, m_hover_rect, hint);
}

void CTaskBarDlg::HideHoverCard()
{
    KillTimer(HOVER_TIMER);
    CheckitHoverCard::Hide();
}

void CTaskBarDlg::UpdateToolTips()
{
    //Called once per monitor update (CTrafficMonitorDlg::OnMonitorInfoUpdated): record a sparkline sample
    AddSparklineSample();
    if (theApp.m_taskbar_data.show_tool_tip)
        CheckitHoverCard::Refresh();
}

bool CTaskBarDlg::IsItemShow(DisplayItem item)
{
    return theApp.IsTaksbarItemDisplayed(CommonDisplayItem(item));
}

bool CTaskBarDlg::IsShowCpuMemory()
{
    return (IsItemShow(TDI_CPU) || IsItemShow(TDI_MEMORY));
}

bool CTaskBarDlg::IsShowNetSpeed()
{
    return (IsItemShow(TDI_UP) || IsItemShow(TDI_DOWN));
}

bool CTaskBarDlg::IsTaskbarCloseToIconEnable(bool taskbar_wnd_on_left)
{
    //在Windows11中，当任务栏窗口显示在右侧时，如果勾选“任务栏窗口靠近图标而不是靠近任务栏窗口”会导致和图标重叠
    //因为"MSTaskSwWClass"窗口的矩形区域不再是任务栏图标最小化按钮所在区域
    return theApp.m_win_version.IsWindows11OrLater() &&
        CWindowsSettingHelper::IsTaskbarCenterAlign() && taskbar_wnd_on_left;
}

BOOL CTaskBarDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    // TODO:  在此添加额外的初始化
    SetWindowText(TASKBAR_WINDOW_NAME);
    // 检测系统是否安装了 MicrosoftWindows.Client.WebExperience (aka Windows Web Experience Pack)
    theApp.m_taskbar_data.is_windows_web_experience_detected =
        WindowsWebExperienceDetector::IsDetected();
    // 根据任务栏窗口的设置禁用必要的渲染选项，仅透明且支持D2D渲染时才会使用D2D渲染
    DisableRenderFeatureIfNecessary(m_supported_render_enums);
    //设置隐藏任务栏图标
    ModifyStyleEx(0, WS_EX_TOOLWINDOW);

    m_pDC = GetDC();

    m_hTaskbar = FindTaskbarHandle(m_is_secondary_display); //查找任务栏的句柄
    ::GetWindowRect(m_hTaskbar, m_rcTaskbar);   //获得任务栏的矩形区域

    //设置窗口透明色
    ApplyWindowTransparentColor();

    InitTaskbarWnd();
    m_connot_insert_to_task_bar = !(::SetParent(this->m_hWnd, GetParentHwnd())); //把程序窗口设置成任务栏的子窗口

    //根据已经确定的任务栏最小化窗口区域得到屏幕并获得所在屏幕的DPI（Windows 8.1及其以上）
    if (theApp.m_win_version.IsWindows8Point1OrLater())
    {
        UINT dpi_x, dpi_y;
        if (theApp.DPIFromRect(GetRectForDpiCheck(), &dpi_x, &dpi_y))
            SetDPI(dpi_x);
        else
            SetDPI(theApp.GetDpi());
    }
    else
    {
        SetDPI(theApp.GetDpi());
    }

    //设置字体
    SetTextFont();
    m_pDC->SelectObject(&m_font);

    CheckTaskbarOnTopOrBottom();
    CalculateWindowSize();
    m_rect.SetRectEmpty();
    m_rect.bottom = m_window_height;
    m_rect.right = m_rect.left + m_window_width;
    m_error_code = GetLastError();
    AdjustWindowPos(true);

    SetBackgroundColor(theApp.m_taskbar_data.back_color);

    //初始化鼠标提示
    // The mouse tip is CheckIT's hover card (HoverCard.cpp), shown from OnHoverMove

    SetTimer(TASKBAR_TIMER, 1000, NULL);

    return TRUE;  // return TRUE unless you set the focus to a control
                  // 异常: OCX 属性页应返回 FALSE
}

void CTaskBarDlg::OnCancel()
{
    // TODO: 在此添加专用代码和/或调用基类
    //SaveConfig();

    //关闭所有以任务栏窗口为父窗口的窗口
    for (const auto& item : CBaseDialog::AllUniqueHandels())
    {
        HWND parent = ::GetParent(item.second);
        if (parent == GetSafeHwnd())
        {
            ::SendMessage(item.second, WM_COMMAND, IDCANCEL, 0);
        }
    }

    DestroyWindow();
    ResetTaskbarPos();

    //CDialogEx::OnCancel();
}

void CTaskBarDlg::OnRButtonUp(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    m_menu_popuped = true;
    HideHoverCard();
    CDetailFlyout::Close();
    ITMPlugin* plugin{};
    bool is_plugin_item_clicked = (CheckClickedItem(point) && m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr);
    if (is_plugin_item_clicked)
    {
        plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
        {
            if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_RCLICKED, point.x, point.y, (void*)GetSafeHwnd(), IPluginItem::MF_TASKBAR_WND) != 0)
                return;
        }
    }

    CPoint point1;  //定义一个用于确定光标位置的位置
    GetCursorPos(&point1);  //获取当前光标的位置，以便使得菜单可以跟随光标
    CRect keyboard_anchor_rect;
    if (m_menu_from_keyboard)
    {
        // Opened from the keyboard: anchor the menu at the window instead of the mouse cursor
        GetWindowRect(keyboard_anchor_rect);
        point1.SetPoint(keyboard_anchor_rect.left, keyboard_anchor_rect.bottom);
    }
    CMenu* pMenu = (is_plugin_item_clicked ? theApp.m_taskbar_menu_plugin.GetSubMenu(0) : theApp.m_taskbar_menu.GetSubMenu(0));
    if (pMenu != nullptr)
    {
        //(No plugin popup in the menu any more: CheckIT ships no plugins, see CTrafficMonitorApp::InitMenuResourse)
        //更新插件子菜单
        theApp.UpdatePluginMenu(&theApp.m_taskbar_menu_plugin_sub_menu, plugin, 2);
        //Live texts, theme, DPI and the owner-drawn items of the Fluent menu
        CCheckitMenu::Prepare(pMenu, CheckitMenuKind::Taskbar, CheckitMenuSource::Taskbar, point1);
        //No tooltip over the menu: a hover that started before the click (or the per-second text update) re-shows it
        const bool tool_tips = (IsWindow(m_tool_tips.GetSafeHwnd()) != FALSE);
        if (tool_tips)
        {
            HideHoverCard();
            m_tool_tips.Activate(FALSE);
        }
        //弹出菜单
        if (m_menu_from_keyboard)
        {
            // Keep the menu from covering the window: place it below, or above when there is no room
            TPMPARAMS tpm_params{ sizeof(TPMPARAMS), keyboard_anchor_rect };
            if (!CCheckitMenu::Track(pMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL, point1, this, &tpm_params.rcExclude))
                pMenu->TrackPopupMenuEx(TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL, point1.x, point1.y, this, &tpm_params);
        }
        else
        {
            // Like the shell's own taskbar menus: open at the cursor but never over the taskbar (the readings stay visible)
            CRect taskbar_rect;
            HWND taskbar = ::GetAncestor(m_hWnd, GA_ROOT);
            ::GetWindowRect(taskbar != nullptr ? taskbar : m_hWnd, taskbar_rect);
            TPMPARAMS tpm_params{ sizeof(TPMPARAMS), taskbar_rect };
            if (!CCheckitMenu::Track(pMenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL | TPM_RIGHTBUTTON, point1, this, &tpm_params.rcExclude))
                pMenu->TrackPopupMenuEx(TPM_LEFTALIGN | TPM_TOPALIGN | TPM_VERTICAL | TPM_RIGHTBUTTON, point1.x, point1.y, this, &tpm_params);
        }
        if (tool_tips && IsWindow(m_tool_tips.GetSafeHwnd()))
            m_tool_tips.Activate(TRUE);
    }
    // From OnContextMenu the current message is WM_CONTEXTMENU: Default() would forward it to the taskbar (our parent)
    if (!m_menu_from_keyboard)
        CDialogEx::OnRButtonUp(nFlags, point1);
}

void CTaskBarDlg::OnInitMenu(CMenu* pMenu)
{
    CDialogEx::OnInitMenu(pMenu);

    //Check / radio states of every command of the menu (the floating window's too)
    CCheckitMenu::UpdateStates(pMenu);
    pMenu->CheckMenuItem(ID_SHOW_MAIN_WND, MF_BYCOMMAND | (!theApp.m_cfg_data.m_hide_main_window ? MF_CHECKED : MF_UNCHECKED));

    pMenu->EnableMenuItem(ID_SELECT_ALL_CONNECTION, MF_BYCOMMAND | (theApp.m_general_data.show_all_interface ? MF_GRAYED : MF_ENABLED));
    pMenu->EnableMenuItem(ID_CHECK_UPDATE, MF_BYCOMMAND | (theApp.IsCheckingForUpdate() ? MF_GRAYED : MF_ENABLED));

    //Taskbar style: the current one as a radio item; the non-classic styles need Direct2D
    int style = theApp.m_taskbar_data.taskbar_style;
    if (style < TASKBAR_STYLE_CLASSIC || style >= TASKBAR_STYLE_COUNT)
        style = TASKBAR_STYLE_CLASSIC;
    CMenu* style_menu = pMenu;
    for (int i = 0; i < pMenu->GetMenuItemCount(); i++)
    {
        CMenu* sub_menu = pMenu->GetSubMenu(i);
        if (sub_menu != nullptr && sub_menu->GetMenuItemID(0) == ID_TASKBAR_STYLE_CLASSIC)
            style_menu = sub_menu;
    }
    style_menu->CheckMenuRadioItem(ID_TASKBAR_STYLE_CLASSIC, ID_TASKBAR_STYLE_LAST, ID_TASKBAR_STYLE_CLASSIC + style, MF_BYCOMMAND);
    //Grey them only when Direct2D cannot work here; GDI / opaque settings are switched off when a style is picked (OnTaskbarStyle)
    const bool modern_possible = IsModernStyleAvailable()
        || (CTaskBarDlgDrawCommonSupport::CheckSupport() && theApp.m_taskbar_data.update_layered_window_error_code == 0);
    const UINT modern_state = MF_BYCOMMAND | (modern_possible ? MF_ENABLED : MF_GRAYED);
    for (UINT id = ID_TASKBAR_STYLE_TILES; id <= ID_TASKBAR_STYLE_LAST; id++)
        pMenu->EnableMenuItem(id, modern_state);

    //pMenu->SetDefaultItem(ID_NETWORK_INFO);
    //设置默认菜单项
    switch (theApp.m_taskbar_data.double_click_action)
    {
    case DoubleClickAction::CONNECTION_INFO:
        pMenu->SetDefaultItem(ID_NETWORK_INFO);
        break;
    case DoubleClickAction::HISTORY_TRAFFIC:
        pMenu->SetDefaultItem(ID_TRAFFIC_HISTORY);
        break;
    case DoubleClickAction::SHOW_MORE_INFO:
        pMenu->SetDefaultItem(ID_SHOW_CPU_MEMORY2);
        break;
    case DoubleClickAction::OPTIONS:
        pMenu->SetDefaultItem(ID_OPTIONS2);
        break;
    case DoubleClickAction::TASK_MANAGER:
        pMenu->SetDefaultItem(ID_OPEN_TASK_MANAGER);
        break;
    default:
        pMenu->SetDefaultItem(-1);
        break;
    }

    //设置插件命令的勾选状态
    ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
    if (plugin != nullptr && plugin->GetAPIVersion() >= 5)
    {
        for (int i = ID_PLUGIN_COMMAND_START; i <= ID_PLUGIN_COMMAND_MAX; i++)
        {
            bool checked = (plugin->IsCommandChecked(i - ID_PLUGIN_COMMAND_START) != 0);
            pMenu->CheckMenuItem(i, MF_BYCOMMAND | (checked ? MF_CHECKED : MF_UNCHECKED));
        }
    }

    ::SendMessage(theApp.m_pMainWnd->GetSafeHwnd(), WM_TASKBAR_MENU_POPED_UP, 0, 0); //通知主窗口菜单已弹出
}

BOOL CTaskBarDlg::PreTranslateMessage(MSG* pMsg)
{
    // TODO: 在此添加专用代码和/或调用基类
    //屏蔽按回车键和ESC键退出
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE) return TRUE;
    if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_RETURN) return TRUE;

    //Details flyout: remember whether this click found a flyout open (its mouse-down may just have closed it), so the
    //button-up toggles it instead of opening it again
    if (pMsg->message == WM_LBUTTONDOWN && pMsg->hwnd == m_hWnd)
    {
        m_flyout_open_at_down = CDetailFlyout::GetDeviceOpenAtClick(pMsg->time, m_flyout_device_at_down, &m_flyout_group_at_down);
        m_lbutton_down_seen = true;
    }
    if (pMsg->message == WM_LBUTTONDBLCLK && pMsg->hwnd == m_hWnd)
        m_lbutton_down_seen = true;
    //While a flyout is the active window, the mouse-down of a click on the taskbar is used up by the activation change
    //(it closes the flyout) and never arrives here: the button-up then checks what that click closed
    if (pMsg->message == WM_LBUTTONUP && pMsg->hwnd == m_hWnd && !m_lbutton_down_seen)
        m_flyout_open_at_down = CDetailFlyout::GetDeviceClosedBeforeUp(pMsg->time, m_flyout_device_at_down, &m_flyout_group_at_down);
    if (pMsg->message == WM_LBUTTONUP && pMsg->hwnd == m_hWnd)
        m_lbutton_down_seen = false;

    //No mouse tip while a details flyout is open
    if (pMsg->hwnd == m_hWnd)
    {
        if (pMsg->message == WM_MOUSEMOVE)
            OnHoverMove(CPoint(GET_X_LPARAM(pMsg->lParam), GET_Y_LPARAM(pMsg->lParam)));
        else if (pMsg->message == WM_LBUTTONDOWN || pMsg->message == WM_RBUTTONDOWN || pMsg->message == WM_MOUSEWHEEL)
            HideHoverCard();
    }

    if (pMsg->message == WM_KEYDOWN)
    {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x80);
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000);
        bool alt = (GetKeyState(VK_MENU) & 0x8000);
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 4)
        {
            if (m_clicked_item.PluginItem()->OnKeboardEvent(pMsg->wParam, ctrl, shift, alt, (void*)GetSafeHwnd(), IPluginItem::KF_TASKBAR_WND) != 0)
                return TRUE;
        }
    }

    return CDialogEx::PreTranslateMessage(pMsg);
}

void CTaskBarDlg::OnMouseMove(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值

    CDialogEx::OnMouseMove(nFlags, point);
}

void CTaskBarDlg::OnLButtonDblClk(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    //A double-click on a device group: its first click opened the details flyout; close it, keep the double-click action,
    //and do not let the second button-up open the flyout again
    DetailDevice flyout_device{};
    CPoint flyout_anchor;
    if (HitTestDetailGroup(point, flyout_device, flyout_anchor))
    {
        CDetailFlyout::Close();
        m_ignore_next_lbutton_up = true;
    }
    if (CheckClickedItem(point) && m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)
    {
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
        {
            if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_DBCLICKED, point.x, point.y, (void*)GetSafeHwnd(), IPluginItem::MF_TASKBAR_WND) != 0)
                return;
        }
    }
    switch (theApp.m_taskbar_data.double_click_action)
    {
    case DoubleClickAction::CONNECTION_INFO:
        SendMessage(WM_COMMAND, ID_NETWORK_INFO);        //双击后弹出“连接详情”对话框
        break;
    case DoubleClickAction::HISTORY_TRAFFIC:
        SendMessage(WM_COMMAND, ID_TRAFFIC_HISTORY);        //双击后弹出“历史流量统计”对话框
        break;
    case DoubleClickAction::SHOW_MORE_INFO:
        PostMessage(WM_COMMAND, ID_SHOW_CPU_MEMORY2);       //切换显示CPU和内存利用率
        break;
    case DoubleClickAction::OPTIONS:
        SendMessage(WM_COMMAND, ID_OPTIONS2);       //双击后弹出“选项设置”对话框
        break;
    case DoubleClickAction::TASK_MANAGER:
        ShellExecuteW(NULL, _T("open"), (theApp.m_system_dir + L"\\Taskmgr.exe").c_str(), NULL, NULL, SW_NORMAL);       //打开任务管理器
        break;
    case DoubleClickAction::SEPCIFIC_APP:
        ShellExecuteW(NULL, _T("open"), (theApp.m_taskbar_data.double_click_exe).c_str(), NULL, NULL, SW_NORMAL);   //打开指定程序，默认任务管理器
        break;
    default:
        break;
    }
    //CDialogEx::OnLButtonDblClk(nFlags, point);
}

void CTaskBarDlg::OnTimer(UINT_PTR nIDEvent)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    if (nIDEvent == HOVER_POLL_TIMER)
    {
        CPoint cursor;
        ::GetCursorPos(&cursor);
        CRect rc_wnd;
        GetWindowRect(rc_wnd);
        if (!rc_wnd.PtInRect(cursor))
        {
            KillTimer(HOVER_POLL_TIMER);
            HideHoverCard();
            m_hover_key = -1;
        }
        else
        {
            ScreenToClient(&cursor);
            OnHoverMove(cursor);
        }
        return;
    }
    if (nIDEvent == HOVER_TIMER)
    {
        ShowHoverCard();
        return;
    }
    if (nIDEvent == TASKBAR_TIMER)
    {
        if (m_menu_popuped || CDetailFlyout::IsOpen())     //显示了右键菜单时（或详情浮窗打开时），不显示鼠标提示
        {
            HideHoverCard();
        }
        
        //每秒钟重新计算窗口的宽度
        CalculateWindowSize();
    }

    CDialogEx::OnTimer(nIDEvent);
}

BOOL CTaskBarDlg::OnCommand(WPARAM wParam, LPARAM lParam)
{
    // TODO: 在此添加专用代码和/或调用基类
    UINT uMsg = LOWORD(wParam);
    if (uMsg == ID_SELECT_ALL_CONNECTION || uMsg == ID_SELETE_CONNECTION
        || (uMsg > ID_SELECT_ALL_CONNECTION && uMsg <= ID_SELETE_CONNECTION_MAX))
    {
        ::SendMessage(theApp.m_pMainWnd->GetSafeHwnd(), WM_COMMAND, wParam, lParam);    //如果点击了“选择网络连接”子菜单项，将消息转发到主窗口
        return TRUE;
    }
    //CheckIT's own menu commands (Details, Copy, Logging, Import)
    if (lParam == 0 && CCheckitMenu::OnCommand(uMsg, m_hWnd))
        return TRUE;
    //Commands of the main window in this menu (floating window, connection details, settings...): handled there.
    //Posted, so a command that closes this window (Show taskbar widget) never runs inside its own message.
    if (lParam == 0 && CCheckitMenu::IsMainWindowCommand(uMsg) && theApp.m_pMainWnd != nullptr)
    {
        ::PostMessage(theApp.m_pMainWnd->GetSafeHwnd(), WM_COMMAND, MAKEWPARAM(uMsg, 0), 0);
        return TRUE;
    }

    //选择了“显示项目”中的插件项目
    if (uMsg >= ID_SHOW_PLUGIN_ITEM_START && uMsg <= ID_SHOW_PLUGIN_ITEM_MAX)
    {
        IPluginItem* item = theApp.m_plugins.GetItemByIndex(uMsg - ID_SHOW_PLUGIN_ITEM_START);
        if (item != nullptr)
        {
            bool displayed = theApp.m_taskbar_data.plugin_display_item.Contains(item->GetItemId());
            theApp.m_taskbar_data.plugin_display_item.SetStrContained(item->GetItemId(), !displayed);
            ::PostMessage(theApp.m_pMainWnd->GetSafeHwnd(), WM_REOPEN_TASKBAR_WND, 0, 0);
        }
    }
    //选择了插件命令
    if (uMsg >= ID_PLUGIN_COMMAND_START && uMsg <= ID_PLUGIN_COMMAND_MAX)
    {
        int index = uMsg - ID_PLUGIN_COMMAND_START;
        if (m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)
        {
            ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
            if (plugin != nullptr && plugin->GetAPIVersion() >= 5)
            {
                plugin->OnPluginCommand(index, (void*)GetSafeHwnd(), nullptr);
            }
        }
    }

    return CDialogEx::OnCommand(wParam, lParam);
}

void CTaskBarDlg::OnPaint()
{
    CPaintDC dc(this); // device context for painting
                       // TODO: 在此处添加消息处理程序代码
                       // 不为绘图消息调用 CDialogEx::OnPaint()
    m_last_paint_tick = GetTickCount64();
    ::GetWindowRect(m_hWnd, m_last_paint_window_rect);

    try
    {
        ShowInfo(&dc);
    }
    catch (CD3D10Exception1& ex)
    {
        DrawCommonHelper::DefaultD2DDrawCommonExceptionHandler{ex}(
            [p_window_support_wrapper = &this->m_taskbar_draw_common_window_support](CHResultException& ex)
            {
                return DrawCommonHelper::HandleIfNeedRecreate(
                    ex,
                    [p_window_support_wrapper]()
                    { p_window_support_wrapper->Get().RequestD3D10Device1Recreate(); });
            });
    }
    catch (CD2D1Exception& ex)
    {
        DrawCommonHelper::DefaultD2DDrawCommonExceptionHandler{ex}(
            [p_device_context_support_wrapper = &this->m_d2d1_device_context_support](CHResultException& ex)
            {
                return DrawCommonHelper::HandleIfD2D1DeviceNeedRecreate(
                    ex,
                    [&]()
                    { p_device_context_support_wrapper->Get().RequestD2D1DeviceRecreate(ex.GetHResult()); });
            });
    }
    catch (CDCompositionException& ex)
    {
        DrawCommonHelper::DefaultD2DDrawCommonExceptionHandler{ex}(
            [p_device_context_support_wrapper = &this->m_d2d1_device_context_support](CHResultException& ex)
            {
                p_device_context_support_wrapper->Get().RequestDCompositionDeviceRecreate(ex.GetHResult());
                return true;
            });
    }
    catch (CHResultException& ex)
    {
        DrawCommonHelper::DefaultD2DDrawCommonExceptionHandler{ex}();
    }
    catch (std::runtime_error& ex)
    {
        auto* log = ex.what();
        CCommon::WriteLog(log, theApp.m_log_path.c_str());
        // 目前只有它会主动抛异常，所有异常全部算它头上
        DrawCommonHelper::DefaultD2DDrawCommonExceptionHandler::IncreaseErrorCountManually();
        DrawCommonHelper::DefaultD2DDrawCommonExceptionHandler::HandleErrorCountIncrement();
    }

}

void CTaskBarDlg::AddHisToList(CommonDisplayItem item_type, int current_usage_percent)
{
    int& data_count{ m_history_data_count[item_type] };
    std::list<int>& list = m_map_history_data[item_type];
    //将数累加到加链表的头部，直到添加的数据数量达到TASKBAR_GRAPH_STEP的倍数时计算平均数
    if (data_count % TASKBAR_GRAPH_STEP == 0)
    {
        //计算前面累加的TASKBAR_GRAPH_STEP个数据的平均数
        if (!list.empty())
            list.front() /= TASKBAR_GRAPH_STEP;
        //将新的数据添加到末尾
        list.push_front(current_usage_percent);
    }
    else
    {
        //数累加到加链表的头部
        list.front() += current_usage_percent;
    }
    size_t graph_max_length = m_item_rects[item_type].Width();
    //判断是否超过最大长度，如果超过，将链表尾部数据移除
    if (list.size() > graph_max_length)
    {
        list.pop_back();
    }
    data_count++;
}

int CTaskBarDlg::CalculateNetspeedPercent(unsigned __int64 net_speed)
{
    int percet = 0;
    unsigned __int64 max_value{ theApp.m_taskbar_data.GetNetspeedFigureMaxValueInBytes() };

    if (net_speed >= max_value)
        percet = 100;
    else if (max_value > 0)
        percet = net_speed * 100 / max_value;
    return percet;
}

bool CTaskBarDlg::CheckClickedItem(CPoint point)
{
    for (const auto& item : m_item_rects)
    {
        if (item.second.PtInRect(point))
        {
            m_clicked_item = item.first;
            return true;
        }
    }
    m_clicked_item = TDI_UP;
    return false;
}

void CTaskBarDlg::TryDrawGraph(IDrawCommon& drawer, const CRect& value_rect, CommonDisplayItem item_type)
{
    std::list<int>& list = m_map_history_data[item_type];
    COLORREF graph_color = theApp.m_taskbar_data.GetUsageGraphColor();
    if (theApp.m_taskbar_data.show_graph_dashed_box)
        drawer.DrawRectOutLine(value_rect, graph_color, 1, true);
    int i{ -1 };
    for (int value : list)
    {
        i++;
        if (i == 0)     //不绘制链表头部的数据，因为在累加中，还未取平均数
            continue;
        if (i >= value_rect.Width())
            break;
        //限制范围
        if (value > 100)
            value = 100;
        if (value < 0)
            value = 0;
        //从右往左画线
        CPoint start_point = CPoint(value_rect.right - i, value_rect.bottom);
        int height = value * value_rect.Height() / 100;
        drawer.DrawLine(start_point, height, graph_color);
    }
}

void CTaskBarDlg::OnClose()
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    ::SendMessage(theApp.m_pMainWnd->GetSafeHwnd(), WM_TASKBAR_WND_CLOSED, 0, 0);

    CDialogEx::OnClose();
}

void CTaskBarDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    if (m_ignore_next_lbutton_up)
    {
        //The second button-up of a double-click on a device group
        m_ignore_next_lbutton_up = false;
        m_flyout_open_at_down = false;
        CDialogEx::OnLButtonUp(nFlags, point);
        return;
    }
    if (CheckClickedItem(point) && m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr)
    {
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
        if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
        {
            if (m_clicked_item.PluginItem()->OnMouseEvent(IPluginItem::MT_LCLICKED, point.x, point.y, (void*)GetSafeHwnd(), IPluginItem::MF_TASKBAR_WND) != 0)
                return;
        }
    }

    if (ToggleDetailFlyout(point))
        return;

    CDialogEx::OnLButtonUp(nFlags, point);
}

bool CTaskBarDlg::HitTestDetailGroup(CPoint point, DetailDevice& device, CPoint& anchor, int* group) const
{
    if (!theApp.m_taskbar_data.click_details)
        return false;
    //Modern styles hit-test the device group; in Laptop mode even Classic opens the 5-device flyout
    if (m_modern_style_active)
    {
        CRect group_rect;
        return m_modern_layout.HitTestDevice(point, device, group_rect, anchor, group);
    }
    if (!theApp.m_taskbar_data.laptop_mode)
    {
        if (group != nullptr)
            *group = -1;
        CRect group_rect;
        return HitTestClassicDevice(point, device, group_rect, anchor);
    }
    auto device_for = [](DisplayItem type, DetailDevice& out) -> bool
    {
        switch (type)
        {
        case TDI_CPU: case TDI_CPU_TEMP: case TDI_CPU_FREQ: out = DetailDevice::CPU; return true;
        case TDI_GPU_USAGE: case TDI_GPU_TEMP: case TDI_GPU_VRAM: out = DetailDevice::GPU; return true;
        case TDI_MEMORY: out = DetailDevice::RAM; return true;
        case TDI_MAIN_BOARD_TEMP: out = DetailDevice::BOARD; return true;
        case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED: out = DetailDevice::NET; return true;
        case TDI_HDD_USAGE: case TDI_HDD_TEMP: out = DetailDevice::DISK; return true;
        default: return false;
        }
    };
    if (group != nullptr)
        *group = -1;
    for (const auto& entry : m_item_rects)
    {
        if (!entry.first.IsPlugin() && !entry.second.IsRectEmpty() && entry.second.PtInRect(point))
        {
            if (device_for(entry.first.ItemType(), device))
            {
                anchor = entry.second.CenterPoint();
                return true;
            }
        }
    }
    CRect client;
    GetClientRect(client);
    if (!client.PtInRect(point))
        return false;
    const unsigned int mask = theApp.m_taskbar_data.EffectiveLaptopItems();
    if (mask & TaskBarSettingData::LAPTOP_ITEM_CPU) device = DetailDevice::CPU;
    else if (mask & TaskBarSettingData::LAPTOP_ITEM_GPU) device = DetailDevice::GPU;
    else if (mask & TaskBarSettingData::LAPTOP_ITEM_RAM) device = DetailDevice::RAM;
    else if (mask & TaskBarSettingData::LAPTOP_ITEM_BOARD) device = DetailDevice::BOARD;
    else device = DetailDevice::NET;
    anchor = client.CenterPoint();
    return true;
}

bool CTaskBarDlg::HitTestClassicDevice(CPoint point, DetailDevice& device, CRect& group_rect, CPoint& anchor) const
{
    //Classic: each item belongs to a device (CPU usage / temperature / frequency -> CPU, ...); the hover card and the
    //details anchor on the area of all the items of that device
    auto device_for = [](DisplayItem type, DetailDevice& out) -> bool
    {
        switch (type)
        {
        case TDI_CPU: case TDI_CPU_TEMP: case TDI_CPU_FREQ: out = DetailDevice::CPU; return true;
        case TDI_GPU_USAGE: case TDI_GPU_TEMP: case TDI_GPU_VRAM: out = DetailDevice::GPU; return true;
        case TDI_MEMORY: out = DetailDevice::RAM; return true;
        case TDI_MAIN_BOARD_TEMP: out = DetailDevice::BOARD; return true;
        case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED: out = DetailDevice::NET; return true;
        case TDI_HDD_USAGE: case TDI_HDD_TEMP: out = DetailDevice::DISK; return true;
        default: return false;
        }
    };
    bool found = false;
    for (const auto& entry : m_item_rects)
    {
        if (!entry.first.IsPlugin() && !entry.second.IsRectEmpty() && entry.second.PtInRect(point) && device_for(entry.first.ItemType(), device))
        {
            found = true;
            break;
        }
    }
    if (!found)
        return false;
    group_rect.SetRectEmpty();
    for (const auto& entry : m_item_rects)
    {
        DetailDevice other{};
        if (!entry.first.IsPlugin() && !entry.second.IsRectEmpty() && device_for(entry.first.ItemType(), other) && other == device)
            group_rect.UnionRect(group_rect, entry.second);
    }
    anchor = group_rect.CenterPoint();
    return true;
}

bool CTaskBarDlg::ToggleDetailFlyout(CPoint point)
{
    const bool open_at_down = m_flyout_open_at_down;
    m_flyout_open_at_down = false;
    DetailDevice device{};
    CPoint anchor;
    int group = -1;         //FAN / SENSOR: the ring settings group (several SENSOR groups each have their own flyout)
    if (!HitTestDetailGroup(point, device, anchor, &group))
        return false;
    //A click on the group whose flyout is open (or was, until this click deactivated it) closes it; another group switches.
    //In single-item Laptop mode, clicking that lone item always toggles the flyout off even after switching devices inside it.
    const bool custom = (device == DetailDevice::FAN || device == DetailDevice::SENSOR);
    const unsigned int lmask = theApp.m_taskbar_data.EffectiveLaptopItems();
    const bool single_laptop_group = theApp.m_taskbar_data.laptop_mode && (lmask & (lmask - 1)) == 0;
    if (open_at_down && (single_laptop_group || (m_flyout_device_at_down == device && (!custom || m_flyout_group_at_down == group))))
    {
        CDetailFlyout::Close();
        return true;
    }
    HideHoverCard();
    ClientToScreen(&anchor);
    return CDetailFlyout::Open(device, GetSafeHwnd(), anchor, group);
}

bool CTaskBarDlg::OpenDetailsFromMenu(DetailDevice device, int group, CPoint menu_point)
{
    //At the device's ring when a modern style shows it; else where the menu was opened, kept inside this window
    CPoint anchor;
    if (m_modern_style_active && m_modern_layout.FindDevice(device, group, anchor))
    {
        ClientToScreen(&anchor);
    }
    else
    {
        CRect rect;
        GetWindowRect(rect);
        anchor.x = (std::max)(rect.left, (std::min)(menu_point.x, rect.right - 1));
        anchor.y = rect.CenterPoint().y;
    }
    HideHoverCard();
    return CDetailFlyout::Open(device, GetSafeHwnd(), anchor, group);
}

void CTaskBarDlg::OnMeasureItem(int nIDCtl, LPMEASUREITEMSTRUCT lpMeasureItemStruct)
{
    if (!CCheckitMenu::OnMeasureItem(lpMeasureItemStruct))
        CDialogEx::OnMeasureItem(nIDCtl, lpMeasureItemStruct);
}

void CTaskBarDlg::OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct)
{
    if (!CCheckitMenu::OnDrawItem(lpDrawItemStruct))
        CDialogEx::OnDrawItem(nIDCtl, lpDrawItemStruct);
}

LRESULT CTaskBarDlg::OnMenuChar(UINT nChar, UINT nFlags, CMenu* pMenu)
{
    bool handled = false;
    const LRESULT result = CCheckitMenu::OnMenuChar(nChar, pMenu != nullptr ? pMenu->GetSafeHmenu() : nullptr, handled);
    return handled ? result : CDialogEx::OnMenuChar(nChar, nFlags, pMenu);
}

afx_msg LRESULT CTaskBarDlg::OnExitmenuloop(WPARAM wParam, LPARAM lParam)
{
    m_menu_popuped = false;
    return 0;
}


afx_msg LRESULT CTaskBarDlg::OnTabletQuerysystemgesturestatus(WPARAM wParam, LPARAM lParam)
{
    return 0;
}


BOOL CTaskBarDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
    if (zDelta >= 120 || zDelta <= -120)
    {
        CPoint point = pt;
        ScreenToClient(&point);
        ITMPlugin* plugin{};
        bool is_plugin_item_clicked = (CheckClickedItem(point) && m_clicked_item.IsPlugin() && m_clicked_item.PluginItem() != nullptr);
        if (is_plugin_item_clicked)
        {
            plugin = theApp.m_plugins.GetPluginByItem(m_clicked_item.PluginItem());
            if (plugin != nullptr && plugin->GetAPIVersion() >= 3)
            {
                IPluginItem::MouseEventType type;
                if (zDelta > 0)
                    type = IPluginItem::MT_WHEEL_UP;
                else
                    type = IPluginItem::MT_WHEEL_DOWN;
                if (m_clicked_item.PluginItem()->OnMouseEvent(type, point.x, point.y, (void*)GetSafeHwnd(), IPluginItem::MF_TASKBAR_WND) != 0)
                    return TRUE;
            }
        }
    }

    return CDialogEx::OnMouseWheel(nFlags, zDelta, pt);
}


/////////////////////////////////////////////////////////////////////////////
// Accessibility: UI Automation provider and keyboard access to the context menu

void CTaskBarDlg::BuildUiaItems(std::vector<UiaMetricItem>& items) const
{
    items.clear();
    for (const auto& item : m_item_widths)
    {
        if (item.IsPlugin() && item.PluginItem() == nullptr)
            continue;
        UiaMetricItem uia_item;
        const wchar_t* key_name = item.GetItemIniKeyName();
        uia_item.id = (key_name != nullptr ? key_name : L"");
        uia_item.name = item.GetItemName().GetString();
        uia_item.value = item.GetItemValueText(false).GetString();
        auto iter = m_item_rects.find(item);
        if (iter != m_item_rects.end())
            uia_item.rect = iter->second;
        items.push_back(std::move(uia_item));
    }
    //FAN / SENSOR rings have no display item: list them too, so screen readers see every ring on the taskbar
    if (m_modern_style_active)
    {
        std::vector<CTaskBarModernLayout::CustomGroupInfo> custom;
        m_modern_layout.GetCustomGroups(custom);
        for (const auto& group : custom)
        {
            UiaMetricItem uia_item;
            uia_item.id = L"ring_" + std::to_wstring(group.config);
            uia_item.name = group.label;
            RingGroupValue value;
            if (CRingEngine::Instance().GetGroupValue(group.config, value) && value.valid)
            {
                uia_item.value = value.number;
                if (value.type == RingSensorKind::Temperature)
                    uia_item.value += CRingEngine::TemperatureUnit();
                else if (value.unit == L"%")
                    uia_item.value += value.unit;
                else if (!value.unit.empty())
                    uia_item.value += L' ' + value.unit;
            }
            else
            {
                uia_item.value = L"--";
            }
            uia_item.rect = group.rect;
            items.push_back(std::move(uia_item));
        }
    }
}

void CTaskBarDlg::UpdateUiaSnapshot()
{
    if (m_uia_root == nullptr)
        return;
    std::vector<UiaMetricItem> items;
    BuildUiaItems(items);
    m_uia_root->UpdateItems(std::move(items));
}

void CTaskBarDlg::AnnounceReadings()
{
    if (m_uia_root == nullptr)
    {
        m_uia_root = CUiaMetricsRoot::Create(m_hWnd, CCommon::LoadText(L"TXT_ACC_TASKBAR_WINDOW"));
        if (m_uia_root == nullptr)
            return;
    }
    std::vector<UiaMetricItem> items;
    BuildUiaItems(items);
    std::wstring summary = CUiaMetricsRoot::BuildSummary(items);
    m_uia_root->UpdateItems(std::move(items));
    if (summary.empty())
        summary = CCommon::LoadText(L"TXT_ACC_NO_READINGS").GetString();
    m_uia_root->Announce(summary.c_str(), L"CheckIT.Summary", false);
}

LRESULT CTaskBarDlg::OnGetObject(WPARAM wParam, LPARAM lParam)
{
    if (static_cast<LONG>(lParam) == static_cast<LONG>(UiaRootObjectId))
    {
        // Create the provider lazily: no snapshot work is done until a UIA client asks for it
        if (m_uia_root == nullptr)
        {
            m_uia_root = CUiaMetricsRoot::Create(m_hWnd, CCommon::LoadText(L"TXT_ACC_TASKBAR_WINDOW"));
            UpdateUiaSnapshot();
        }
        LRESULT result{};
        if (m_uia_root != nullptr && m_uia_root->HandleGetObject(wParam, lParam, result))
            return result;
    }
    return Default();
}

void CTaskBarDlg::OnContextMenu(CWnd* pWnd, CPoint point)
{
    // Mouse right clicks are handled in OnRButtonUp. Only Shift+F10 and the Menu key,
    // which arrive with the point (-1, -1), are handled here.
    if (point.x != -1 || point.y != -1)
        return;
    m_menu_from_keyboard = true;
    OnRButtonUp(0, CPoint(-1, -1));
    m_menu_from_keyboard = false;
}

void CTaskBarDlg::OnDestroy()
{
    CDetailFlyout::Destroy();
    if (m_uia_root != nullptr)
    {
        m_uia_root->Disconnect();
        m_uia_root->Release();
        m_uia_root = nullptr;
    }
    CheckitHoverCard::Hide();
    CDialogEx::OnDestroy();
}

void CTaskBarDlg::OnAnnounceReadings()
{
    AnnounceReadings();
}

/////////////////////////////////////////////////////////////////////////////
// "Vivid" design: rounded usage bars and the network sparkline

namespace
{
    constexpr size_t SPARKLINE_SAMPLE_COUNT = 30;                   // about 30 seconds at the default monitor interval
    constexpr unsigned __int64 SPARKLINE_MIN_SCALE = 64 * 1024;     // bytes/s: idle traffic stays near the baseline
    constexpr int USAGE_UNDERLINE_HEIGHT = 2;                       // logical pixels
    constexpr int USAGE_UNDERLINE_CLEARANCE = 1;                    // logical pixels between the text baseline and the underline
    constexpr BYTE BAR_TRACK_ALPHA = 46;                            // 18 %
    constexpr BYTE BAR_FILL_ALPHA_START = 153;                      // 60 %
    constexpr BYTE SPARKLINE_FILL_ALPHA_DARK = 77;                  // 30 %: the sparkline is behind the text
    constexpr BYTE SPARKLINE_FILL_ALPHA_LIGHT = 51;                 // 20 %
    constexpr BYTE SPARKLINE_STROKE_ALPHA = 166;                    // 65 %
}

void CTaskBarDlg::AddSparklineSample()
{
    //The Sparkline style's per-device graphs sample here too (whatever the style, so they are full when it is chosen)
    CTaskBarModernLayout::RecordHistory();
    m_sparkline_up.push_back(theApp.m_out_speed);
    m_sparkline_down.push_back(theApp.m_in_speed);
    while (m_sparkline_up.size() > SPARKLINE_SAMPLE_COUNT)
        m_sparkline_up.pop_front();
    while (m_sparkline_down.size() > SPARKLINE_SAMPLE_COUNT)
        m_sparkline_down.pop_front();
}

bool CTaskBarDlg::IsD2DRenderer() const
{
    return m_supported_render_enums.GetAutoFitEnum() != DrawCommonHelper::RenderType::DEFAULT;
}

bool CTaskBarDlg::IsContentRetained() const
{
    //Direct2D draws into a layered window (UpdateLayeredWindowIndirect) or a DirectComposition surface: the frame stays on
    //screen until the next one. A GDI window can be painted over by the taskbar, so it keeps the periodic repaint.
    return IsD2DRenderer();
}

void CTaskBarDlg::OnTaskbarTimer()
{
    AdjustWindowPos();
    if (!IsContentRetained())
    {
        Invalidate(FALSE);
        return;
    }
    //The values are drawn when they change (CTrafficMonitorDlg::OnMonitorInfoUpdated); here only a move or resize, and a
    //slow safety repaint for anything else that changes the look without asking for a repaint
    CRect window_rect;
    ::GetWindowRect(m_hWnd, window_rect);
    if (window_rect != m_last_paint_window_rect || GetTickCount64() - m_last_paint_tick >= REPAINT_SAFETY_MS)
        Invalidate(FALSE);
}

bool CTaskBarDlg::IsTaskbarLight() const
{
    const COLORREF& bk{ theApp.m_taskbar_data.back_color };
    return (GetRValue(bk) + GetGValue(bk) + GetBValue(bk)) / 3 >= 128;
}

bool CTaskBarDlg::HasRoundedUsageBar(const CommonDisplayItem& item) const
{
    const auto& data = theApp.m_taskbar_data;
    if (!data.rounded_usage_bar || data.cm_graph_type)
        return false;
    if (item.IsPlugin())
    {
        IPluginItem* plugin_item = item.PluginItem();
        if (plugin_item == nullptr || plugin_item->IsCustomDraw() || !data.show_status_bar)
            return false;
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(plugin_item);
        return plugin != nullptr && plugin->GetAPIVersion() >= 6 && plugin_item->IsDrawResourceUsageGraph();
    }
    switch (item.ItemType())
    {
    case TDI_CPU: case TDI_MEMORY: case TDI_GPU_USAGE: case TDI_HDD_USAGE: case TDI_GPU_VRAM:
    case TDI_CPU_TEMP: case TDI_GPU_TEMP: case TDI_HDD_TEMP: case TDI_MAIN_BOARD_TEMP:
        return data.show_status_bar;
    case TDI_UP: case TDI_DOWN: case TDI_TOTAL_SPEED:
        return data.show_netspeed_figure;
    default:
        return false;
    }
}

COLORREF CTaskBarDlg::GetItemAccentColor(const CommonDisplayItem& item) const
{
    //With per-item colours (e.g. the "Vivid" preset) graphics use the label colour of the item
    const auto& data = theApp.m_taskbar_data;
    if (data.specify_each_item_color)
    {
        auto iter = data.text_colors.find(item);
        if (iter != data.text_colors.end())
            return iter->second.label;
    }
    return data.GetUsageGraphColor();
}

void CTaskBarDlg::DrawRoundedUsageBar(IDrawCommon& drawer, const CRect& item_rect, const CRect& value_rect, int usage_percent, COLORREF color)
{
    if (usage_percent > 100)
        usage_percent = 100;
    if (usage_percent < 0)
        usage_percent = 0;
    const int bar_height = max(DPI(USAGE_UNDERLINE_HEIGHT), 1);
    //The value is drawn vertically centred in value_rect: put the underline just below its baseline...
    int top = value_rect.top + (value_rect.Height() - m_value_text_height) / 2 + m_value_text_ascent + DPI(USAGE_UNDERLINE_CLEARANCE);
    //...but inside the item's own row (in the 2-row layout the row below starts at its bottom) and inside the window
    const int bottom_limit = min(static_cast<int>(value_rect.bottom), m_window_height);
    if (top + bar_height > bottom_limit)
        top = bottom_limit - bar_height;
    top = max(top, max(static_cast<int>(value_rect.top), 0));
    //Full width of the item: the track length does not change with the value text, and is the same for both rows of a column
    CRect bar{ item_rect.left, top, item_rect.right, top + bar_height };
    if (bar.Width() < bar_height * 2)
        return;
    const int radius = bar_height / 2;
    //Track
    drawer.FillRoundRect(bar, radius, color, BAR_TRACK_ALPHA);
    //Fill, at least a full circle so a small value is still visible
    if (usage_percent > 0)
    {
        CRect fill{ bar };
        fill.right = bar.left + max(bar.Width() * usage_percent / 100, bar_height);
        if (fill.right > bar.right)
            fill.right = bar.right;
        drawer.FillRoundRectGradient(fill, radius, color, BAR_FILL_ALPHA_START, 255);
    }
}

void CTaskBarDlg::LayoutNetSparkline()
{
    //The sparkline is a background layer inside the rects the network items already occupy: it never changes the size
    m_sparkline_up_rect.SetRectEmpty();
    m_sparkline_down_rect.SetRectEmpty();
    if (!theApp.m_taskbar_data.show_net_sparkline)
        return;
    const CRect* up_rect{};
    const CRect* down_rect{};
    const CRect* total_rect{};
    for (const auto& item : m_item_widths)
    {
        if (item.IsPlugin())
            continue;
        auto iter = m_item_rects.find(item);
        if (iter == m_item_rects.end() || iter->second.IsRectEmpty())
            continue;
        if (item.ItemType() == TDI_UP)
            up_rect = &iter->second;
        else if (item.ItemType() == TDI_DOWN)
            down_rect = &iter->second;
        else if (item.ItemType() == TDI_TOTAL_SPEED)
            total_rect = &iter->second;
    }
    const CRect window_rect{ 0, 0, m_window_width, m_window_height };
    auto clip = [&](const CRect& rect)
    {
        CRect result;
        result.IntersectRect(rect, window_rect);
        return result;
    };
    if (up_rect == nullptr && down_rect == nullptr)
    {
        //Only the total speed is shown: both series behind it
        if (total_rect != nullptr)
            m_sparkline_up_rect = m_sparkline_down_rect = clip(*total_rect);
        return;
    }
    //Each series behind its own item...
    if (up_rect != nullptr)
        m_sparkline_up_rect = clip(*up_rect);
    if (down_rect != nullptr)
        m_sparkline_down_rect = clip(*down_rect);
    //...except in the 2-row layout when up and down share a column: both series span the whole column
    if (up_rect != nullptr && down_rect != nullptr && IsTasksbarOnTopOrBottom() && !theApp.m_taskbar_data.horizontal_arrange
        && up_rect->left == down_rect->left && up_rect->right == down_rect->right && up_rect->top != down_rect->top)
    {
        CRect column;
        column.UnionRect(up_rect, down_rect);
        m_sparkline_up_rect = m_sparkline_down_rect = clip(column);
    }
}

void CTaskBarDlg::DrawNetSparkline(IDrawCommon& drawer)
{
    if ((m_sparkline_up_rect.IsRectEmpty() && m_sparkline_down_rect.IsRectEmpty()) || !NormalizeSparklineValues())
        return;

    const bool light = IsTaskbarLight();
    auto series_color = [&](DisplayItem item_type) -> COLORREF
    {
        if (theApp.m_taskbar_data.specify_each_item_color)
            return GetItemAccentColor(item_type);
        return CTaskbarDefaultStyle::GetVividMetricColor(item_type, light);
    };
    //Low alpha: the text is drawn on top of it
    const BYTE fill_alpha = (light ? SPARKLINE_FILL_ALPHA_LIGHT : SPARKLINE_FILL_ALPHA_DARK);
    const float stroke_width = max(1.f, static_cast<float>(GetDPI()) / 96.f);
    //Keep the stroke and its round caps inside the item area
    const int inset = static_cast<int>(stroke_width / 2.f + 0.5f);
    auto plot_rect = [inset](CRect rect)
    {
        rect.DeflateRect(inset, inset);
        return rect;
    };
    //Download behind, upload in front (when they share an area)
    if (!m_sparkline_down_rect.IsRectEmpty())
        drawer.DrawAreaSeries(plot_rect(m_sparkline_down_rect), m_sparkline_down_values.data(), static_cast<int>(m_sparkline_down_values.size()),
            series_color(TDI_DOWN), fill_alpha, stroke_width, SPARKLINE_STROKE_ALPHA);
    if (!m_sparkline_up_rect.IsRectEmpty())
        drawer.DrawAreaSeries(plot_rect(m_sparkline_up_rect), m_sparkline_up_values.data(), static_cast<int>(m_sparkline_up_values.size()),
            series_color(TDI_UP), fill_alpha, stroke_width, SPARKLINE_STROKE_ALPHA);
}

bool CTaskBarDlg::NormalizeSparklineValues()
{
    if (m_sparkline_up.size() < 2 || m_sparkline_up.size() != m_sparkline_down.size())
        return false;
    //Scale to the highest visible value, with a floor so idle traffic is not drawn as full-height noise
    unsigned __int64 max_value = SPARKLINE_MIN_SCALE;
    for (size_t i = 0; i < m_sparkline_up.size(); i++)
        max_value = max(max_value, max(m_sparkline_up[i], m_sparkline_down[i]));
    //The value buffers are members: no allocation once they reached the sample count
    m_sparkline_up_values.resize(m_sparkline_up.size());
    m_sparkline_down_values.resize(m_sparkline_down.size());
    for (size_t i = 0; i < m_sparkline_up.size(); i++)
    {
        m_sparkline_up_values[i] = static_cast<float>(static_cast<double>(m_sparkline_up[i]) / max_value);
        m_sparkline_down_values[i] = static_cast<float>(static_cast<double>(m_sparkline_down[i]) / max_value);
    }
    return true;
}

/////////////////////////////////////////////////////////////////////////////
// Taskbar styles "Tiles", "Rings" and "Capsule"

bool CTaskBarDlg::IsModernStyleAvailable() const
{
    return IsD2DRenderer();
}

int CTaskBarDlg::LayoutModernItems(const CTaskBarModernLayout::Settings& settings)
{
    const int edge = DPI(2);
    std::vector<CommonDisplayItem> items;
    items.reserve(m_item_widths.size());
    for (const auto& item : m_item_widths)
    {
        //The compact form (no room beside the taskbar buttons): each device shows its usage only
        if (m_modern_compact && !item.IsPlugin())
        {
            const DisplayItem type = item.ItemType();
            if (type == TDI_CPU_TEMP || type == TDI_GPU_TEMP || type == TDI_HDD_TEMP || type == TDI_CPU_FREQ || type == TDI_GPU_VRAM)
            {
                m_item_rects[item] = CRect();
                continue;
            }
        }
        items.push_back(item);
    }
    int x = m_modern_layout.Layout(settings, items, edge, m_item_rects);
    if (x < 0)
        return -1;

    //Plugin items keep their classic drawing, after the groups, in the classic 2-row arrangement
    m_modern_plugins.clear();
    std::vector<const ItemWidthInfo*> plugins;
    for (const auto& item : m_item_widths)
    {
        if (!item.IsPlugin())
            continue;
        if (m_modern_drop_plugins)      //no room beside the taskbar buttons
            m_item_rects[item] = CRect();
        else
            plugins.push_back(&item);
    }
    if (!plugins.empty() && m_modern_layout.HasGroups())
        x += m_modern_layout.GetGroupGap();
    const int height = settings.window_height;
    const int margin = DPI(theApp.m_taskbar_data.vertical_margin);
    const int y_up = -margin / 2;
    const int y_down = y_up + height / 2 + margin;
    for (size_t i = 0; i < plugins.size(); i++)
    {
        if (i > 0)
            x += DPI(theApp.m_taskbar_data.item_space);
        const ItemWidthInfo& first = *plugins[i];
        if (theApp.m_taskbar_data.horizontal_arrange)
        {
            //Horizontal arrangement: one row, label left of the value (as in the classic layout)
            const int width = first.item_width.TotalWidth();
            m_item_rects[first] = CRect(x, 0, x + width, height);
            m_modern_plugins.push_back({ first, first.item_width.label_width, false });
            x += width;
            continue;
        }
        const bool pair = !first.IsDoubleLineExclusive() && i + 1 < plugins.size() && !plugins[i + 1]->IsDoubleLineExclusive();
        if (pair)
        {
            const ItemWidthInfo& second = *plugins[i + 1];
            const int width = max(first.item_width.TotalWidth(), second.item_width.TotalWidth());
            m_item_rects[first] = CRect(x, y_up, x + width, y_up + height / 2);
            m_item_rects[second] = CRect(x, y_down, x + width, y_down + height / 2);
            m_modern_plugins.push_back({ first, first.item_width.label_width, false });
            m_modern_plugins.push_back({ second, second.item_width.label_width, false });
            x += width;
            i++;
        }
        else
        {
            //Double-line item, or the last one: the full height, label over value
            const int width = first.item_width.MaxWidth();
            m_item_rects[first] = CRect(x, 0, x + width, height);
            m_modern_plugins.push_back({ first, first.item_width.label_width, true });
            x += width;
        }
    }
    return x + edge;
}

bool CTaskBarDlg::s_modern_fallback = false;

bool CTaskBarDlg::ApplyModernLayout()
{
    m_modern_plugins.clear();
    m_modern_level = -1;
    m_modern_compact = false;
    m_modern_drop_plugins = false;
    m_modern_dropped = 0;
    m_modern_available = -1;
    const int style = theApp.m_taskbar_data.taskbar_style;
    if (style <= TASKBAR_STYLE_CLASSIC || style >= TASKBAR_STYLE_COUNT)
        return false;
    //The styles need Direct2D, a horizontal taskbar and the normal colours (high contrast keeps the classic layout)
    if (!IsModernStyleAvailable() || !IsTasksbarOnTopOrBottom() || UseHighContrastColors() || m_font.m_hObject == NULL)
        return false;
    LOGFONT lf{};
    if (m_font.GetLogFont(&lf) == 0 || lf.lfHeight == 0)
        return false;

    const int classic_width = m_window_width;
    const auto classic_rects = m_item_rects;
    CTaskBarModernLayout::Settings settings;
    settings.style = style;
    settings.dpi = GetDPI();
    settings.window_height = m_window_height;      // the classic height (lower in the horizontal arrangement): never changed
    settings.font_em = static_cast<float>(std::abs(lf.lfHeight));
    settings.font_name = theApp.m_taskbar_data.font.name;
    settings.light = (m_light_override >= 0) ? (m_light_override != 0) : CWindowsSettingHelper::IsWindows10LightTheme();
    settings.laptop_mode = theApp.m_taskbar_data.laptop_mode;
    settings.laptop_items = theApp.m_taskbar_data.EffectiveLaptopItems();

    //Hard budget: never wider than the classic layout + 10 % (lite build + 25 %; FAN / SENSOR groups have no classic counterpart: they add their
    //own width, CheckitRings.h width rule), and never wider than the room beside the taskbar buttons. Tighten level by level
    //(gaps, then the mainboard label, then smaller graphics). Beside the taskbar buttons a style that still does not fit
    //goes on: the compact form (each device shows its usage only), then without the plugin items, then whole groups are left
    //out from the end (the first group and the network stay as long as possible). It never draws over the taskbar buttons:
    //what still does not fit falls back to Classic (FitClassicToAvailableWidth).
    const int max_width = CTaskBarModernLayout::GetMaxWidth(classic_width, GetDPI(), style);
    const int available = GetAvailableWidth();
    m_modern_available = available;
    int width = -1;
    int budget = max_width;
    int level = 0;
    bool fits = false;
    auto attempt = [&](int at_level)
    {
        settings.tighten_level = at_level;
        width = LayoutModernItems(settings);
        if (width < 0)
            return false;
        budget = max_width + m_modern_layout.GetAddedWidth();
        if (available > 0)
            budget = (std::min)(budget, available);
        return width <= budget;
    };
    for (; level <= CTaskBarModernLayout::MAX_TIGHTEN_LEVEL; level++)
    {
        fits = attempt(level);
        if (fits || width < 0)
            break;
    }
    if (level > CTaskBarModernLayout::MAX_TIGHTEN_LEVEL)
        level = CTaskBarModernLayout::MAX_TIGHTEN_LEVEL;
    if (!fits && width >= 0 && available > 0)
    {
        m_modern_compact = true;
        fits = attempt(level);
        if (!fits && width >= 0 && !m_modern_plugins.empty())
        {
            m_modern_drop_plugins = true;
            fits = attempt(level);
        }
        if (!fits && width >= 0)
        {
            //From the end: the other groups first, then the network; the first group always stays
            const int count = (std::min)(64, m_modern_layout.GetBuiltGroupCount());
            std::vector<int> order;
            for (int i = count - 1; i >= 1; i--)
            {
                if (!m_modern_layout.IsBuiltNetGroup(i))
                    order.push_back(i);
            }
            for (int i = count - 1; i >= 1; i--)
            {
                if (m_modern_layout.IsBuiltNetGroup(i))
                    order.push_back(i);
            }
            for (int index : order)
            {
                settings.drop_groups |= (1ULL << index);
                m_modern_dropped++;
                fits = attempt(level);
                if (fits || width < 0)
                    break;
            }
        }
    }
    s_modern_fallback = (!fits && width >= 0);
    m_modern_classic_width = classic_width;
    m_modern_budget = budget;
    m_modern_width = width;
    const int log_state = style * 10 + (width < 0 ? 9 : level) + (fits ? 0 : 100) + (m_modern_compact ? 1000 : 0) + (m_modern_drop_plugins ? 2000 : 0)
        + m_modern_dropped * 10000;
    if ((level > 0 || !fits) && log_state != m_modern_log_state)
    {
        CString info;
        const int added = m_modern_layout.GetAddedWidth();
        CString allowance;
        allowance.Format(_T("classic %d px + %d %%%s = %d px%s"), classic_width, CTaskBarModernLayout::WIDTH_ALLOWANCE_PERCENT,
            added > 0 ? (_T(" + FAN/SENSOR groups ") + std::to_wstring(added) + _T(" px")).c_str() : _T(""), max_width + added,
            available > 0 ? (_T(", room beside the taskbar buttons ") + std::to_wstring(available) + _T(" px")).c_str() : _T(""));
        CString reduced;
        if (m_modern_compact)
            reduced += _T(", compact form (usage only)");
        if (m_modern_drop_plugins)
            reduced += _T(", without plugin items");
        if (m_modern_dropped > 0)
            reduced.AppendFormat(_T(", %d group(s) left out"), m_modern_dropped);
        if (width < 0)
            info.Format(_T("Taskbar style \"%s\": DirectWrite is not available, the classic layout is used."), CTaskBarModernLayout::GetStyleName(style));
        else if (!fits)
            info.Format(_T("Taskbar style \"%s\" does not fit its budget (%s) even at tighten level %d%s (%d px): the classic layout is used."),
                CTaskBarModernLayout::GetStyleName(style), allowance.GetString(), level, reduced.GetString(), width);
        else
            info.Format(_T("Taskbar style \"%s\" tightened to level %d%s to fit its budget (%s): %d px."),
                CTaskBarModernLayout::GetStyleName(style), level, reduced.GetString(), allowance.GetString(), width);
        CCommon::WriteLog(info, theApp.m_log_path.c_str());
    }
    m_modern_log_state = (level > 0 || !fits) ? log_state : -1;
    if (!fits)
    {
        m_item_rects = classic_rects;
        m_modern_plugins.clear();
        m_modern_compact = false;
        m_modern_drop_plugins = false;
        m_modern_dropped = 0;
        return false;
    }
    m_modern_level = level;
    m_window_width = width;
    return true;
}

void CTaskBarDlg::FitClassicToAvailableWidth()
{
    //The classic columns (the items of a column share its left edge) beside the taskbar buttons: columns are left out from
    //the end, the network columns last, the first column never; the columns after a gap move left to close it
    m_classic_dropped = 0;
    const int available = GetAvailableWidth();
    if (available <= 0 || m_window_width <= available || !IsTasksbarOnTopOrBottom())
        return;
    const int item_space = DPI(theApp.m_taskbar_data.item_space);
    struct Column
    {
        int left{}, right{};
        std::vector<CommonDisplayItem> items;
        bool net{};
    };
    std::vector<Column> columns;
    for (const auto& item : m_item_widths)
    {
        auto iter = m_item_rects.find(item);
        if (iter == m_item_rects.end() || iter->second.IsRectEmpty())
            continue;
        const CRect& rect = iter->second;
        auto column = std::find_if(columns.begin(), columns.end(), [&](const Column& c) { return c.left == rect.left; });
        if (column == columns.end())
        {
            columns.push_back(Column{ rect.left, rect.right, {}, false });
            column = columns.end() - 1;
        }
        column->right = max(column->right, static_cast<int>(rect.right));
        column->items.push_back(item);
        if (!item.IsPlugin())
        {
            const DisplayItem type = item.ItemType();
            if (type == TDI_UP || type == TDI_DOWN || type == TDI_TOTAL_SPEED)
                column->net = true;
        }
    }
    if (columns.empty())
        return;
    std::sort(columns.begin(), columns.end(), [](const Column& a, const Column& b) { return a.left < b.left; });
    const int start = columns.front().left;
    std::vector<bool> keep(columns.size(), true);
    auto total = [&]()
    {
        int x = start;
        for (size_t i = 0; i < columns.size(); i++)
        {
            if (keep[i])
                x += (columns[i].right - columns[i].left) + item_space;
        }
        return x;
    };
    std::vector<size_t> order;
    for (size_t i = columns.size() - 1; i >= 1; i--)
    {
        if (!columns[i].net)
            order.push_back(i);
    }
    for (size_t i = columns.size() - 1; i >= 1; i--)
    {
        if (columns[i].net)
            order.push_back(i);
    }
    for (size_t index : order)
    {
        if (total() <= available)
            break;
        keep[index] = false;
        m_classic_dropped += static_cast<int>(columns[index].items.size());
    }
    int x = start;
    for (size_t i = 0; i < columns.size(); i++)
    {
        const int dx = x - columns[i].left;
        for (const auto& item : columns[i].items)
        {
            CRect& rect = m_item_rects[item];
            if (keep[i])
                rect.OffsetRect(dx, 0);
            else
                rect.SetRectEmpty();
        }
        if (keep[i])
            x += (columns[i].right - columns[i].left) + item_space;
    }
    const int width = min(x, available);
    const int log_state = width * 100 + m_classic_dropped;
    if (log_state != m_classic_log_state)
    {
        CString info;
        info.Format(_T("Taskbar: the classic layout (%d px) is wider than the room beside the taskbar buttons (%d px): %d item(s) left out, %d px."),
            m_window_width, available, m_classic_dropped, width);
        CCommon::WriteLog(info, theApp.m_log_path.c_str());
        m_classic_log_state = log_state;
    }
    m_window_width = width;
}

void CTaskBarDlg::DrawModernSparkline(IDrawCommon& drawer, const CRect& rect, BYTE fill_alpha, BYTE stroke_alpha)
{
    if (rect.IsRectEmpty() || !theApp.m_taskbar_data.show_net_sparkline || !NormalizeSparklineValues())
        return;
    const bool light = m_modern_layout.IsLight();
    const float stroke_width = max(1.f, static_cast<float>(GetDPI()) / 96.f);
    //The plot reaches the bottom edge (the group shape clips it); the top keeps a little room for the stroke
    CRect plot{ rect };
    plot.top += static_cast<int>(stroke_width + 0.5f);
    drawer.DrawAreaSeries(plot, m_sparkline_down_values.data(), static_cast<int>(m_sparkline_down_values.size()),
        CTaskbarDefaultStyle::GetVividMetricColor(TDI_DOWN, light), fill_alpha, stroke_width, stroke_alpha);
    drawer.DrawAreaSeries(plot, m_sparkline_up_values.data(), static_cast<int>(m_sparkline_up_values.size()),
        CTaskbarDefaultStyle::GetVividMetricColor(TDI_UP, light), fill_alpha, stroke_width, stroke_alpha);
}

bool CTaskBarDlg::DrawModernStyle(IDrawCommon& drawer)
{
    //Only the Direct2D drawer can draw the styles (CalculateWindowSize falls back to Classic otherwise)
    if (typeid(drawer) != typeid(CTaskBarDlgDrawCommon))
        return false;
    auto& d2d_drawer = static_cast<CTaskBarDlgDrawCommon&>(drawer);
    m_modern_layout.Draw(d2d_drawer, [&](const CRect& rect, BYTE fill_alpha, BYTE stroke_alpha)
        {
            DrawModernSparkline(drawer, rect, fill_alpha, stroke_alpha);
        });
    for (const auto& plugin : m_modern_plugins)
    {
        auto iter = m_item_rects.find(plugin.item);
        if (iter != m_item_rects.end() && !iter->second.IsRectEmpty())
            DrawPluginItem(drawer, plugin.item.PluginItem(), iter->second, plugin.label_width, plugin.double_line);
    }
    return true;
}
