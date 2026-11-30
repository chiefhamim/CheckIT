// BaseDialog.cpp : 实现文件
//

#include "stdafx.h"
#include "BaseDialog.h"
#include "afxdialogex.h"
#include "IniHelper.h"
#include "TrafficMonitor.h"
#include "TrafficMonitorDlg.h"
#include "DllFunctions.h"
#include <afxpriv.h>     // CDialogTemplate
#include "DarkModeHelper.h"
#include "WindowsSettingHelper.h"
#include "CTabCtrlEx.h"
#include "LinkStatic.h"
#include "FluentControls.h"

namespace
{
    const UINT s_base_theme_message = Fluent::ThemeChangedMessage();
}

// CBaseDialog 对话框
std::map<CString, HWND> CBaseDialog::m_unique_hwnd;
int CBaseDialog::s_test_scale{ 100 };

IMPLEMENT_DYNAMIC(CBaseDialog, CDialog)

CBaseDialog::CBaseDialog(UINT nIDTemplate, CWnd* pParent /*=NULL*/)
    : CDialog(nIDTemplate, pParent)
{
    m_nDialogID = nIDTemplate;
    m_dpi = theApp.GetDpi();
}

CBaseDialog::~CBaseDialog()
{
}

void CBaseDialog::SetBackgroundColor(COLORREF color, BOOL bRepaint)
{
    if (m_brBkgr.GetSafeHandle() != NULL)
    {
        m_brBkgr.DeleteObject();
    }

    if (color != (COLORREF)-1)
    {
        m_brBkgr.CreateSolidBrush(color);
    }
    m_bk_color = color;

    if (bRepaint && GetSafeHwnd() != NULL)
    {
        Invalidate();
        UpdateWindow();
    }
}

void CBaseDialog::SetMinSize(int cx, int cy)
{
    m_min_size.cx = cx;
    m_min_size.cy = cy;
}

HWND CBaseDialog::GetUniqueHandel(LPCTSTR dlg_name)
{
    return m_unique_hwnd[dlg_name];
}

const std::map<CString, HWND>& CBaseDialog::AllUniqueHandels()
{
    return m_unique_hwnd;
}

bool CBaseDialog::IsAllDialogClosed()
{
    for (const auto& hwnd : m_unique_hwnd)
    {
        if (hwnd.second != nullptr)
            return false;
    }
    return true;
}

void CBaseDialog::LoadConfig()
{
    if (!GetDialogName().IsEmpty() && m_remember_dlg_size)
    {
        CIniHelper ini{ theApp.m_config_path };
        //载入窗口大小设置
        m_window_size.cx = ini.GetInt(_T("window_size"), GetDialogName() + _T("_width"), -1);
        m_window_size.cy = ini.GetInt(_T("window_size"), GetDialogName() + _T("_height"), -1);
    }
}

void CBaseDialog::SaveConfig() const
{
    if (!GetDialogName().IsEmpty() && m_remember_dlg_size)
    {
        CIniHelper ini{ theApp.m_config_path };
        //保存窗口大小设置
        ini.WriteInt(_T("window_size"), GetDialogName() + _T("_width"), m_window_size.cx);
        ini.WriteInt(_T("window_size"), GetDialogName() + _T("_height"), m_window_size.cy);
        ini.Save();
    }
}

void CBaseDialog::IterateControls(CWnd* pParent, std::function<void(CWnd*)> func)
{
    if (pParent == nullptr)
        return;

    // 获取第一个子控件
    CWnd* pChild = pParent->GetWindow(GW_CHILD);

    // 遍历所有子控件
    while (pChild != nullptr)
    {
        func(pChild);

        // 递归遍历子控件的子控件（处理嵌套控件）
        IterateControls(pChild, func);

        // 获取下一个兄弟控件
        pChild = pChild->GetWindow(GW_HWNDNEXT);
    }
}

void CBaseDialog::ReLoadLayoutResource()
{
    ASSERT(m_nDialogID);
    CMFCDynamicLayout* pDynamicLayout = GetDynamicLayout();
    if (pDynamicLayout)
    {
        HRSRC layoutRes = ::FindResourceW(NULL, MAKEINTRESOURCEW(m_nDialogID), RT_DIALOG_LAYOUT);
        if (layoutRes)
        {
            HGLOBAL hResData = ::LoadResource(NULL, layoutRes);
            if (hResData)
            {
                LPVOID layoutResData = ::LockResource(hResData);
                DWORD layoutResSize = ::SizeofResource(NULL, layoutRes);
                // std::wstring data(static_cast<wchar_t*>(layoutResData), layoutResSize / sizeof(wchar_t));
                pDynamicLayout->LoadResource(this, layoutResData, layoutResSize);
            }
        }
    }
}

int CBaseDialog::DPI(int pixel) const
{
    return m_dpi * pixel / 96;
}

CRect CBaseDialog::GetTextExtent(const CString& text)
{
    ASSERT(m_pDC != nullptr);   // m_pDC由OnInitDialog负责申请释放
    if (m_pDC == nullptr)
        return CRect();
    if (text.IsEmpty())
        return CRect();
    CRect text_size;
    m_pDC->DrawTextW(text, &text_size, DT_CALCRECT);    // 使用CDC::DrawTextW测量文本宽度（CDC::GetTextExtent是理论宽度，不准确）
    return text_size;
}

