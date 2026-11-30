// CNetworkInfoDlg.cpp : 实现文件
//

#include "stdafx.h"
#include "FluentMessageBox.h"
#include "TrafficMonitor.h"
#include "NetworkInfoDlg.h"
#include "afxdialogex.h"
#include "AccHelper.h"
#include "IconFont.h"
#include <ws2tcpip.h>

namespace
{
    constexpr UINT WM_PUBLIC_IP_RESULT = WM_APP + 0x51;
    constexpr UINT_PTR COPIED_FEEDBACK_TIMER = 1299;

    struct PublicIpPayload
    {
        CString ipv4;
        CString ipv6;
        bool ipv4_found{};
        bool ipv6_found{};
    };

    // The public address rows: a link to look them up (no network traffic until asked), then the result
    CString NetText(const wchar_t* key, const wchar_t* english)
    {
        CString text = CCommon::LoadText(key);
        return text.IsEmpty() ? CString(english) : text;
    }
    CString LookUpText() { return NetText(L"TXT_NETINFO_LOOK_UP", L"Look up"); }
    CString LookingUpText() { return NetText(L"TXT_NETINFO_LOOKING_UP", L"Looking up\x2026"); }
    CString TryAgainText() { return NetText(L"TXT_NETINFO_TRY_AGAIN", L"Not found \x00B7 Try again"); }
    CString NotAvailableText() { return NetText(L"TXT_NETINFO_NOT_AVAILABLE", L"Not available"); }

    wstring FormatSockAddr(const SOCKET_ADDRESS& addr)
    {
        if (addr.lpSockaddr == nullptr)
            return {};
        wchar_t buff[INET6_ADDRSTRLEN]{};
        const void* ptr = nullptr;
        if (addr.lpSockaddr->sa_family == AF_INET)
            ptr = &reinterpret_cast<const sockaddr_in*>(addr.lpSockaddr)->sin_addr;
        else if (addr.lpSockaddr->sa_family == AF_INET6)
            ptr = &reinterpret_cast<const sockaddr_in6*>(addr.lpSockaddr)->sin6_addr;
        else
            return {};
        if (InetNtopW(addr.lpSockaddr->sa_family, ptr, buff, INET6_ADDRSTRLEN) == nullptr)
            return {};
        return buff;
    }
}

IMPLEMENT_DYNAMIC(CNetworkInfoDlg, CBaseDialog)

CNetworkInfoDlg::CNetworkInfoDlg(const vector<NetWorkConection>& adapters, int connection_selected, CWnd* pParent /*=NULL*/)
    : CBaseDialog(IDD_NETWORK_INFO_DIALOG, pParent), m_connections(adapters), m_connection_selected(connection_selected)
{
    m_current_connection = connection_selected;
    SetMinSize(480, 420);
}

CNetworkInfoDlg::~CNetworkInfoDlg()
{
}

void CNetworkInfoDlg::SetTestMode(int dpi, const vector<TestAdapterData>& test_adapters, int selected_index)
{
    m_test_mode = true;
    m_test_dpi = dpi;
    m_test_adapters = test_adapters;
    m_connection_selected = selected_index;
    m_current_connection = selected_index;
}

int CNetworkInfoDlg::GetEffectiveDpi() const
{
    if (m_test_dpi > 0)
        return m_test_dpi;
    const int d = DPI(96);
    return d > 0 ? d : 96;
}

int CNetworkInfoDlg::Scale(int px) const
{
    return MulDiv(px, GetEffectiveDpi(), 96);
}

void CNetworkInfoDlg::RebuildFonts()
{
    const int dpi = GetEffectiveDpi();
    Win11DialogDraw::CreateUiFont(m_title_font, 140, FW_SEMIBOLD, dpi, true);
    Win11DialogDraw::CreateUiFont(m_section_font, 85, FW_SEMIBOLD, dpi, false);
    Win11DialogDraw::CreateUiFont(m_body_font, 92, FW_NORMAL, dpi, false);
    Win11DialogDraw::CreateUiFont(m_value_font, 92, FW_SEMIBOLD, dpi, false);
    Win11DialogDraw::CreateUiFont(m_badge_font, 82, FW_SEMIBOLD, dpi, false);
    Win11DialogDraw::CreateFluentIconFont(m_icon_font_lg, Scale(18));
    Win11DialogDraw::CreateFluentIconFont(m_icon_font_sm, Scale(12));
    LOGFONTW link_font{};
    if (m_link_font_hover.GetSafeHandle() != nullptr)
        m_link_font_hover.DeleteObject();
    if (m_body_font.GetSafeHandle() != nullptr && m_body_font.GetLogFont(&link_font) != 0)
    {
        link_font.lfUnderline = TRUE;
        m_link_font_hover.CreateFontIndirectW(&link_font);
    }
}

void CNetworkInfoDlg::InitRows()
{
    m_rows.clear();
    m_rows.resize(ROW_COUNT);
    auto set_row = [&](RowId id, int sec, const wchar_t* key, const CString& suffix = _T(""))
    {
        m_rows[id].id = id;
        m_rows[id].section = sec;
        m_rows[id].label = suffix.IsEmpty() ? CCommon::LoadText(key) : CCommon::LoadText(key, suffix);
        m_rows[id].visible = true;
        m_rows[id].action_hint = false;
    };

    set_row(ROW_IF_NAME, 0, IDS_INTERFACE_NAME);
    set_row(ROW_IF_DESC, 0, IDS_INTERFACE_DESCRIPTION);
    set_row(ROW_CONN_TYPE, 0, IDS_CONNECTION_TYPE);
    set_row(ROW_SPEED, 0, IDS_SPEED);
    set_row(ROW_MAC, 0, IDS_ADAPTER_PHYSICAL_ADDRESS);
    set_row(ROW_STATUS, 0, IDS_OPERATIONAL_STATUS);

    set_row(ROW_IPV4, 1, IDS_IP_ADDRESS);
    set_row(ROW_IPV6, 1, IDS_NET_IPV6_ADDRESS);
    if (m_rows[ROW_IPV6].label.IsEmpty())
        m_rows[ROW_IPV6].label = _T("IPv6 address");
    set_row(ROW_SUBNET, 1, IDS_SUBNET_MASK);
    set_row(ROW_GATEWAY, 1, IDS_DEFAULT_GATEWAY);
    set_row(ROW_PUBLIC_IPV4, 1, IDS_INTERNET_IP_ADDRESS, _T(" (IPv4)"));
    set_row(ROW_PUBLIC_IPV6, 1, IDS_INTERNET_IP_ADDRESS, _T(" (IPv6)"));

    set_row(ROW_BYTES_IN, 2, IDS_BYTES_RECEIVED);
    set_row(ROW_BYTES_OUT, 2, IDS_BYTES_SENT);
    set_row(ROW_SESSION_IN, 2, IDS_BYTES_RECEIVED_SINCE_START);
    set_row(ROW_SESSION_OUT, 2, IDS_BYTES_SENT_SINCE_START);
    set_row(ROW_ELAPSED, 2, IDS_PROGRAM_ELAPSED_TIME);
}

void CNetworkInfoDlg::QueryAdapterIpv6(NET_LUID luid, wstring& out_ipv6) const
{
    out_ipv6.clear();
    if (luid.Value == 0)
        return;

    const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG size = 16 * 1024;
    vector<BYTE> buffer;
    ULONG rtn = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 3 && rtn == ERROR_BUFFER_OVERFLOW; i++)
    {
        buffer.resize(size);
        rtn = GetAdaptersAddresses(AF_INET6, flags, nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &size);
    }
    if (rtn != ERROR_SUCCESS)
        return;

    for (auto pAdapter = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buffer.data()); pAdapter != nullptr; pAdapter = pAdapter->Next)
    {
        if (pAdapter->Luid.Value != luid.Value)
            continue;

        wstring global_v6, local_v6;
        for (auto pUni = pAdapter->FirstUnicastAddress; pUni != nullptr; pUni = pUni->Next)
        {
            if (pUni->Address.lpSockaddr == nullptr || pUni->Address.lpSockaddr->sa_family != AF_INET6)
                continue;
            const IN6_ADDR& a6 = reinterpret_cast<const sockaddr_in6*>(pUni->Address.lpSockaddr)->sin6_addr;
            const bool link_local = (a6.u.Byte[0] == 0xfe && (a6.u.Byte[1] & 0xc0) == 0x80);
            wstring formatted = FormatSockAddr(pUni->Address);
            if (formatted.empty())
                continue;
            if (pUni->OnLinkPrefixLength > 0 && pUni->OnLinkPrefixLength <= 128)
                formatted += L"/" + std::to_wstring(pUni->OnLinkPrefixLength);
            if (!link_local && global_v6.empty())
                global_v6 = formatted;
            else if (link_local && local_v6.empty())
                local_v6 = formatted;
        }
        if (!global_v6.empty() && !local_v6.empty())
            out_ipv6 = global_v6 + L"\r\n" + local_v6;
        else if (!global_v6.empty())
            out_ipv6 = global_v6;
        else
            out_ipv6 = local_v6;
        break;
    }
}

void CNetworkInfoDlg::ShowInfo()
{
    if (m_rows.size() != ROW_COUNT)
        InitRows();

    auto type_to_string = [](IFTYPE type) -> CString
    {
        switch (type)
        {
        case IF_TYPE_OTHER: return CCommon::LoadText(IDS_IF_TYPE_OTHER);
        case IF_TYPE_ETHERNET_CSMACD: return CCommon::LoadText(IDS_IF_TYPE_ETHERNET_CSMACD);
        case IF_TYPE_ISO88025_TOKENRING: return CCommon::LoadText(IDS_IF_TYPE_ISO88025_TOKENRING);
        case IF_TYPE_FDDI: return CCommon::LoadText(IDS_IF_TYPE_FDDI);
        case IF_TYPE_PPP: return CCommon::LoadText(IDS_IF_TYPE_PPP);
        case IF_TYPE_SOFTWARE_LOOPBACK: return CCommon::LoadText(IDS_IF_TYPE_SOFTWARE_LOOPBACK);
        case IF_TYPE_ATM: return CCommon::LoadText(IDS_IF_TYPE_ATM);
        case IF_TYPE_IEEE80211: return CCommon::LoadText(IDS_IF_TYPE_IEEE80211);
        case IF_TYPE_TUNNEL: return CCommon::LoadText(IDS_IF_TYPE_TUNNEL);
        case IF_TYPE_IEEE1394: return CCommon::LoadText(IDS_IF_TYPE_IEEE1394);
        case IF_TYPE_IEEE80216_WMAN: return CCommon::LoadText(IDS_IF_TYPE_IEEE80216_WMAN);
        case IF_TYPE_WWANPP: return CCommon::LoadText(IDS_IF_TYPE_WWANPP);
        case IF_TYPE_WWANPP2: return CCommon::LoadText(IDS_IF_TYPE_WWANPP2);
        default: return CCommon::LoadText(IDS_UNKNOW_CONNECTION);
        }
    };

    auto link_speed_to_string = [](ULONG64 speed) -> CString
    {
        CString str;
        if (speed == 0 || speed == static_cast<ULONG64>(-1))
            str = _T("-");
        else if (speed >= 1000000000ULL)
            str.Format(_T("%.3g Gbps"), speed / 1e9);
        else
            str.Format(_T("%llu Mbps"), speed / 1000000ULL);
        return str;
    };

    auto oper_status_to_string = [](IF_OPER_STATUS status) -> CString
    {
        switch (status)
        {
        case IfOperStatusUp: return CCommon::LoadText(IDS_IF_OPER_STATUS_UP);
        case IfOperStatusDown:
        case IfOperStatusNotPresent:
        case IfOperStatusLowerLayerDown:
            return CCommon::LoadText(IDS_IF_OPER_STATUS_DOWN);
        case IfOperStatusDormant: return CCommon::LoadText(IDS_IF_OPER_STATUS_DORMANT);
        default: return CCommon::LoadText(IDS_UNKNOW_STATUS);
        }
    };

    IFTYPE if_type = IF_TYPE_ETHERNET_CSMACD;
    IF_OPER_STATUS oper_status = IfOperStatusUp;
    int total_count = 0;

    if (m_test_mode && !m_test_adapters.empty())
    {
        const int idx = (std::max)(0, (std::min)(m_connection_selected, static_cast<int>(m_test_adapters.size()) - 1));
        const TestAdapterData& t = m_test_adapters[static_cast<size_t>(idx)];
        total_count = static_cast<int>(m_test_adapters.size());
        if_type = t.if_type;
        oper_status = t.oper_status;

        m_rows[ROW_IF_NAME].value = t.alias.c_str();
        m_rows[ROW_IF_DESC].value = t.description.c_str();
        m_rows[ROW_CONN_TYPE].value = type_to_string(t.if_type);
        if (t.rx_link_bps == t.tx_link_bps)
            m_rows[ROW_SPEED].value = link_speed_to_string(t.rx_link_bps);
        else
            m_rows[ROW_SPEED].value.Format(_T("\x2193 %s / \x2191 %s"),
                link_speed_to_string(t.rx_link_bps).GetString(), link_speed_to_string(t.tx_link_bps).GetString());
        m_rows[ROW_MAC].value = t.mac.c_str();
        m_rows[ROW_STATUS].value = oper_status_to_string(t.oper_status);
        m_rows[ROW_IPV4].value = t.ipv4.c_str();
        m_rows[ROW_IPV6].value = t.ipv6.c_str();
        m_rows[ROW_IPV6].visible = !t.ipv6.empty();
        m_rows[ROW_SUBNET].value = t.subnet_mask.c_str();
        m_rows[ROW_GATEWAY].value = t.default_gateway.c_str();
        m_rows[ROW_PUBLIC_IPV4].value = t.public_ipv4.empty() ? LookUpText() : CString(t.public_ipv4.c_str());
        m_rows[ROW_PUBLIC_IPV4].action_hint = t.public_ipv4.empty();
        m_rows[ROW_PUBLIC_IPV4].muted = false;
        m_rows[ROW_PUBLIC_IPV6].value = t.public_ipv6.empty() ? LookUpText() : CString(t.public_ipv6.c_str());
        m_rows[ROW_PUBLIC_IPV6].action_hint = t.public_ipv6.empty();
        m_rows[ROW_PUBLIC_IPV6].muted = false;
        m_rows[ROW_BYTES_IN].value.Format(_T("%s (%s)"), CCommon::IntToString(t.in_octets, true, true), CCommon::DataSizeToString(t.in_octets));
        m_rows[ROW_BYTES_OUT].value.Format(_T("%s (%s)"), CCommon::IntToString(t.out_octets, true, true), CCommon::DataSizeToString(t.out_octets));
        m_rows[ROW_SESSION_IN].value.Format(_T("%s (%s)"), CCommon::IntToString(t.in_since_start, true, true), CCommon::DataSizeToString(t.in_since_start));
        m_rows[ROW_SESSION_OUT].value.Format(_T("%s (%s)"), CCommon::IntToString(t.out_since_start, true, true), CCommon::DataSizeToString(t.out_since_start));
        m_rows[ROW_ELAPSED].value = t.elapsed_text.c_str();
    }
    else
    {
        total_count = static_cast<int>(m_connections.size());
        MIB_IF_ROW2 network_info = GetConnectIfTable(m_connection_selected);
        const NetWorkConection connection = GetConnection(m_connection_selected);
        if_type = network_info.Type;
        oper_status = network_info.OperStatus;

        m_rows[ROW_IF_NAME].value = network_info.Alias[0] != L'\0' ? CString(network_info.Alias) : CString(_T("-"));
        m_rows[ROW_IF_DESC].value = network_info.Description[0] != L'\0'
            ? CString(network_info.Description)
            : CString(CCommon::StrToUnicode(connection.description.c_str()).c_str());
        m_rows[ROW_CONN_TYPE].value = type_to_string(network_info.Type);

        if (network_info.ReceiveLinkSpeed == network_info.TransmitLinkSpeed)
            m_rows[ROW_SPEED].value = link_speed_to_string(network_info.ReceiveLinkSpeed);
        else
            m_rows[ROW_SPEED].value.Format(_T("\x2193 %s / \x2191 %s"),
                link_speed_to_string(network_info.ReceiveLinkSpeed).GetString(),
                link_speed_to_string(network_info.TransmitLinkSpeed).GetString());

        CString mac_str;
        char buff[4]{};
        for (size_t i = 0; i < network_info.PhysicalAddressLength && i < IF_MAX_PHYS_ADDRESS_LENGTH; i++)
        {
            sprintf_s(buff, "%.2X", network_info.PhysicalAddress[i]);
            mac_str += buff;
            if (i + 1 < network_info.PhysicalAddressLength)
                mac_str += _T('-');
        }
        if (mac_str.IsEmpty())
            mac_str = _T("-");
        m_rows[ROW_MAC].value = mac_str;
        m_rows[ROW_STATUS].value = oper_status_to_string(network_info.OperStatus);

        m_rows[ROW_IPV4].value = connection.ip_address.c_str();
        wstring v6_addr;
        QueryAdapterIpv6(connection.luid, v6_addr);
        if (!v6_addr.empty() && connection.ip_address.find(L':') == wstring::npos)
        {
            m_rows[ROW_IPV6].value = v6_addr.c_str();
            m_rows[ROW_IPV6].visible = true;
        }
        else
        {
            m_rows[ROW_IPV6].value.Empty();
            m_rows[ROW_IPV6].visible = false;
        }

        m_rows[ROW_SUBNET].value = connection.subnet_mask.c_str();
        m_rows[ROW_GATEWAY].value = connection.default_gateway.c_str();

        SetPublicIpRows();

        UpdateTrafficAndElapsedRows();
    }

    m_header_title = (m_rows[ROW_IF_NAME].value != _T("-") && !m_rows[ROW_IF_NAME].value.IsEmpty())
        ? m_rows[ROW_IF_NAME].value : m_rows[ROW_IF_DESC].value;
    if (m_header_title.IsEmpty())
        m_header_title = CCommon::LoadText(_T("TXT_TITLE_NETWORK_INFO_DLG"));

    m_status_badge_text = m_rows[ROW_STATUS].value;
    m_status_is_up = (oper_status == IfOperStatusUp);
    m_header_glyph = (if_type == IF_TYPE_IEEE80211) ? L'\xE701' : (if_type == IF_TYPE_ETHERNET_CSMACD ? L'\xE839' : L'\xE774');

    m_index_text.Format(_T("%d / %d"), m_connection_selected + 1, (std::max)(1, total_count));
    SetDlgItemText(IDC_INDEX_STATIC, m_index_text);
    m_is_monitored_adapter = (m_current_connection == m_connection_selected && !theApp.m_cfg_data.m_select_all);

    if (m_prev_btn.GetSafeHwnd() != nullptr)
        m_prev_btn.EnableWindow(total_count > 1 && m_connection_selected > 0);
    if (m_next_btn.GetSafeHwnd() != nullptr)
        m_next_btn.EnableWindow(total_count > 1 && m_connection_selected + 1 < total_count);

    LayoutDialog(false);
    if (GetSafeHwnd() != nullptr)
        Invalidate(FALSE);
}