void CBaseDialog::RepositionTextBasedControls(const vector<CtrlTextInfo>& items, CtrlTextInfo::Width center_min_width)
{
    ASSERT(m_pDC != nullptr);   // 此方法仅在InitializeControls期间可用
    if (m_pDC == nullptr)
        return;
    int center_width = DPI(center_min_width);
    std::map<int, std::pair<int, int>> col_info;
    struct itemInfo
    {
        int col_index;
        CWnd* p;
        CRect rect;
    };
    vector<itemInfo> items_info;
    int center_left{ 0 }, center_right{ INT_MAX };

    for (const auto& item : items)
    {
        ASSERT(item.col_index != CtrlTextInfo::UN_USE);
        ASSERT(item.id != 0);
        // 获取所有列所需dx，以及左贴靠元素的右边缘center_left，右贴靠元素的左边缘center_right
        CWnd* pItem = GetDlgItem(item.id);
        if (pItem == nullptr)
            continue;
        CRect rect{};
        pItem->GetWindowRect(&rect);
        ScreenToClient(&rect);
        CString text;
        pItem->GetWindowTextW(text);
        int dx = GetTextExtent(text).Width() + DPI(item.ext_width) - rect.Width();
        if (dx < 0) dx = 0;                                     // 文字只增加控件宽度
        if (col_info[item.col_index].first < dx)                // 取此列元素中宽度增长最多的
            col_info[item.col_index].first = dx;
        if (item.col_index < 0 && center_left < rect.right)
            center_left = rect.right;
        if (item.col_index > 0 && center_right > rect.left)
            center_right = rect.left;
        if (item.col_index == 0)    // col_index为0的控件可能有多个
        {
            if (center_left < rect.left)
                center_left = rect.left;
            if (center_right > rect.right)
                center_right = rect.right;
        }
        items_info.emplace_back(itemInfo{ item.col_index, pItem, std::move(rect) });
    }

    if (center_right == INT_MAX)    // 如果控件全部都是左贴靠的那么以窗口右边缘作为剩余空间的右边缘
    {
        CRect dlg_rect{};
        GetClientRect(&dlg_rect);
        center_right = dlg_rect.Width();
    }
    // 此断言触发说明资源文件中的原始布局没有给中间控件/空闲空间留够宽度
    ASSERT(center_right - center_left >= center_width);
    int dx_sum_left{}, dx_sum_right{};
    // 因为同一col_index可以有多个控件&没有要求顺序所以控件的最终位置必须可以无状态的计算出来
    for (auto& a : col_info)
    {
        if (a.first < 0)
        {
            a.second.second = dx_sum_left;    // 存储此列之前控件的总dx，即此列控件的右移距离
            dx_sum_left += a.second.first;
        }
        else if (a.first > 0)
        {
            a.second.second = dx_sum_right;
            dx_sum_right += a.second.first;
        }
    }
    float scale{ 1.0f };
    if (center_right - center_left - dx_sum_left - dx_sum_right < center_width)
    {
        // ASSERT(false);
        // 现在加载的文本使此行的中间控件/空闲空间被挤压的太小
        // 这需要重新设计窗口控件排布以适应当前翻译长度，这里先简单的把缺少的空间分摊给各dx
        scale = static_cast<float>(center_right - center_left - center_width) / (dx_sum_left + dx_sum_right);
        dx_sum_left = static_cast<int>(dx_sum_left * scale + 0.5f);
        dx_sum_right = static_cast<int>(dx_sum_right * scale + 0.5f);
    }
    for (const auto& item : items_info)
    {
        const auto& rect = item.rect;
        int dx = static_cast<int>(col_info[item.col_index].first * scale + 0.5f);
        int sum_dx = static_cast<int>(col_info[item.col_index].second * scale + 0.5f);
        if (item.col_index < 0)
            item.p->SetWindowPos(nullptr, rect.left + sum_dx, rect.top, rect.Width() + dx, rect.Height(), SWP_NOZORDER);
        else if (item.col_index > 0)
            item.p->SetWindowPos(nullptr, rect.left + sum_dx - dx_sum_right, rect.top, rect.Width() + dx, rect.Height(), SWP_NOZORDER);
        else if (item.col_index == 0)
            item.p->SetWindowPos(nullptr, rect.left + dx_sum_left, rect.top, rect.Width() - dx_sum_left - dx_sum_right, rect.Height(), SWP_NOZORDER);
    }
}

void CBaseDialog::EnableDlgCtrl(UINT id, bool enable)
{
    CWnd* pWnd = GetDlgItem(id);
    if (pWnd != nullptr)
        pWnd->EnableWindow(enable);
}

void CBaseDialog::SetButtonIcon(UINT id, HICON hIcon)
{
    CWnd* dlgItem = GetDlgItem(id);
    CButton* btn = static_cast<CButton*>(dlgItem);
    if (btn != nullptr)
        btn->SetIcon(hIcon);
}

CRect CBaseDialog::GetControlRect(CWnd* pCtrl)
{
    if (pCtrl != nullptr)
    {
        CRect rect;
        pCtrl->GetWindowRect(rect);
        ScreenToClient(rect);
        return rect;
    }
    return CRect();
}