void CNetworkInfoDlg::UpdateTrafficAndElapsedRows()
{
    if (m_test_mode || m_rows.size() != ROW_COUNT)
        return;

    const MIB_IF_ROW2 network_info = GetConnectIfTable(m_connection_selected);
    const NetWorkConection connection = GetConnection(m_connection_selected);

    m_rows[ROW_BYTES_IN].value.Format(_T("%s (%s)"),
        CCommon::IntToString(network_info.InOctets, true, true), CCommon::DataSizeToString(network_info.InOctets));
    m_rows[ROW_BYTES_OUT].value.Format(_T("%s (%s)"),
        CCommon::IntToString(network_info.OutOctets, true, true), CCommon::DataSizeToString(network_info.OutOctets));

    const unsigned __int64 in_since = network_info.InOctets >= connection.in_bytes ? network_info.InOctets - connection.in_bytes : network_info.InOctets;
    m_rows[ROW_SESSION_IN].value.Format(_T("%s (%s)"),
        CCommon::IntToString(in_since, true, true), CCommon::DataSizeToString(in_since));

    const unsigned __int64 out_since = network_info.OutOctets >= connection.out_bytes ? network_info.OutOctets - connection.out_bytes : network_info.OutOctets;
    m_rows[ROW_SESSION_OUT].value.Format(_T("%s (%s)"),
        CCommon::IntToString(out_since, true, true), CCommon::DataSizeToString(out_since));

    GetProgramElapsedTime();
}

void CNetworkInfoDlg::GetProgramElapsedTime()
{
    if (m_test_mode || m_rows.size() != ROW_COUNT)
        return;
    SYSTEMTIME current_time{}, time{};
    GetLocalTime(&current_time);
    time = CCommon::CompareSystemTime(current_time, m_start_time);
    CString temp;
    temp.Format(CCommon::LoadText(IDS_HOUR_MINUTE_SECOND), time.wHour, time.wMinute, time.wSecond);
    m_rows[ROW_ELAPSED].value = temp;
}

MIB_IF_ROW2 CNetworkInfoDlg::GetConnectIfTable(int connection_index)
{
    MIB_IF_ROW2 row{};
    if (connection_index >= 0 && connection_index < static_cast<int>(m_connections.size()))
    {
        row.InterfaceLuid = m_connections[static_cast<size_t>(connection_index)].luid;
        if (row.InterfaceLuid.Value != 0 && GetIfEntry2(&row) == NO_ERROR)
            return row;
    }
    return MIB_IF_ROW2{};
}

NetWorkConection CNetworkInfoDlg::GetConnection(int connection_index)
{
    if (connection_index >= 0 && connection_index < static_cast<int>(m_connections.size()))
        return m_connections[static_cast<size_t>(connection_index)];
    return NetWorkConection();
}

UINT CNetworkInfoDlg::GetInternetIPThreadFunc(LPVOID lpParam)
{
    CCommon::SetThreadLanguage(theApp.m_general_data.language.language_id);
    HWND hDlg = reinterpret_cast<HWND>(lpParam);

    wstring ipv4_addr, ipv4_loc;
    CCommon::GetInternetIp2(ipv4_addr, ipv4_loc, false);
    if (!::IsWindow(hDlg))
        return 0;

    wstring ipv6_addr, ipv6_loc;
    CCommon::GetInternetIp2(ipv6_addr, ipv6_loc, true);
    if (!::IsWindow(hDlg))
        return 0;

    auto* payload = new PublicIpPayload();
    payload->ipv4_found = !ipv4_addr.empty();
    if (payload->ipv4_found)
        payload->ipv4 = ipv4_loc.empty() ? CString(ipv4_addr.c_str()) : (CString(ipv4_addr.c_str()) + _T(" (") + CString(ipv4_loc.c_str()) + _T(")"));
    payload->ipv6_found = !ipv6_addr.empty();
    if (payload->ipv6_found)
        payload->ipv6 = ipv6_loc.empty() ? CString(ipv6_addr.c_str()) : (CString(ipv6_addr.c_str()) + _T(" (") + CString(ipv6_loc.c_str()) + _T(")"));

    if (!::PostMessageW(hDlg, WM_PUBLIC_IP_RESULT, reinterpret_cast<WPARAM>(payload), 0))
        delete payload;
    return 0;
}

LRESULT CNetworkInfoDlg::OnPublicIpResult(WPARAM wParam, LPARAM)
{
    auto* payload = reinterpret_cast<PublicIpPayload*>(wParam);
    bool found = false;
    if (payload != nullptr)
    {
        //An address that was not found reads "Not available"; when neither was, the rows offer the lookup again
        m_public_ipv4_value = payload->ipv4_found ? payload->ipv4 : CString();
        m_public_ipv6_value = payload->ipv6_found ? payload->ipv6 : CString();
        found = payload->ipv4_found || payload->ipv6_found;
        delete payload;
    }
    m_ip_acquiring = false;
    m_ip_acquired = found;
    m_ip_failed = !found;
    if (m_rows.size() == ROW_COUNT)
    {
        SetPublicIpRows();
        LayoutDialog(false);
        Invalidate(FALSE);
    }
    return 0;
}

void CNetworkInfoDlg::SetPublicIpRows()
{
    if (m_rows.size() != ROW_COUNT)
        return;
    auto set_row = [&](RowId id, const CString& found_value)
    {
        InfoRow& row = m_rows[id];
        if (m_ip_acquired)
        {
            row.value = found_value.IsEmpty() ? NotAvailableText() : found_value;
            row.action_hint = false;
            row.muted = found_value.IsEmpty();
        }
        else if (m_ip_acquiring)
        {
            row.value = LookingUpText();
            row.action_hint = false;
            row.muted = true;
        }
        else
        {
            row.value = m_ip_failed ? TryAgainText() : LookUpText();
            row.action_hint = true;
            row.muted = false;
        }
    };
    set_row(ROW_PUBLIC_IPV4, m_public_ipv4_value);
    set_row(ROW_PUBLIC_IPV6, m_public_ipv6_value);
}

bool CNetworkInfoDlg::IsLinkRow(int row) const
{
    return row >= 0 && row < static_cast<int>(m_rows.size()) && m_rows[static_cast<size_t>(row)].visible
        && m_rows[static_cast<size_t>(row)].action_hint;
}

void CNetworkInfoDlg::StartPublicIpLookup()
{
    //Asks the public address services only now (the user clicked "Look up"); both rows show the progress
    if (m_test_mode || m_ip_acquired || m_ip_acquiring || m_rows.size() != ROW_COUNT)
        return;
    m_ip_acquiring = true;
    m_ip_failed = false;
    SetPublicIpRows();
    LayoutDialog(false);
    Invalidate(FALSE);
    m_pGetIPThread = AfxBeginThread(GetInternetIPThreadFunc, reinterpret_cast<LPVOID>(GetSafeHwnd()));
}

CString CNetworkInfoDlg::GetDialogName() const
{
    return _T("NetworkInfoDlg");
}

void CNetworkInfoDlg::DoDataExchange(CDataExchange* pDX)
{
    CBaseDialog::DoDataExchange(pDX);
    DDX_Control(pDX, IDC_INFO_LIST1, m_info_list);
    DDX_Control(pDX, IDC_PREVIOUS_BUTTON, m_prev_btn);
    DDX_Control(pDX, IDC_NEXT_BUTTON, m_next_btn);
    DDX_Control(pDX, IDOK, m_close_btn);
}