CRect CBaseDialog::GetControlRect(UINT id)
{
    CWnd* pCtrl = GetDlgItem(id);
    return GetControlRect(pCtrl);
}

void CBaseDialog::IterateControls(std::function<void(CWnd*)> func)
{
    func(this);
    IterateControls(this, func);
}

void CBaseDialog::DoDataExchange(CDataExchange* pDX)
{
    CDialog::DoDataExchange(pDX);
}


BEGIN_MESSAGE_MAP(CBaseDialog, CDialog)
    ON_WM_DESTROY()
    ON_WM_GETMINMAXINFO()
    ON_WM_SIZE()
    ON_WM_ERASEBKGND()
    ON_WM_CTLCOLOR()
    ON_MESSAGE(WM_DPICHANGED, &CBaseDialog::OnDpiChanged)
    ON_MESSAGE(WM_DPICHANGED_BEFOREPARENT, &CBaseDialog::OnDpiChangedParent)
    ON_MESSAGE(WM_DPICHANGED_AFTERPARENT, &CBaseDialog::OnDpiChangedParent)
    ON_WM_SETTINGCHANGE()
    ON_WM_SYSCOLORCHANGE()
    ON_REGISTERED_MESSAGE(s_base_theme_message, &CBaseDialog::OnCheckitThemeChanged)
END_MESSAGE_MAP()

// The Windows appearance changed (Fluent::ThemeChangedMessage, posted by CTrafficMonitorDlg::ApplySystemThemeChange
// after it refreshed the cached theme, accent and high contrast state). Covers what the broadcasts alone miss: an
// accent colour change (links, selection, focus rings, primary buttons read Fluent::GetAccent at paint time) and
// dialogs that did not get the broadcast.
LRESULT CBaseDialog::OnCheckitThemeChanged(WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    if ((GetStyle() & WS_CHILD) != 0)
        return 0;           //the top-level dialog updates its nested ones
    ApplyTheme();
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    return 0;
}


// CBaseDialog 消息处理程序