BEGIN_MESSAGE_MAP(CNetworkInfoDlg, CBaseDialog)
    ON_COMMAND(ID_COPY_TEXT, &CNetworkInfoDlg::OnCopyValue)
    ON_COMMAND(ID_COPY_VALUE, &CNetworkInfoDlg::OnCopyValue)
    ON_COMMAND(ID_COPY_ALL_INFO, &CNetworkInfoDlg::OnCopyAll)
    ON_BN_CLICKED(IDC_NET_INFO_COPY_ALL_BTN, &CNetworkInfoDlg::OnCopyAll)
    ON_WM_CLOSE()
    ON_BN_CLICKED(IDC_PREVIOUS_BUTTON, &CNetworkInfoDlg::OnBnClickedPreviousButton)
    ON_BN_CLICKED(IDC_NEXT_BUTTON, &CNetworkInfoDlg::OnBnClickedNextButton)
    ON_WM_TIMER()
    ON_WM_MOUSEWHEEL()
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_SETCURSOR()
    ON_WM_CONTEXTMENU()
    ON_WM_VSCROLL()
    ON_MESSAGE(WM_DPICHANGED, &CNetworkInfoDlg::OnDpiChanged)
    ON_MESSAGE(WM_PRINTCLIENT, &CNetworkInfoDlg::OnPrintClient)
    ON_MESSAGE(WM_PUBLIC_IP_RESULT, &CNetworkInfoDlg::OnPublicIpResult)
END_MESSAGE_MAP()

void CNetworkInfoDlg::SyncButtonThemes()
{
    const Win11DialogTheme theme = Win11DialogTheme::Resolve(IsDarkTheme(), IsHighContrastTheme());
    const int dpi = GetEffectiveDpi();

    for (CWin11PillButton* b : { &m_prev_btn, &m_next_btn })
    {
        if (b->GetSafeHwnd() != nullptr)
        {
            b->SetRenderDpi(dpi);
            b->SetSurfaceColor(theme.window_bg);
            b->SetThemeState(IsDarkTheme(), IsHighContrastTheme());
        }
    }
    if (m_copy_all_btn.GetSafeHwnd() != nullptr)
    {
        m_copy_all_btn.SetRenderDpi(dpi);
        m_copy_all_btn.SetSurfaceColor(theme.footer_bg);
        m_copy_all_btn.SetThemeState(IsDarkTheme(), IsHighContrastTheme());
    }
    if (m_close_btn.GetSafeHwnd() != nullptr)
    {
        m_close_btn.SetPrimary(true);
        m_close_btn.SetRenderDpi(dpi);
        m_close_btn.SetSurfaceColor(theme.footer_bg);
        m_close_btn.SetThemeState(IsDarkTheme(), IsHighContrastTheme());
    }
}

void CNetworkInfoDlg::OnApplyTheme()
{
    SyncButtonThemes();
    if (GetSafeHwnd() != nullptr)
        Invalidate(FALSE);
}

void CNetworkInfoDlg::RefreshForTestDpi()
{
    RebuildFonts();
    ShowInfo();
    LayoutDialog(true);
    SyncButtonThemes();
    Invalidate(FALSE);
}