BOOL CBaseDialog::OnInitDialog()
{
    m_unique_hwnd[GetDialogName()] = m_hWnd;
    // DoModal created the dialog from a scaled in-memory template; temporarily restore the template name so
    // that CDialog::OnInitDialog can still load the DLGINIT data and the dynamic layout resource. It is cleared
    // again afterwards, so CDialog::DoModal does not call FreeResource on the in-memory template.
    bool template_name_restored{ false };
    if (m_lpszTemplateName == NULL && m_scaled_template_name != NULL)
    {
        m_lpszTemplateName = m_scaled_template_name;
        template_name_restored = true;
    }
    CDialog::OnInitDialog();
    if (template_name_restored)
        m_lpszTemplateName = NULL;

    // TODO:  在此添加额外的初始化

    //初始化字体
    CRect rect;
    GetWindowRect(rect);
    //Use the DPI the window was actually created with (per-monitor v2), otherwise the DPI of its monitor
    UINT window_dpi = CDllFunctions::GetWindowDpi(m_hWnd);
    UINT dpi_x{}, dpi_y{};
    if (window_dpi != 0)
        m_dpi = window_dpi;
    else if (theApp.DPIFromRect(rect, &dpi_x, &dpi_y))
        m_dpi = dpi_x;
    if (s_test_scale != 100)
        m_dpi = MulDiv(m_dpi, s_test_scale, 100);

    CreateDialogFont(m_dlg_font);

    //获取初始时窗口的大小
    if (m_min_size.cx <= 0 || m_min_size.cy <= 0)
    {
        CRect rect;
        GetWindowRect(rect);
        m_min_size.cx = rect.Width() * 96 / m_dpi;
        m_min_size.cy = rect.Height() * 96 / m_dpi;
    }

    //载入设置
    LoadConfig();

    SetWindowPos(&wndNoTopMost, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);       //取消置顶

    //处理对话框中的文本翻译 
    IterateControls([&](CWnd* pWnd) {
        //设置控件字体
        if (m_dlg_font.GetSafeHandle() != NULL)
            pWnd->SetFont(&m_dlg_font);
        //获取控件文本
        CString str;
        pWnd->GetWindowText(str);
        UINT id = pWnd->GetDlgCtrlID();
        if (str.Left(4) == _T("TXT_"))
        {
            //设置控件文本
            const std::wstring& str_translated = theApp.m_str_table.LoadText(str.GetString());
            if (!str_translated.empty())
                pWnd->SetWindowTextW(str_translated.c_str());
        }
        //处理标准按钮
        else
        {
            if (id == IDOK)
                pWnd->SetWindowTextW(theApp.m_str_table.LoadText(TXT_OK).c_str());
            else if (id == IDCANCEL)
                pWnd->SetWindowTextW(theApp.m_str_table.LoadText(TXT_CANCEL).c_str());
            else if (id == IDCLOSE)
                pWnd->SetWindowTextW(theApp.m_str_table.LoadText(TXT_CLOSE).c_str());
        }
    });

    // 在还原窗口大小之前（当前窗口状态与资源一致），派生类执行控件文本初始化及调整控件排布
    // 与实际窗口大小相关的初始化（比如表格列宽）应在派生类的OnInitDialog进行
    m_pDC = GetDC();
    m_pDC->SelectObject(&m_dlg_font);
    // Single-line text labels of the templates (8 DLU) are lower than one line of the dialog font (Segoe UI Variable
    // has a larger ascent and descent than the template font), which cut the descenders ("g" read as "q"). Grow them
    // to one line, keeping their vertical centre.
    bool labels_grown = false;
    {
        TEXTMETRIC tm{};
        m_pDC->GetTextMetrics(&tm);
        const int line_height = tm.tmHeight + tm.tmExternalLeading;
        for (CWnd* pChild = GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
        {
            wchar_t class_name[16]{};
            ::GetClassNameW(pChild->GetSafeHwnd(), class_name, static_cast<int>(_countof(class_name)));
            const DWORD type = pChild->GetStyle() & SS_TYPEMASK;
            if (_wcsicmp(class_name, L"Static") != 0 || (type != SS_LEFT && type != SS_RIGHT && type != SS_CENTER && type != SS_LEFTNOWORDWRAP)
                || pChild->GetWindowTextLength() == 0)
                continue;
            CRect rc;
            pChild->GetWindowRect(rc);
            ScreenToClient(rc);
            if (rc.Height() >= line_height || rc.Height() * 2 <= line_height)
                continue;
            rc.top -= (line_height - rc.Height()) / 2;
            rc.bottom = rc.top + line_height;
            pChild->SetWindowPos(nullptr, rc.left, rc.top, rc.Width(), rc.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
            labels_grown = true;
        }
    }
    bool rtn = InitializeControls() || labels_grown;
    ReleaseDC(m_pDC);
    m_pDC = nullptr;
    // 如果更改了控件排布那么应当返回true以向布局管理器应用控件调整（重新加载动态布局设置）
    if (rtn)
        ReLoadLayoutResource();


    //初始化窗口大小
    if (m_window_size.cx > 0 && m_window_size.cy > 0)
    {
        SetWindowPos(nullptr, 0, 0, m_window_size.cx, m_window_size.cy, SWP_NOZORDER | SWP_NOMOVE);
    }

    // A top-level dialog opens where it can be seen whole: centred on its owner only when the owner is a real window
    // (a dialog opened from the small taskbar window or the tray was centred on that strip and, with its remembered
    // size, ran into the corner of the screen), and always inside the work area
    if ((GetStyle() & WS_CHILD) == 0)
    {
        CRect rect;
        GetWindowRect(rect);
        HMONITOR monitor = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{ sizeof(info) };
        if (::GetMonitorInfoW(monitor, &info))
        {
            const CRect work{ info.rcWork };
            CWnd* owner = GetOwner();
            CRect owner_rect;
            const bool small_owner = (owner == nullptr || !owner->IsWindowVisible() || (owner->GetWindowRect(owner_rect), owner_rect.Height() < rect.Height() / 2));
            CPoint pos{ rect.TopLeft() };
            if (small_owner)
                pos = CPoint(work.left + (work.Width() - rect.Width()) / 2, work.top + (work.Height() - rect.Height()) / 2);
            pos.x = max(work.left, min(pos.x, work.right - rect.Width()));
            pos.y = max(work.top, min(pos.y, work.bottom - rect.Height()));
            if (pos != rect.TopLeft())
                SetWindowPos(nullptr, pos.x, pos.y, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }

    // Light/dark theme and high contrast (title bar, control themes, colours)
    ApplyTheme();

    return TRUE;  // return TRUE unless you set the focus to a control
                  // 异常: OCX 属性页应返回 FALSE
}


void CBaseDialog::OnDestroy()
{
    CDialog::OnDestroy();

    // TODO: 在此处添加消息处理程序代码
    m_unique_hwnd[GetDialogName()] = NULL;
    SaveConfig();

    //当所有对话框关闭时重新设置主窗口置顶
    CTrafficMonitorDlg* pDlg = dynamic_cast<CTrafficMonitorDlg*>(theApp.m_pMainWnd);
    if (pDlg != nullptr && IsAllDialogClosed())
        pDlg->SetAlwaysOnTop();
}


void CBaseDialog::OnGetMinMaxInfo(MINMAXINFO* lpMMI)
{
    // TODO: 在此添加消息处理程序代码和/或调用默认值
    //限制窗口最小大小
    lpMMI->ptMinTrackSize.x = DPI(m_min_size.cx);		//设置最小宽度
    lpMMI->ptMinTrackSize.y = DPI(m_min_size.cy);		//设置最小高度

    CDialog::OnGetMinMaxInfo(lpMMI);
}


void CBaseDialog::OnSize(UINT nType, int cx, int cy)
{
    CDialog::OnSize(nType, cx, cy);

    // TODO: 在此处添加消息处理程序代码
    if (nType != SIZE_MAXIMIZED && nType != SIZE_MINIMIZED)
    {
        //m_window_width = cx;
        //m_window_hight = cy;
        CRect rect;
        GetWindowRect(&rect);
        m_window_size.cx = rect.Width();
        m_window_size.cy = rect.Height();
    }

}


INT_PTR CBaseDialog::DoModal()
{
    HWND unique_hwnd{ m_unique_hwnd[GetDialogName()] };
    if (unique_hwnd != NULL && !GetDialogName().IsEmpty())      ///如果对话框已存在，则显示已存在的对话框
    {
        ::ShowWindow(unique_hwnd, SW_RESTORE);
        ::SetForegroundWindow(unique_hwnd);
        return 0;
    }
    //If the Windows text size setting is not 100%, run the dialog from a template whose font is scaled,
    //so the dialog-unit layout grows together with the text
    CDialogTemplate dlt;
    if (m_lpszTemplateName != NULL && m_hDialogTemplate == NULL && LoadScaledTemplate(m_lpszTemplateName, dlt))
    {
        m_scaled_template_name = m_lpszTemplateName;
        m_lpszTemplateName = NULL;
        m_hDialogTemplate = dlt.m_hTemplate;
        INT_PTR result = CDialog::DoModal();
        m_hDialogTemplate = NULL;
        m_lpszTemplateName = m_scaled_template_name;
        m_scaled_template_name = NULL;
        return result;
    }
    return CDialog::DoModal();
}


BOOL CBaseDialog::OnEraseBkgnd(CDC* pDC)
{
    // 修改窗口背景（CDialogEx）
    if (m_brBkgr.GetSafeHandle() != NULL)
    {
        ASSERT_VALID(pDC);
        CRect rectClient;
        GetClientRect(rectClient);
        pDC->FillRect(rectClient, &m_brBkgr);
        return TRUE;
    }
    // Dark theme background
    if (m_theme_dark && m_theme_bk_brush.GetSafeHandle() != NULL)
    {
        CRect rectClient;
        GetClientRect(rectClient);
        pDC->FillRect(rectClient, &m_theme_bk_brush);
        return TRUE;
    }
    return CDialog::OnEraseBkgnd(pDC);
}


HBRUSH CBaseDialog::OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    // Dark theme: dark background and light text for the dialog and its controls
    if (m_theme_dark)
    {
        HBRUSH hbr = GetDarkCtlColor(pDC, pWnd, nCtlColor);
        if (hbr != NULL)
            return hbr;
    }
    // High contrast: no custom colours at all, the system colours apply
    else if (m_theme_high_contrast)
    {
        return CDialog::OnCtlColor(pDC, pWnd, nCtlColor);
    }

    // 修改窗口背景（CDialogEx）
    if (m_brBkgr.GetSafeHandle() != NULL)
    {
#define AFX_MAX_CLASS_NAME 255
#define AFX_STATIC_CLASS _T("Static")
#define AFX_BUTTON_CLASS _T("Button")
#define AFX_SLIDER_CLASS _T("msctls_trackbar32")    // 滑动条控件CSliderCtrl及其派生类
#define AFX_SYSLINK_CLASS _T("SysLink")             // 超链接控件CSysLink及其派生类

        if (nCtlColor == CTLCOLOR_STATIC)
        {
            TCHAR lpszClassName[AFX_MAX_CLASS_NAME + 1];

            ::GetClassName(pWnd->GetSafeHwnd(), lpszClassName, AFX_MAX_CLASS_NAME);
            CString strClass = lpszClassName;

            if (strClass == AFX_BUTTON_CLASS || strClass == AFX_STATIC_CLASS || strClass == AFX_SLIDER_CLASS || strClass == AFX_SYSLINK_CLASS)
            {
                pDC->SetBkMode(TRANSPARENT);

                if (m_brBkgr.GetSafeHandle() != NULL && IsAppThemed())
                {
                    return (HBRUSH)m_brBkgr.GetSafeHandle();
                }
                else
                {
                    return (HBRUSH)::GetStockObject(HOLLOW_BRUSH);
                }
            }
        }
    }

    return CDialog::OnCtlColor(pDC, pWnd, nCtlColor);
}

/////////////////////////////////////////////////////////////////////////////
// Per-monitor DPI, system UI font and Windows text size support

int CBaseDialog::GetTextScalePercent()
{
    // Settings > Accessibility > Text size. Stored as a percentage (100-225); a missing value means 100%.
    DWORD value{};
    CRegKey key;
    if (key.Open(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Accessibility"), KEY_READ) == ERROR_SUCCESS
        && key.QueryDWORDValue(_T("TextScaleFactor"), value) == ERROR_SUCCESS
        && value >= 100 && value <= 225)
    {
        return static_cast<int>(value);
    }
    return 100;
}

static int CALLBACK FontFamilyExistsProc(const LOGFONT*, const TEXTMETRIC*, DWORD, LPARAM lParam)
{
    *reinterpret_cast<bool*>(lParam) = true;
    return 0;       // stop enumerating
}

static bool IsFontFamilyInstalled(LPCTSTR face_name)
{
    LOGFONT lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    _tcsncpy_s(lf.lfFaceName, face_name, _TRUNCATE);
    bool exists{ false };
    HDC hDC = ::GetDC(NULL);
    ::EnumFontFamiliesEx(hDC, &lf, FontFamilyExistsProc, reinterpret_cast<LPARAM>(&exists), 0);
    ::ReleaseDC(NULL, hDC);
    return exists;
}

CString CBaseDialog::GetDialogFontName()
{
    const LanguageInfo& language = theApp.m_str_table.GetLanguageInfo();
    const std::wstring& bcp_47 = language.bcp_47;
    auto starts_with = [&](const wchar_t* prefix) { return bcp_47.compare(0, wcslen(prefix), prefix) == 0; };

    // CJK languages: use the UI variants of the CJK system fonts, whose metrics are tuned for UI text
    const wchar_t* cjk_font{};
    if (starts_with(L"zh-TW") || starts_with(L"zh-HK") || starts_with(L"zh-MO") || starts_with(L"zh-Hant"))
        cjk_font = L"Microsoft JhengHei UI";
    else if (starts_with(L"zh"))
        cjk_font = L"Microsoft YaHei UI";
    else if (starts_with(L"ja"))
        cjk_font = L"Yu Gothic UI";
    else if (starts_with(L"ko"))
        cjk_font = L"Malgun Gothic";
    if (cjk_font != nullptr)
    {
        if (IsFontFamilyInstalled(cjk_font))
            return cjk_font;
        return language.default_font_name.c_str();
    }

    // Other languages: follow the system message font, unless the language file names a specific font
    const std::wstring& language_font = language.default_font_name;
    if (language_font.empty() || language_font == L"Segoe UI" || language_font == L"Microsoft Sans Serif")
    {
        NONCLIENTMETRICS ncm{};
        ncm.cbSize = sizeof(ncm);
        if (::SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0) && ncm.lfMessageFont.lfFaceName[0] != _T('\0'))
        {
            CString face_name = ncm.lfMessageFont.lfFaceName;
            // Windows 11 UI font. It covers the same Latin, Greek and Cyrillic range as Segoe UI; Hebrew keeps Segoe UI.
            if (face_name == _T("Segoe UI") && theApp.m_win_version.IsWindows11OrLater() && !starts_with(L"he")
                && IsFontFamilyInstalled(_T("Segoe UI Variable Text")))
            {
                return _T("Segoe UI Variable Text");
            }
            return face_name;
        }
    }
    return language_font.c_str();
}

void CBaseDialog::CreateDialogFont(CFont& font) const
{
    FontInfo font_info;
    font_info.name = GetDialogFontName();
    font_info.size = MulDiv(9, GetTextScalePercent(), 100);
    font_info.Create(font, m_dpi);
}

bool CBaseDialog::LoadScaledTemplate(LPCTSTR lpszTemplateName, CDialogTemplate& dlt)
{
    int scale = MulDiv(GetTextScalePercent(), s_test_scale, 100);
    if (scale == 100 || lpszTemplateName == NULL)
        return false;
    if (!dlt.Load(lpszTemplateName))
        return false;
    CString face_name;
    WORD font_size{};
    if (!dlt.GetFont(face_name, font_size) || font_size == 0)
        return false;
    return dlt.SetFont(face_name, static_cast<WORD>(MulDiv(font_size, scale, 100))) != FALSE;
}

BOOL CBaseDialog::Create(LPCTSTR lpszTemplateName, CWnd* pParentWnd)
{
    CDialogTemplate dlt;
    if (LoadScaledTemplate(lpszTemplateName, dlt))
    {
        // Same bookkeeping as CDialog::Create, so CDialog::OnInitDialog finds the DLGINIT and dynamic layout resources
        m_lpszTemplateName = lpszTemplateName;
        if (IS_INTRESOURCE(m_lpszTemplateName) && m_nIDHelp == 0)
            m_nIDHelp = LOWORD((DWORD_PTR)m_lpszTemplateName);
        return CreateIndirect(dlt.m_hTemplate, pParentWnd, AfxFindResourceHandle(lpszTemplateName, RT_DIALOG));
    }
    return CDialog::Create(lpszTemplateName, pParentWnd);
}

BOOL CBaseDialog::Create(UINT nIDTemplate, CWnd* pParentWnd)
{
    return Create(MAKEINTRESOURCE(nIDTemplate), pParentWnd);
}

void CBaseDialog::ApplyDialogFont(CWnd* pParent)
{
    for (CWnd* pChild = pParent->GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
    {
        CBaseDialog* pChildDlg = DYNAMIC_DOWNCAST(CBaseDialog, CWnd::FromHandlePermanent(pChild->GetSafeHwnd()));
        if (pChildDlg != nullptr)
        {
            // A nested dialog (e.g. a tab page) owns its own font
            pChildDlg->ApplyDpi(m_dpi);
            continue;
        }
        pChild->SetFont(&m_dlg_font, FALSE);
        ApplyDialogFont(pChild);
    }
}

void CBaseDialog::ApplyDpi(int dpi)
{
    if (dpi <= 0)
        return;
    m_dpi = dpi;
    // Keep the old font alive until every control has switched to the new one
    CFont old_font;
    if (m_dlg_font.GetSafeHandle() != NULL)
        old_font.Attach(m_dlg_font.Detach());
    CreateDialogFont(m_dlg_font);
    SetFont(&m_dlg_font, FALSE);
    ApplyDialogFont(this);
    Invalidate();
}

bool CBaseDialog::HasNestedDialog(CWnd* pParent) const
{
    for (CWnd* pChild = pParent->GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
    {
        if (DYNAMIC_DOWNCAST(CBaseDialog, CWnd::FromHandlePermanent(pChild->GetSafeHwnd())) != nullptr)
            return true;
        if (HasNestedDialog(pChild))
            return true;
    }
    return false;
}

afx_msg LRESULT CBaseDialog::OnDpiChanged(WPARAM wParam, LPARAM lParam)
{
    // Automatic dialog scaling by the dialog manager only exists for per-monitor v2 windows
    if (!CDllFunctions::IsWindowPerMonitorV2(m_hWnd))
        return Default();

    // Dialogs that host other dialogs (tab pages) keep the layout they were created with: the pages have their
    // own scroll and layout state that is computed in pixels once. Not re-scaling keeps the dialog usable and its
    // text sharp; it is only physically larger or smaller on the new monitor.
    if (HasNestedDialog(this))
        return 0;

    // Switch to the new DPI first: resizing below sends WM_GETMINMAXINFO, whose minimum size must already be
    // computed for the new DPI, otherwise moving to a lower DPI monitor would keep the old (larger) minimum size
    if (HIWORD(wParam) > 0)
        m_dpi = HIWORD(wParam);

    // Let the dialog manager re-scale the control layout and the dialog size. MFC's dynamic layout is detached
    // meanwhile, because its base positions were recorded at the old DPI and it would move the controls back on WM_SIZE.
    CMFCDynamicLayout* pDynamicLayout = m_pDynamicLayout;
    m_pDynamicLayout = nullptr;
    LRESULT result = Default();
    const RECT* prc = reinterpret_cast<const RECT*>(lParam);
    if (prc != nullptr)
        SetWindowPos(nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top, SWP_NOZORDER | SWP_NOACTIVATE);
    m_pDynamicLayout = pDynamicLayout;

    // The dialog manager sets the template font on the controls; put back the dialog font, created for the new DPI
    ApplyDpi(HIWORD(wParam));

    // Re-base the dynamic layout on the re-scaled control positions
    ReLoadLayoutResource();
    return result;
}

afx_msg LRESULT CBaseDialog::OnDpiChangedParent(WPARAM wParam, LPARAM lParam)
{
    // Nested dialogs are updated by the top-level CBaseDialog (see OnDpiChanged); keep the dialog manager away from them
    return 0;
}

/////////////////////////////////////////////////////////////////////////////
// Light/dark theme and high contrast

bool CBaseDialog::IsDarkThemeSupported() const
{
    // The About dialog paints its own light background (OnEraseBkgnd/OnCtlColor) and stays light for now
    return m_nDialogID != IDD_ABOUTBOX;
}

COLORREF CBaseDialog::GetThemeBackgroundColor() const
{
    if (m_brBkgr.GetSafeHandle() != NULL && m_bk_color != static_cast<COLORREF>(-1))
        return m_bk_color;
    if (m_theme_dark)
        return CDarkModeHelper::GetDarkPalette().dialog_bg;
    return GetSysColor(COLOR_BTNFACE);
}

void CBaseDialog::ApplyTheme(bool force)
{
    if (GetSafeHwnd() == NULL)
        return;
    const bool supported = IsDarkThemeSupported();
    const bool dark = supported && CDarkModeHelper::IsDarkMode();
    const bool high_contrast = CDarkModeHelper::IsHighContrast();
    if (!force && m_theme_applied && dark == m_theme_dark && high_contrast == m_theme_high_contrast)
        return;
    const bool first_time = !m_theme_applied;
    m_theme_applied = true;
    m_theme_dark = dark;
    m_theme_high_contrast = high_contrast;

    const CDarkModeHelper::Palette& palette = CDarkModeHelper::GetDarkPalette();
    if (dark)
    {
        if (m_theme_bk_brush.GetSafeHandle() == NULL)
            m_theme_bk_brush.CreateSolidBrush(palette.dialog_bg);
        if (m_theme_ctrl_brush.GetSafeHandle() == NULL)
            m_theme_ctrl_brush.CreateSolidBrush(palette.control_bg);
    }

    // Title bar and rounded corners of top-level dialogs
    if (supported && (GetStyle() & WS_CHILD) == 0)
        CDarkModeHelper::ApplyWindowFrame(m_hWnd, dark);

    // Derived classes update their colours first (e.g. the page background), so the controls below pick them up
    OnApplyTheme();

    // Control themes. Light mode keeps the controls untouched unless they were dark at some point: from then on
    // every change re-syncs them, because the restored list colours are explicit system colours that would not
    // follow a later high contrast change by themselves (e.g. dark -> high contrast -> light).
    if (dark || m_theme_controls_themed)
    {
        m_theme_controls_themed = true;
        // The dialog's own scroll bars (scrollable tab pages)
        ::SetWindowTheme(m_hWnd, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
        ApplyControlThemes(this, dark);
    }

    ApplyNestedDialogThemes(this, force);

    if (!first_time)
    {
        if ((GetStyle() & WS_CHILD) == 0)
            SetWindowPos(nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
}

void CBaseDialog::ApplyControlThemes(CWnd* pParent, bool dark)
{
    for (CWnd* pChild = pParent->GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
    {
        HWND hChild = pChild->GetSafeHwnd();
        CWnd* pPermanent = CWnd::FromHandlePermanent(hChild);
        // A nested dialog (tab page) applies its own theme, see ApplyNestedDialogThemes
        if (DYNAMIC_DOWNCAST(CBaseDialog, pPermanent) != nullptr)
            continue;

        wchar_t class_name[32]{};
        ::GetClassNameW(hChild, class_name, static_cast<int>(_countof(class_name)));
        if (_wcsicmp(class_name, WC_TABCONTROLW) == 0)
        {
            // The tab strip and its page frame are painted dark by CTabCtrlEx (also for a plain CTabCtrl)
            if (dark)
                CTabCtrlEx::EnableDarkModePaint(hChild);
        }
        else
        {
            CLinkStatic* pLink = DYNAMIC_DOWNCAST(CLinkStatic, pPermanent);
            if (pLink != nullptr)
                pLink->SetBackgroundColor(dark ? GetThemeBackgroundColor() : GetSysColor(COLOR_BTNFACE));
            CDarkModeHelper::ApplyControlTheme(hChild, dark);
        }
        ApplyControlThemes(pChild, dark);
    }
}

void CBaseDialog::ApplyNestedDialogThemes(CWnd* pParent, bool force)
{
    for (CWnd* pChild = pParent->GetWindow(GW_CHILD); pChild != nullptr; pChild = pChild->GetWindow(GW_HWNDNEXT))
    {
        CBaseDialog* pChildDlg = DYNAMIC_DOWNCAST(CBaseDialog, CWnd::FromHandlePermanent(pChild->GetSafeHwnd()));
        if (pChildDlg != nullptr)
            pChildDlg->ApplyTheme(force);       // it handles its own nested dialogs
        else
            ApplyNestedDialogThemes(pChild, force);
    }
}

HBRUSH CBaseDialog::GetDarkCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor)
{
    const CDarkModeHelper::Palette& palette = CDarkModeHelper::GetDarkPalette();
    HBRUSH hBackBrush = (m_brBkgr.GetSafeHandle() != NULL) ? static_cast<HBRUSH>(m_brBkgr.GetSafeHandle()) : static_cast<HBRUSH>(m_theme_bk_brush.GetSafeHandle());
    HWND hCtrl = pWnd->GetSafeHwnd();
    const bool enabled = (hCtrl == NULL || ::IsWindowEnabled(hCtrl));
    switch (nCtlColor)
    {
    case CTLCOLOR_DLG:
        return hBackBrush;
    case CTLCOLOR_STATIC:       // static text, check boxes, group boxes, read-only and disabled edits, track bars
    case CTLCOLOR_BTN:
        pDC->SetTextColor(enabled ? palette.text : palette.disabled_text);
        pDC->SetBkColor(GetThemeBackgroundColor());
        return hBackBrush;
    case CTLCOLOR_LISTBOX:
        // Owner-drawn list boxes (CCheckListBox) paint their items with the light system colours themselves;
        // keep the whole list light rather than half dark
        if (hCtrl != NULL && (::GetWindowLong(hCtrl, GWL_STYLE) & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) != 0)
            return NULL;
        // fall through
    case CTLCOLOR_EDIT:
        pDC->SetTextColor(enabled ? palette.text : palette.disabled_text);
        pDC->SetBkColor(palette.control_bg);
        return static_cast<HBRUSH>(m_theme_ctrl_brush.GetSafeHandle());
    }
    return NULL;
}

void CBaseDialog::OnSettingChange(UINT uFlags, LPCTSTR lpszSection)
{
    CDialog::OnSettingChange(uFlags, lpszSection);

    // Only top-level dialogs receive the broadcast; they update their nested dialogs
    if ((GetStyle() & WS_CHILD) != 0)
        return;
    const bool theme_changed = CWindowsSettingHelper::IsThemeChangeSetting(lpszSection);
    if (theme_changed)
        CWindowsSettingHelper::CheckWindows10LightTheme();     // AppsUseLightTheme may have changed
    if (theme_changed || uFlags == SPI_SETHIGHCONTRAST)
    {
        CDarkModeHelper::Update();
        ApplyTheme();
    }
}

void CBaseDialog::OnSysColorChange()
{
    CDialog::OnSysColorChange();

    // Turning high contrast on or off changes the system colours. Switching between two high contrast themes
    // keeps the state but changes the colours, so re-apply (and repaint) in that case too.
    if ((GetStyle() & WS_CHILD) != 0)
        return;
    CDarkModeHelper::Update();
    ApplyTheme(CDarkModeHelper::IsHighContrast());
}

BOOL CBaseDialog::OnNotify(WPARAM wParam, LPARAM lParam, LRESULT* pResult)
{
    // Dark check boxes and radio buttons: the themed button ignores the WM_CTLCOLORSTATIC text colour,
    // so their text is drawn in NM_CUSTOMDRAW (the themed glyph is kept)
    const NMHDR* pnmhdr = reinterpret_cast<const NMHDR*>(lParam);
    if (m_theme_dark && pnmhdr != nullptr && pnmhdr->code == NM_CUSTOMDRAW && ::GetParent(pnmhdr->hwndFrom) == m_hWnd)
    {
        LRESULT result = CDarkModeHelper::DrawDarkCheckBox(reinterpret_cast<const NMCUSTOMDRAW*>(lParam));
        if (result != -1)
        {
            if (pResult != nullptr)
                *pResult = result;
            return TRUE;
        }
    }
    return CDialog::OnNotify(wParam, lParam, pResult);
}