void CNetworkInfoDlg::LayoutDialog(bool resize_window)
{
    if (GetSafeHwnd() == nullptr || m_rows.empty())
        return;

    for (CWnd* b : { static_cast<CWnd*>(&m_prev_btn), static_cast<CWnd*>(&m_next_btn), static_cast<CWnd*>(&m_copy_all_btn), static_cast<CWnd*>(&m_close_btn) })
    {
        if (b->GetSafeHwnd() != nullptr)
            b->SetFont(&m_body_font, FALSE);
    }

    CClientDC dc(this);
    const int margin = Scale(18);
    const int footer_h = Scale(52);
    const int card_pad_x = Scale(14);
    const int row_pad_y = Scale(6);
    const int min_row_h = Scale(26);

    CRect rc_client;
    GetClientRect(&rc_client);
    int client_w = rc_client.Width();
    if (resize_window || client_w < Scale(360))
        client_w = Scale(568);

    // Measure header height so long adapter names stack cleanly above pills instead of truncating
    int header_h = Scale(60);
    {
        HGDIOBJ old_hf = dc.SelectObject(&m_badge_font);
        CString mon_text = m_is_monitored_adapter ? CCommon::LoadText(IDS_NET_MONITORED) : CString();
        CRect cs(0, 0, 0, 0), cm(0, 0, 0, 0);
        dc.DrawTextW(m_status_badge_text, &cs, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        int pills_w = cs.Width() + Scale(22);
        if (!mon_text.IsEmpty())
        {
            dc.DrawTextW(mon_text, &cm, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            pills_w += cm.Width() + Scale(20);
        }
        dc.SelectObject(&m_title_font);
        CRect ct(0, 0, 0, 0);
        dc.DrawTextW(m_header_title, &ct, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        const int avail_hdr_w = (std::max)(Scale(120), client_w - margin * 2 - Scale(38 + 12) - Scale(118));
        if (ct.Width() + Scale(10) + pills_w > avail_hdr_w)
        {
            const int wrapped_th = Win11DialogDraw::MeasureWrappedHeight(dc, m_header_title, avail_hdr_w);
            header_h = (std::max)(Scale(68), wrapped_th + Scale(20 + 22));
        }
        dc.SelectObject(old_hf);
    }

    // Measure content inside cards at (client_w - 2 * margin) using per-row natural label width
    auto compute_content_layout = [&](int avail_w) -> int
    {
        const int card_left = margin;
        const int card_w = (std::max)(Scale(260), avail_w - margin * 2);
        const int inner_w = card_w - card_pad_x * 2;
        const int col_gap = Scale(14);
        const int copy_gutter = Scale(18);

        HGDIOBJ old_font = dc.SelectObject(&m_body_font);
        int y = 0;
        for (int s = 0; s < 3; s++)
        {
            dc.SelectObject(&m_section_font);
            const int sec_h = (std::max)(static_cast<int>(dc.GetTextExtent(_T("AY")).cy), Scale(15));
            m_rc_section_hdr[s] = CRect(card_left + Scale(2), y, card_left + card_w, y + sec_h);
            y += sec_h + Scale(5);

            const int card_top = y;
            y += Scale(3);
            for (auto& r : m_rows)
            {
                if (!r.visible || r.section != s)
                {
                    if (r.section == s)
                        r.rect.SetRectEmpty();
                    continue;
                }
                dc.SelectObject(&m_body_font);
                CRect rc_lbl_single(0, 0, 0, 0);
                dc.DrawTextW(r.label, &rc_lbl_single, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
                const int row_lbl_w = (std::min)(inner_w * 46 / 100, (std::max)(Scale(96), static_cast<int>(rc_lbl_single.Width()) + Scale(4)));
                const int row_val_w = (std::max)(Scale(110), inner_w - row_lbl_w - col_gap - copy_gutter);

                const int lh = Win11DialogDraw::MeasureWrappedHeight(dc, r.label, row_lbl_w);
                dc.SelectObject(r.action_hint ? &m_body_font : &m_value_font);
                const int vh = Win11DialogDraw::MeasureWrappedHeight(dc, r.value, row_val_w, DT_RIGHT);
                const int rh = (std::max)(min_row_h, (std::max)(lh, vh) + row_pad_y * 2);
                r.rect = CRect(card_left + Scale(4), y, card_left + card_w - Scale(4), y + rh);
                y += rh;
            }
            y += Scale(3);
            m_rc_cards[s] = CRect(card_left, card_top, card_left + card_w, y);
            y += Scale(12);
        }
        dc.SelectObject(old_font);
        return y;
    };

    m_content_height = compute_content_layout(client_w);

    if (resize_window)
    {
        const int ideal_client_h = header_h + m_content_height + Scale(4) + footer_h;
        CRect wnd_rc(0, 0, client_w, ideal_client_h);
        ::AdjustWindowRectEx(&wnd_rc, GetStyle(), FALSE, GetExStyle());

        if (!m_test_mode)
        {
            HMONITOR mon = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{ sizeof(mi) };
            if (::GetMonitorInfoW(mon, &mi))
            {
                const int max_h = (mi.rcWork.bottom - mi.rcWork.top) - Scale(32);
                if (wnd_rc.Height() > max_h)
                    wnd_rc.bottom = wnd_rc.top + max_h;
            }
        }
        SetWindowPos(nullptr, 0, 0, wnd_rc.Width(), wnd_rc.Height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        GetClientRect(&rc_client);
        client_w = rc_client.Width();
    }

    const int client_h = rc_client.Height();
    m_rc_header_area = CRect(0, 0, client_w, header_h);
    m_footer_top_y = (std::max)(header_h, client_h - footer_h);
    m_rc_viewport = CRect(0, header_h, client_w, m_footer_top_y);

    // Configure vertical scrollbar only when viewport is shorter than content
    const int view_h = m_rc_viewport.Height();
    const bool need_vscroll = (!m_test_mode && m_content_height > view_h + 2 && view_h > Scale(40));
    if (need_vscroll)
    {
        ShowScrollBar(SB_VERT, TRUE);
        GetClientRect(&rc_client);
        if (rc_client.Width() != client_w)
        {
            client_w = rc_client.Width();
            m_content_height = compute_content_layout(client_w);
            m_rc_header_area.right = client_w;
            m_rc_viewport.right = client_w;
        }
        SCROLLINFO si{ sizeof(si) };
        si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        si.nMin = 0;
        si.nMax = m_content_height - 1;
        si.nPage = static_cast<UINT>((std::max)(1, view_h));
        m_scroll_y = (std::max)(0, (std::min)(m_scroll_y, m_content_height - view_h));
        si.nPos = m_scroll_y;
        SetScrollInfo(SB_VERT, &si, TRUE);
    }
    else
    {
        m_scroll_y = 0;
        if ((GetStyle() & WS_VSCROLL) != 0)
            ShowScrollBar(SB_VERT, FALSE);
    }

    // Position header "< 1 / N >" controls
    const int nav_btn_w = Scale(30);
    const int nav_btn_h = Scale(28);
    const int nav_y = (header_h - nav_btn_h) / 2;
    HGDIOBJ old_font = dc.SelectObject(&m_value_font);
    CRect rc_idx_txt(0, 0, 0, 0);
    dc.DrawTextW(m_index_text.IsEmpty() ? CString(_T("9 / 9")) : m_index_text, &rc_idx_txt, DT_CALCRECT | DT_SINGLELINE);
    const int idx_w = (std::max)(Scale(44), static_cast<int>(rc_idx_txt.Width()) + Scale(16));

    const int next_x = client_w - margin - nav_btn_w;
    const int prev_x = next_x - idx_w - nav_btn_w;
    if (m_prev_btn.GetSafeHwnd() != nullptr)
        m_prev_btn.SetWindowPos(nullptr, prev_x, nav_y, nav_btn_w, nav_btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
    if (m_next_btn.GetSafeHwnd() != nullptr)
        m_next_btn.SetWindowPos(nullptr, next_x, nav_y, nav_btn_w, nav_btn_h, SWP_NOZORDER | SWP_NOACTIVATE);

    // Position footer buttons ("Copy all" on left, "Close" on right)
    dc.SelectObject(&m_body_font);
    const int btn_h = Scale(30);
    const int btn_y = m_footer_top_y + (footer_h - btn_h) / 2;

    if (m_copy_all_btn.GetSafeHwnd() != nullptr)
    {
        CString copy_lbl;
        m_copy_all_btn.GetWindowTextW(copy_lbl);
        CRect rc_cp(0, 0, 0, 0);
        dc.DrawTextW(copy_lbl, &rc_cp, DT_CALCRECT | DT_SINGLELINE);
        const int copy_w = (std::max)(Scale(98), static_cast<int>(rc_cp.Width()) + Scale(44));
        m_copy_all_btn.SetWindowPos(nullptr, margin, btn_y, copy_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (m_close_btn.GetSafeHwnd() != nullptr)
    {
        CString close_lbl;
        m_close_btn.GetWindowTextW(close_lbl);
        CRect rc_cl(0, 0, 0, 0);
        dc.DrawTextW(close_lbl, &rc_cl, DT_CALCRECT | DT_SINGLELINE);
        const int close_w = (std::max)(Scale(88), static_cast<int>(rc_cl.Width()) + Scale(32));
        m_close_btn.SetWindowPos(nullptr, client_w - margin - close_w, btn_y, close_w, btn_h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    dc.SelectObject(old_font);
}

BOOL CNetworkInfoDlg::OnInitDialog()
{
    CBaseDialog::OnInitDialog();

    SetIcon(theApp.GetMenuIcon(IDI_INFO), FALSE);

    // Hide legacy controls whose UI is replaced by the Win11 card surface
    if (m_info_list.GetSafeHwnd() != nullptr)
        m_info_list.ShowWindow(SW_HIDE);
    if (CWnd* pIdx = GetDlgItem(IDC_INDEX_STATIC))
        pIdx->ShowWindow(SW_HIDE);

    m_prev_btn.SetWindowTextW(_T(""));
    m_prev_btn.SetIconGlyph(L'\xE76B');
    m_next_btn.SetWindowTextW(_T(""));
    m_next_btn.SetIconGlyph(L'\xE76C');

    CString copy_all_label = CCommon::LoadText(IDS_NET_COPY_ALL_BTN);
    if (copy_all_label.IsEmpty())
        copy_all_label = _T("Copy all");
    m_copy_all_btn.Create(copy_all_label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        CRect(0, 0, 100, 30), this, IDC_NET_INFO_COPY_ALL_BTN);
    m_copy_all_btn.SetIconGlyph(L'\xE8C8');

    CAccHelper::SetName(m_prev_btn.GetSafeHwnd(), CCommon::LoadText(L"TXT_ACC_PREVIOUS_CONNECTION"));
    CAccHelper::SetName(m_next_btn.GetSafeHwnd(), CCommon::LoadText(L"TXT_ACC_NEXT_CONNECTION"));
    CAccHelper::SetName(m_copy_all_btn.GetSafeHwnd(), copy_all_label);

    if (!m_test_mode)
        CAdapterCommon::RefreshIpAddress(m_connections);

    RebuildFonts();
    InitRows();
    ShowInfo();
    LayoutDialog(true);
    SyncButtonThemes();

    // Ensure dialog stays inside monitor work area after initial Win11 sizing
    if (!m_test_mode && (GetStyle() & WS_CHILD) == 0)
    {
        CRect rect;
        GetWindowRect(&rect);
        HMONITOR monitor = ::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{ sizeof(info) };
        if (::GetMonitorInfoW(monitor, &info))
        {
            const CRect work{ info.rcWork };
            CPoint pos(work.left + (work.Width() - rect.Width()) / 2, work.top + (work.Height() - rect.Height()) / 2);
            pos.x = (std::max)(work.left, (std::min)(pos.x, work.right - rect.Width()));
            pos.y = (std::max)(work.top, (std::min)(pos.y, work.bottom - rect.Height()));
            SetWindowPos(nullptr, pos.x, pos.y, 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        SetTimer(CONNECTION_DETAIL_TIMER, 1000, nullptr);
    }

    return TRUE;
}

CString CNetworkInfoDlg::BuildAllInfoText() const
{
    CString report;
    for (const auto& r : m_rows)
    {
        if (!r.visible || r.action_hint || r.muted)     //"Look up", "Looking up…": no value yet
            continue;
        CString val = r.value;
        val.Replace(_T("\r\n"), _T(", "));
        report += r.label + _T(": ") + val + _T("\r\n");
    }
    return report;
}

void CNetworkInfoDlg::TriggerCopiedBanner()
{
    m_copied_until_tick = ::GetTickCount64() + 1800ULL;
    SetTimer(COPIED_FEEDBACK_TIMER, 1900, nullptr);
    Invalidate(FALSE);
}

void CNetworkInfoDlg::OnCopyText()
{
    OnCopyValue();
}

void CNetworkInfoDlg::OnCopyValue()
{
    if (m_selected_row < 0 || m_selected_row >= static_cast<int>(m_rows.size()) || !m_rows[static_cast<size_t>(m_selected_row)].visible)
        return;
    if (m_rows[static_cast<size_t>(m_selected_row)].action_hint || m_rows[static_cast<size_t>(m_selected_row)].muted)
        return;
    const CString& val = m_rows[static_cast<size_t>(m_selected_row)].value;
    if (val.IsEmpty())
        return;
    if (!CCommon::CopyStringToClipboard(wstring(val.GetString())))
        CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_COPY_TO_CLIPBOARD_FAILED), MB_OK | MB_ICONWARNING);
    else
        TriggerCopiedBanner();
}

void CNetworkInfoDlg::OnCopyAll()
{
    const CString all_text = BuildAllInfoText();
    if (!CCommon::CopyStringToClipboard(wstring(all_text.GetString())))
        CheckitMessageBox(m_hWnd, CCommon::LoadText(IDS_COPY_TO_CLIPBOARD_FAILED), MB_OK | MB_ICONWARNING);
    else
        TriggerCopiedBanner();
}

int CNetworkInfoDlg::HitTestRow(CPoint pt_client) const
{
    if (!m_rc_viewport.PtInRect(pt_client))
        return -1;
    const CPoint pt_content(pt_client.x, pt_client.y - m_rc_viewport.top + m_scroll_y);
    for (size_t i = 0; i < m_rows.size(); i++)
    {
        if (m_rows[i].visible && m_rows[i].rect.PtInRect(pt_content))
            return static_cast<int>(i);
    }
    return -1;
}

void CNetworkInfoDlg::OnContextMenu(CWnd*, CPoint point)
{
    CPoint pt_client = point;
    if (point.x == -1 && point.y == -1)
    {
        if (m_selected_row >= 0 && m_selected_row < static_cast<int>(m_rows.size()) && m_rows[static_cast<size_t>(m_selected_row)].visible)
        {
            const CRect& rr = m_rows[static_cast<size_t>(m_selected_row)].rect;
            pt_client = CPoint(rr.CenterPoint().x, rr.bottom - m_scroll_y + m_rc_viewport.top);
        }
        else
        {
            pt_client = m_rc_viewport.CenterPoint();
        }
        point = pt_client;
        ClientToScreen(&point);
    }
    else
    {
        ScreenToClient(&pt_client);
        const int hit = HitTestRow(pt_client);
        if (hit >= 0)
        {
            m_selected_row = hit;
            Invalidate(FALSE);
        }
    }

    CMenu popup;
    if (!popup.CreatePopupMenu())
        return;

    CString copy_val_text = CCommon::LoadText(IDS_NET_COPY_VALUE);
    if (copy_val_text.IsEmpty())
        copy_val_text = _T("&Copy value");
    copy_val_text += _T("\tCtrl+C");

    CString copy_all_text = CCommon::LoadText(IDS_NET_COPY_ALL);
    if (copy_all_text.IsEmpty())
        copy_all_text = _T("Copy &all");

    const bool has_row_val = (m_selected_row >= 0 && m_selected_row < static_cast<int>(m_rows.size())
        && m_rows[static_cast<size_t>(m_selected_row)].visible
        && !m_rows[static_cast<size_t>(m_selected_row)].action_hint && !m_rows[static_cast<size_t>(m_selected_row)].muted
        && !m_rows[static_cast<size_t>(m_selected_row)].value.IsEmpty());

    popup.AppendMenuW(MF_STRING | (has_row_val ? MF_ENABLED : MF_GRAYED), ID_COPY_VALUE, copy_val_text);
    popup.AppendMenuW(MF_STRING | MF_ENABLED, ID_COPY_ALL_INFO, copy_all_text);
    popup.TrackPopupMenu(TPM_LEFTALIGN | TPM_RIGHTBUTTON, point.x, point.y, this);
}

void CNetworkInfoDlg::OnMouseMove(UINT nFlags, CPoint point)
{
    if (!m_tracking_mouse)
    {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        if (::_TrackMouseEvent(&tme))
            m_tracking_mouse = true;
    }
    const int hit = HitTestRow(point);
    if (hit != m_hover_row)
    {
        m_hover_row = hit;
        Invalidate(FALSE);
    }
    CBaseDialog::OnMouseMove(nFlags, point);
}

void CNetworkInfoDlg::OnMouseLeave()
{
    m_tracking_mouse = false;
    if (m_hover_row != -1)
    {
        m_hover_row = -1;
        Invalidate(FALSE);
    }
    CBaseDialog::OnMouseLeave();
}

void CNetworkInfoDlg::OnLButtonDown(UINT nFlags, CPoint point)
{
    const int hit = HitTestRow(point);
    if (hit >= 0)
    {
        m_selected_row = hit;
        Invalidate(FALSE);
    }
    //A link row runs on release over the same row, like a button
    m_pressed_link_row = IsLinkRow(hit) ? hit : -1;
    CBaseDialog::OnLButtonDown(nFlags, point);
}

void CNetworkInfoDlg::OnLButtonUp(UINT nFlags, CPoint point)
{
    const int pressed = m_pressed_link_row;
    m_pressed_link_row = -1;
    if (pressed >= 0 && HitTestRow(point) == pressed && IsLinkRow(pressed))
        StartPublicIpLookup();
    CBaseDialog::OnLButtonUp(nFlags, point);
}

BOOL CNetworkInfoDlg::OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message)
{
    if (nHitTest == HTCLIENT && IsLinkRow(m_hover_row))
    {
        ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
        return TRUE;
    }
    return CBaseDialog::OnSetCursor(pWnd, nHitTest, message);
}

void CNetworkInfoDlg::OnLButtonDblClk(UINT nFlags, CPoint point)
{
    const int hit = HitTestRow(point);
    if (hit >= 0)
    {
        m_selected_row = hit;
        if (IsLinkRow(hit))
            StartPublicIpLookup();
        else
            OnCopyValue();
    }
    CBaseDialog::OnLButtonDblClk(nFlags, point);
}

void CNetworkInfoDlg::ClampScroll()
{
    const int max_scroll = (std::max)(0, m_content_height - m_rc_viewport.Height());
    m_scroll_y = (std::max)(0, (std::min)(m_scroll_y, max_scroll));
    if ((GetStyle() & WS_VSCROLL) != 0)
        SetScrollPos(SB_VERT, m_scroll_y, TRUE);
}

void CNetworkInfoDlg::EnsureRowVisible(int row_index)
{
    if (row_index < 0 || row_index >= static_cast<int>(m_rows.size()) || !m_rows[static_cast<size_t>(row_index)].visible)
        return;
    const CRect& rr = m_rows[static_cast<size_t>(row_index)].rect;
    const int view_h = m_rc_viewport.Height();
    if (rr.top < m_scroll_y)
        m_scroll_y = rr.top - Scale(8);
    else if (rr.bottom > m_scroll_y + view_h)
        m_scroll_y = rr.bottom - view_h + Scale(8);
    ClampScroll();
}

void CNetworkInfoDlg::OnVScroll(UINT nSBCode, UINT, CScrollBar*)
{
    const int line_step = Scale(28);
    const int page_step = (std::max)(line_step, m_rc_viewport.Height() - Scale(28));
    switch (nSBCode)
    {
    case SB_LINEUP: m_scroll_y -= line_step; break;
    case SB_LINEDOWN: m_scroll_y += line_step; break;
    case SB_PAGEUP: m_scroll_y -= page_step; break;
    case SB_PAGEDOWN: m_scroll_y += page_step; break;
    case SB_TOP: m_scroll_y = 0; break;
    case SB_BOTTOM: m_scroll_y = m_content_height; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION:
    {
        SCROLLINFO si{ sizeof(si), SIF_TRACKPOS };
        GetScrollInfo(SB_VERT, &si);
        m_scroll_y = si.nTrackPos;
        break;
    }
    default: return;
    }
    ClampScroll();
    Invalidate(FALSE);
}

void CNetworkInfoDlg::OnSize(UINT nType, int cx, int cy)
{
    CBaseDialog::OnSize(nType, cx, cy);
    if (nType != SIZE_MINIMIZED && cx > 0 && cy > 0 && !m_rows.empty())
    {
        LayoutDialog(false);
        Invalidate(FALSE);
    }
}

LRESULT CNetworkInfoDlg::OnDpiChanged(WPARAM wParam, LPARAM lParam)
{
    LRESULT res = CBaseDialog::OnDpiChanged(wParam, lParam);
    RebuildFonts();
    LayoutDialog(false);
    SyncButtonThemes();
    Invalidate(FALSE);
    return res;
}

void CNetworkInfoDlg::OnClose()
{
    CBaseDialog::OnClose();
}

void CNetworkInfoDlg::OnBnClickedPreviousButton()
{
    const int count = m_test_mode ? static_cast<int>(m_test_adapters.size()) : static_cast<int>(m_connections.size());
    if (count > 1 && m_connection_selected > 0)
    {
        m_connection_selected--;
        ShowInfo();
    }
}

void CNetworkInfoDlg::OnBnClickedNextButton()
{
    const int count = m_test_mode ? static_cast<int>(m_test_adapters.size()) : static_cast<int>(m_connections.size());
    if (count > 1 && m_connection_selected + 1 < count)
    {
        m_connection_selected++;
        ShowInfo();
    }
}

BOOL CNetworkInfoDlg::PreTranslateMessage(MSG* pMsg)
{
    if (pMsg->message == WM_KEYDOWN)
    {
        if (pMsg->wParam == 'C' && (::GetKeyState(VK_CONTROL) & 0x8000) != 0)
        {
            if ((::GetKeyState(VK_SHIFT) & 0x8000) != 0)
                OnCopyAll();
            else
                OnCopyValue();
            return TRUE;
        }

        auto move_selection = [&](int delta)
        {
            int cur = (std::max)(0, m_selected_row);
            const int total = static_cast<int>(m_rows.size());
            for (int step = 0; step < total; step++)
            {
                const int next = cur + delta;
                if (next < 0 || next >= total)
                    break;
                cur = next;
                if (m_rows[static_cast<size_t>(cur)].visible)
                {
                    m_selected_row = cur;
                    EnsureRowVisible(m_selected_row);
                    Invalidate(FALSE);
                    break;
                }
            }
        };

        //Enter / Space on a link row ("Look up") runs it; elsewhere Enter keeps closing the window
        if ((pMsg->wParam == VK_RETURN || pMsg->wParam == VK_SPACE) && ::GetFocus() == m_hWnd && IsLinkRow(m_selected_row))
        {
            StartPublicIpLookup();
            return TRUE;
        }
        if (pMsg->wParam == VK_UP)
        {
            move_selection(-1);
            return TRUE;
        }
        if (pMsg->wParam == VK_DOWN)
        {
            move_selection(1);
            return TRUE;
        }
        if (pMsg->wParam == VK_LEFT)
        {
            OnBnClickedPreviousButton();
            return TRUE;
        }
        if (pMsg->wParam == VK_RIGHT)
        {
            OnBnClickedNextButton();
            return TRUE;
        }
    }
    return CBaseDialog::PreTranslateMessage(pMsg);
}

void CNetworkInfoDlg::OnTimer(UINT_PTR nIDEvent)
{
    if (nIDEvent == CONNECTION_DETAIL_TIMER)
    {
        UpdateTrafficAndElapsedRows();
        InvalidateRect(&m_rc_viewport, FALSE);
        return;
    }
    if (nIDEvent == COPIED_FEEDBACK_TIMER)
    {
        KillTimer(COPIED_FEEDBACK_TIMER);
        m_copied_until_tick = 0;
        Invalidate(FALSE);
        return;
    }
    CBaseDialog::OnTimer(nIDEvent);
}

BOOL CNetworkInfoDlg::OnMouseWheel(UINT nFlags, short zDelta, CPoint pt)
{
    if (m_content_height > m_rc_viewport.Height() + 2 && (nFlags & MK_CONTROL) == 0)
    {
        m_scroll_y -= (zDelta / WHEEL_DELTA) * Scale(42);
        ClampScroll();
        Invalidate(FALSE);
        return TRUE;
    }
    if (zDelta > 0)
        OnBnClickedPreviousButton();
    else if (zDelta < 0)
        OnBnClickedNextButton();
    return CBaseDialog::OnMouseWheel(nFlags, zDelta, pt);
}

void CNetworkInfoDlg::PaintDialog(CDC& dc, const CRect& rc_client)
{
    const Win11DialogTheme theme = Win11DialogTheme::Resolve(IsDarkTheme(), IsHighContrastTheme());
    const int margin = Scale(18);
    const int card_pad_x = Scale(14);
    const int radius = Scale(8);
    const float border_w = static_cast<float>((std::max)(1, Scale(1)));

    dc.FillSolidRect(&rc_client, theme.window_bg);
    dc.SetBkMode(TRANSPARENT);

    // 1. Header Strip
    const bool has_hdr_icon = (m_icon_font_lg.GetSafeHandle() != nullptr) && CheckitIconFont::HasGlyph(m_header_glyph);
    const int badge_sz = Scale(38);
    const int badge_y = (m_rc_header_area.Height() - badge_sz) / 2;
    const CRect rc_badge(margin, badge_y, margin + badge_sz, badge_y + badge_sz);
    HGDIOBJ old_font = dc.SelectObject(&m_body_font);
    if (has_hdr_icon)
    {
        Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), rc_badge, Scale(9), theme.badge_bg, 255, theme.card_border, 150, border_w);
        dc.SelectObject(&m_icon_font_lg);
        dc.SetTextColor(theme.accent);
        wchar_t hdr_ico[2]{ m_header_glyph, 0 };
        CRect rc_ico = rc_badge;
        dc.DrawTextW(hdr_ico, 1, &rc_ico, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Measure right-side "< 1 / N >" block so header title never overlaps it
    CRect rc_prev(0, 0, 0, 0), rc_next(0, 0, 0, 0);
    if (m_prev_btn.GetSafeHwnd() != nullptr)
    {
        m_prev_btn.GetWindowRect(&rc_prev);
        ScreenToClient(&rc_prev);
    }
    if (m_next_btn.GetSafeHwnd() != nullptr)
    {
        m_next_btn.GetWindowRect(&rc_next);
        ScreenToClient(&rc_next);
    }
    if (rc_prev.Width() > 0 && rc_next.Width() > 0)
    {
        dc.SelectObject(m_is_monitored_adapter ? &m_value_font : &m_body_font);
        dc.SetTextColor(m_is_monitored_adapter ? theme.text_primary : theme.text_secondary);
        CRect rc_idx(rc_prev.right, m_rc_header_area.top, rc_next.left, m_rc_header_area.bottom);
        dc.DrawTextW(m_index_text, &rc_idx, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Status pill & Monitored pill
    dc.SelectObject(&m_badge_font);
    auto draw_pill_at = [&](int& cur_x, int py, const CString& text, COLORREF bg, COLORREF fg)
    {
        if (text.IsEmpty())
            return;
        CRect calc(0, 0, 0, 0);
        dc.DrawTextW(text, &calc, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        const int pw = calc.Width() + Scale(14);
        const int ph = Scale(20);
        CRect rp(cur_x, py, cur_x + pw, py + ph);
        Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), rp, ph / 2, bg, 255, theme.high_contrast ? fg : 0, theme.high_contrast ? 255 : 0, border_w);
        dc.SetTextColor(fg);
        dc.DrawTextW(text, &rp, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        cur_x += pw + Scale(6);
    };

    const int nav_left = (rc_prev.Width() > 0 ? rc_prev.left : (rc_client.right - margin)) - Scale(12);
    const int title_x = has_hdr_icon ? (rc_badge.right + Scale(12)) : margin;
    const int avail_hdr_w = (std::max)(Scale(80), nav_left - title_x);

    CString mon_text = m_is_monitored_adapter ? CCommon::LoadText(IDS_NET_MONITORED) : CString();
    CRect c_stat(0, 0, 0, 0), c_mon(0, 0, 0, 0);
    dc.DrawTextW(m_status_badge_text, &c_stat, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    int pills_w = c_stat.Width() + Scale(22);
    if (!mon_text.IsEmpty())
    {
        dc.DrawTextW(mon_text, &c_mon, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        pills_w += c_mon.Width() + Scale(20);
    }

    dc.SelectObject(&m_title_font);
    CRect c_title(0, 0, 0, 0);
    dc.DrawTextW(m_header_title, &c_title, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    dc.SetTextColor(theme.text_primary);

    if (c_title.Width() + Scale(10) + pills_w <= avail_hdr_w)
    {
        // Single-row inline header when adapter name + pills fit comfortably
        const int actual_title_w = static_cast<int>(c_title.Width()) + Scale(2);
        CRect rc_title(title_x, m_rc_header_area.top, title_x + actual_title_w, m_rc_header_area.bottom);
        dc.DrawTextW(m_header_title, &rc_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        dc.SelectObject(&m_badge_font);
        int pill_x = rc_title.right + Scale(8);
        const int py = (m_rc_header_area.Height() - Scale(20)) / 2;
        draw_pill_at(pill_x, py, m_status_badge_text, m_status_is_up ? theme.status_up_bg : theme.status_down_bg,
            m_status_is_up ? theme.status_up_fg : theme.status_down_fg);
        if (!mon_text.IsEmpty())
            draw_pill_at(pill_x, py, mon_text, theme.badge_bg, theme.accent);
    }
    else
    {
        // Stacked two-deck header so long adapter names wrap cleanly without truncation
        CRect rc_tprobe(0, 0, avail_hdr_w, 0);
        dc.DrawTextW(m_header_title, &rc_tprobe, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
        const int pill_h = Scale(20);
        const int stack_gap = Scale(4);
        const int total_stack_h = rc_tprobe.Height() + stack_gap + pill_h;
        const int top_y = (std::max)(Scale(6), (m_rc_header_area.Height() - total_stack_h) / 2);

        CRect rc_title(title_x, top_y, title_x + avail_hdr_w, top_y + rc_tprobe.Height() + 2);
        dc.DrawTextW(m_header_title, &rc_title, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);

        dc.SelectObject(&m_badge_font);
        int pill_x = title_x;
        const int py = top_y + rc_tprobe.Height() + stack_gap;
        draw_pill_at(pill_x, py, m_status_badge_text, m_status_is_up ? theme.status_up_bg : theme.status_down_bg,
            m_status_is_up ? theme.status_up_fg : theme.status_down_fg);
        if (!mon_text.IsEmpty())
            draw_pill_at(pill_x, py, mon_text, theme.badge_bg, theme.accent);
    }

    // 2. Clipped Viewport for Cards
    const int saved_dc = dc.SaveDC();
    dc.IntersectClipRect(&m_rc_viewport);

    static const wchar_t* const SEC_KEYS[3] = { IDS_NET_CARD_ADAPTER, IDS_NET_CARD_ADDRESSING, IDS_NET_CARD_TRAFFIC };
    static const wchar_t* const SEC_FALLBACK[3] = { L"ADAPTER & LINK", L"IP ADDRESSING", L"TRAFFIC & SESSION" };

    const int card_w = m_rc_cards[0].Width();
    const int inner_w = card_w - card_pad_x * 2;
    const int col_gap = Scale(14);
    const int copy_gutter = Scale(18);
    const int y_off = m_rc_viewport.top - m_scroll_y;

    for (int s = 0; s < 3; s++)
    {
        CRect rc_sec = m_rc_section_hdr[s];
        rc_sec.OffsetRect(0, y_off);
        CString sec_title = CCommon::LoadText(SEC_KEYS[s]);
        if (sec_title.IsEmpty())
            sec_title = SEC_FALLBACK[s];
        dc.SelectObject(&m_section_font);
        dc.SetTextColor(theme.section_header);
        dc.DrawTextW(sec_title, &rc_sec, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        CRect rc_card = m_rc_cards[s];
        rc_card.OffsetRect(0, y_off);
        Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), rc_card, radius, theme.card_bg, 255, theme.card_border, 255, border_w);

        bool first_in_card = true;
        for (size_t i = 0; i < m_rows.size(); i++)
        {
            const InfoRow& r = m_rows[i];
            if (!r.visible || r.section != s)
                continue;

            CRect rr = r.rect;
            rr.OffsetRect(0, y_off);

            if (!first_in_card)
            {
                CRect rc_div(rc_card.left + card_pad_x, rr.top, rc_card.right - card_pad_x, rr.top + 1);
                dc.FillSolidRect(&rc_div, theme.divider);
            }
            first_in_card = false;

            const bool is_sel = (static_cast<int>(i) == m_selected_row);
            const bool is_hov = (static_cast<int>(i) == m_hover_row);
            if (is_sel || is_hov)
            {
                CRect rc_hi = rr;
                rc_hi.DeflateRect(Scale(2), Scale(1));
                Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), rc_hi, Scale(5),
                    is_sel ? theme.row_selected : theme.row_hover, 255,
                    (is_sel && ::GetFocus() == m_hWnd) ? theme.focus_ring : 0,
                    (is_sel && ::GetFocus() == m_hWnd) ? 180 : 0, border_w);
            }

            const COLORREF row_fg_primary = (theme.high_contrast && (is_sel || is_hov)) ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : theme.text_primary;
            const COLORREF row_fg_secondary = (theme.high_contrast && (is_sel || is_hov)) ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : theme.text_secondary;
            const COLORREF row_fg_link = (theme.high_contrast && (is_sel || is_hov)) ? ::GetSysColor(COLOR_HIGHLIGHTTEXT) : theme.link;

            // Label (left) & Value (right) using per-row natural label width matching LayoutDialog
            dc.SelectObject(&m_body_font);
            dc.SetTextColor(row_fg_secondary);
            const int lbl_x = rc_card.left + card_pad_x;
            CRect rc_lbl_single(0, 0, 0, 0);
            dc.DrawTextW(r.label, &rc_lbl_single, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            const int label_col_w = (std::min)(inner_w * 46 / 100, (std::max)(Scale(96), static_cast<int>(rc_lbl_single.Width()) + Scale(4)));
            const int value_col_w = (std::max)(Scale(110), inner_w - label_col_w - col_gap - copy_gutter);

            CRect rc_lbl_probe(0, 0, label_col_w, 0);
            dc.DrawTextW(r.label, &rc_lbl_probe, DT_CALCRECT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
            const int lbl_top = rr.top + (rr.Height() - rc_lbl_probe.Height()) / 2;
            CRect rc_lbl(lbl_x, lbl_top, lbl_x + label_col_w, lbl_top + rc_lbl_probe.Height() + 2);
            dc.DrawTextW(r.label, &rc_lbl, DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);

            // Value (right, wraps cleanly when wider than value_col_w — never truncated)
            //A link (Fluent hyperlink button): accent text, underlined while hovered; a status: secondary text
            CFont* value_font = &m_value_font;
            if (r.action_hint)
                value_font = (is_hov && m_link_font_hover.GetSafeHandle() != nullptr) ? &m_link_font_hover : &m_body_font;
            else if (r.muted)
                value_font = &m_body_font;
            dc.SelectObject(value_font);
            dc.SetTextColor(r.action_hint ? row_fg_link : (r.muted ? row_fg_secondary : row_fg_primary));
            const int val_x = lbl_x + label_col_w + col_gap;
            CRect rc_val_single(0, 0, 0, 0);
            const bool has_newline = (r.value.Find(_T('\n')) >= 0);
            if (!has_newline)
                dc.DrawTextW(r.value, &rc_val_single, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);

            if (!has_newline && rc_val_single.Width() <= value_col_w)
            {
                CRect rc_val(val_x, rr.top, val_x + value_col_w, rr.bottom);
                dc.DrawTextW(r.value, &rc_val, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                //A link reads as an action: the search glyph before "Look up" (Segoe Fluent Icons / MDL2 E721)
                if (r.action_hint && m_icon_font_sm.GetSafeHandle() != nullptr && CheckitIconFont::HasGlyph(L'\xE721'))
                {
                    CFont* text_font = dc.SelectObject(&m_icon_font_sm);
                    const wchar_t glyph[2]{ L'\xE721', 0 };
                    CRect rc_glyph(0, 0, 0, 0);
                    dc.DrawTextW(glyph, 1, &rc_glyph, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
                    const int glyph_right = rc_val.right - rc_val_single.Width() - Scale(6);
                    CRect rc_draw(glyph_right - rc_glyph.Width(), rr.top, glyph_right, rr.bottom);
                    dc.DrawTextW(glyph, 1, &rc_draw, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                    dc.SelectObject(text_font);
                }
            }
            else
            {
                CRect rc_val_probe(0, 0, value_col_w, 0);
                dc.DrawTextW(r.value, &rc_val_probe, DT_CALCRECT | DT_RIGHT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
                const int val_top = rr.top + (rr.Height() - rc_val_probe.Height()) / 2;
                CRect rc_val(val_x, val_top, val_x + value_col_w, val_top + rc_val_probe.Height() + 2);
                dc.DrawTextW(r.value, &rc_val, DT_RIGHT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
            }

            // Copy icon affordance on hovered / selected row
            if ((is_hov || is_sel) && !r.action_hint && !r.muted && !r.value.IsEmpty()
                && m_icon_font_sm.GetSafeHandle() != nullptr && CheckitIconFont::HasGlyph(L'\xE8C8'))
            {
                dc.SelectObject(&m_icon_font_sm);
                dc.SetTextColor(row_fg_secondary);
                wchar_t cp_ico[2]{ L'\xE8C8', 0 };
                CRect rc_cp(val_x + value_col_w + Scale(4), rr.top, rc_card.right - Scale(6), rr.bottom);
                dc.DrawTextW(cp_ico, 1, &rc_cp, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
    }
    dc.RestoreDC(saved_dc);

    // 3. Footer Bar
    if (m_footer_top_y > 0 && m_footer_top_y < rc_client.bottom)
    {
        CRect rc_footer(rc_client.left, m_footer_top_y, rc_client.right, rc_client.bottom);
        dc.FillSolidRect(&rc_footer, theme.footer_bg);
        CRect rc_sep(rc_client.left, m_footer_top_y, rc_client.right, m_footer_top_y + 1);
        dc.FillSolidRect(&rc_sep, theme.divider);

        if (m_copied_until_tick > ::GetTickCount64() && m_copy_all_btn.GetSafeHwnd() != nullptr)
        {
            CRect rc_btn;
            m_copy_all_btn.GetWindowRect(&rc_btn);
            ScreenToClient(&rc_btn);
            CString copied_txt = CCommon::LoadText(IDS_NET_COPIED);
            if (copied_txt.IsEmpty())
                copied_txt = _T("Copied");
            dc.SelectObject(&m_badge_font);
            CRect c_cp(0, 0, 0, 0);
            dc.DrawTextW(copied_txt, &c_cp, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
            const int ph = Scale(22);
            const int pw = c_cp.Width() + Scale(16);
            const int px = rc_btn.right + Scale(10);
            const int py = m_footer_top_y + (rc_footer.Height() - ph) / 2;
            CRect rp(px, py, px + pw, py + ph);
            Win11DialogDraw::DrawRoundRect(dc.GetSafeHdc(), rp, ph / 2, theme.status_up_bg, 255);
            dc.SetTextColor(theme.status_up_fg);
            dc.DrawTextW(copied_txt, &rp, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    dc.SelectObject(old_font);
}

void CNetworkInfoDlg::OnPaint()
{
    CPaintDC paint_dc(this);
    CRect rc_client;
    GetClientRect(&rc_client);
    if (rc_client.IsRectEmpty())
        return;

    CDC mem_dc;
    mem_dc.CreateCompatibleDC(&paint_dc);
    CBitmap mem_bmp;
    mem_bmp.CreateCompatibleBitmap(&paint_dc, rc_client.Width(), rc_client.Height());
    CBitmap* old_bmp = mem_dc.SelectObject(&mem_bmp);

    PaintDialog(mem_dc, rc_client);
    paint_dc.BitBlt(0, 0, rc_client.Width(), rc_client.Height(), &mem_dc, 0, 0, SRCCOPY);

    mem_dc.SelectObject(old_bmp);
}

LRESULT CNetworkInfoDlg::OnPrintClient(WPARAM wParam, LPARAM)
{
    CDC* pDC = CDC::FromHandle(reinterpret_cast<HDC>(wParam));
    if (pDC != nullptr)
    {
        CRect rc_client;
        GetClientRect(&rc_client);
        PaintDialog(*pDC, rc_client);
    }
    return 0;
}

BOOL CNetworkInfoDlg::OnEraseBkgnd(CDC*)
{
    return TRUE;
}
