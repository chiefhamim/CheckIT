#include "stdafx.h"
#include "AdapterCommon.h"
#include <ws2tcpip.h>
#pragma comment (lib, "ws2_32.lib")     //InetNtopW


CAdapterCommon::CAdapterCommon()
{
}


CAdapterCommon::~CAdapterCommon()
{
}

//Convert a SOCKET_ADDRESS (IPv4 or IPv6) to text
static wstring SocketAddressToString(const SOCKET_ADDRESS& address)
{
	if (address.lpSockaddr == nullptr)
		return wstring();
	wchar_t buff[INET6_ADDRSTRLEN]{};
	const void* addr{};
	if (address.lpSockaddr->sa_family == AF_INET)
		addr = &reinterpret_cast<const sockaddr_in*>(address.lpSockaddr)->sin_addr;
	else if (address.lpSockaddr->sa_family == AF_INET6)
		addr = &reinterpret_cast<const sockaddr_in6*>(address.lpSockaddr)->sin6_addr;
	else
		return wstring();
	if (InetNtopW(address.lpSockaddr->sa_family, addr, buff, INET6_ADDRSTRLEN) == nullptr)
		return wstring();
	return buff;
}

static bool IsIpv6LinkLocal(const SOCKET_ADDRESS& address)
{
	if (address.lpSockaddr == nullptr || address.lpSockaddr->sa_family != AF_INET6)
		return false;
	const IN6_ADDR& addr = reinterpret_cast<const sockaddr_in6*>(address.lpSockaddr)->sin6_addr;
	return addr.u.Byte[0] == 0xfe && (addr.u.Byte[1] & 0xc0) == 0x80;
}

//Fill the IP address, subnet mask and default gateway of a connection from IP_ADAPTER_ADDRESSES.
//The IPv4 address is preferred; if the adapter has none, a global IPv6 address (or a link-local one) is shown.
static void FillIpInfo(NetWorkConection& connection, const IP_ADAPTER_ADDRESSES* pAdapter)
{
	const IP_ADAPTER_UNICAST_ADDRESS* ipv4{};
	const IP_ADAPTER_UNICAST_ADDRESS* ipv6{};
	for (auto p = pAdapter->FirstUnicastAddress; p != nullptr; p = p->Next)
	{
		if (p->Address.lpSockaddr == nullptr)
			continue;
		if (p->Address.lpSockaddr->sa_family == AF_INET)
		{
			if (ipv4 == nullptr)
				ipv4 = p;
		}
		else if (p->Address.lpSockaddr->sa_family == AF_INET6)
		{
			if (ipv6 == nullptr || (IsIpv6LinkLocal(ipv6->Address) && !IsIpv6LinkLocal(p->Address)))
				ipv6 = p;
		}
	}

	const IP_ADAPTER_UNICAST_ADDRESS* address = (ipv4 != nullptr ? ipv4 : ipv6);
	if (address != nullptr)
	{
		connection.ip_address = SocketAddressToString(address->Address);
		if (address == ipv4)
		{
			ULONG mask{};
			if (ConvertLengthToIpv4Mask(address->OnLinkPrefixLength, &mask) == NO_ERROR)
			{
				wchar_t buff[INET_ADDRSTRLEN]{};
				IN_ADDR mask_addr{};
				mask_addr.S_un.S_addr = mask;
				if (InetNtopW(AF_INET, &mask_addr, buff, INET_ADDRSTRLEN) != nullptr)
					connection.subnet_mask = buff;
			}
		}
		else
		{
			connection.subnet_mask = L"/" + std::to_wstring(address->OnLinkPrefixLength);
		}
	}

	//Default gateway: prefer one of the same address family as the displayed IP address
	const IP_ADAPTER_GATEWAY_ADDRESS_LH* gateway{};
	for (auto p = pAdapter->FirstGatewayAddress; p != nullptr; p = p->Next)
	{
		if (p->Address.lpSockaddr == nullptr)
			continue;
		if (gateway == nullptr)
			gateway = p;
		if (address != nullptr && p->Address.lpSockaddr->sa_family == address->Address.lpSockaddr->sa_family)
		{
			gateway = p;
			break;
		}
	}
	if (gateway != nullptr)
		connection.default_gateway = SocketAddressToString(gateway->Address);
}

void CAdapterCommon::GetAdapterInfo(vector<NetWorkConection>& adapters)
{
	adapters.clear();
	//GetAdaptersAddresses replaces the deprecated, IPv4-only GetAdaptersInfo. It also gives the LUID of each adapter,
	//which is used to find the adapter's row in MIB_IF_TABLE2.
	const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
	ULONG size = 16 * 1024;
	std::vector<BYTE> buffer;
	ULONG rtn = ERROR_BUFFER_OVERFLOW;
	for (int i = 0; i < 4 && rtn == ERROR_BUFFER_OVERFLOW; i++)
	{
		buffer.resize(size);
		rtn = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &size);
	}

	if (rtn == ERROR_SUCCESS)
	{
		for (auto pAdapter = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buffer.data()); pAdapter != nullptr; pAdapter = pAdapter->Next)
		{
			//The loopback interface and IP tunnel pseudo-interfaces (Teredo, 6to4, ISATAP, IP-HTTPS) were never listed
			//by GetAdaptersInfo, keep them out of the list.
			if (pAdapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || pAdapter->IfType == IF_TYPE_TUNNEL)
				continue;
			NetWorkConection connection;
			if (pAdapter->Description != nullptr)
				connection.description = CCommon::UnicodeToStr(pAdapter->Description);
			connection.luid = pAdapter->Luid;
			FillIpInfo(connection, pAdapter);
			adapters.push_back(connection);
		}
	}

	if (adapters.empty())
	{
		NetWorkConection connection{};
		connection.description = CCommon::UnicodeToStr(CCommon::LoadText(L"<", IDS_NO_CONNECTION, L">"));
		adapters.push_back(connection);
	}
}

void CAdapterCommon::RefreshIpAddress(vector<NetWorkConection>& adapters)
{
	vector<NetWorkConection> adapters_tmp;
	GetAdapterInfo(adapters_tmp);
	for (const auto& adapter_tmp : adapters_tmp)
	{
		for (auto& adapter : adapters)
		{
			bool same_adapter;
			if (adapter.luid.Value != 0 && adapter_tmp.luid.Value != 0)
				same_adapter = (adapter.luid.Value == adapter_tmp.luid.Value);
			else
				same_adapter = (adapter_tmp.description == adapter.description);
			if (same_adapter)
			{
				adapter.ip_address = adapter_tmp.ip_address;
				adapter.subnet_mask = adapter_tmp.subnet_mask;
				adapter.default_gateway = adapter_tmp.default_gateway;
			}
		}
	}
}

void CAdapterCommon::GetIfTableInfo(vector<NetWorkConection>& adapters, const MIB_IF_TABLE2* pIfTable)
{
	//Look up each connection in the interface table
	for (auto& adapter : adapters)
	{
		if (adapter.description.empty())
			continue;
		int index = -1;
		if (adapter.luid.Value != 0)
			index = FindIfRowIndex(pIfTable, adapter.luid);
		//Fall back to an exact description match. There is no fuzzy matching any more: it could silently pick the wrong adapter.
		if (index == -1)
			index = FindConnectionInIfTable(CCommon::StrToUnicode(adapter.description.c_str()), pIfTable);
		adapter.index = index;
		if (index >= 0)
		{
			const MIB_IF_ROW2& row = pIfTable->Table[index];
			adapter.luid = row.InterfaceLuid;
			adapter.in_bytes = row.InOctets;
			adapter.out_bytes = row.OutOctets;
			adapter.description_2 = CCommon::UnicodeToStr(row.Description);
		}
		else
		{
			//No interface row for this adapter: it stays in the list but contributes no traffic
			adapter.luid.Value = 0;
			adapter.in_bytes = 0;
			adapter.out_bytes = 0;
			adapter.description_2 = adapter.description;
		}
	}
}

void CAdapterCommon::GetAllIfTableInfo(vector<NetWorkConection>& adapters, const MIB_IF_TABLE2* pIfTable)
{
	vector<NetWorkConection> adapters_tmp;
	GetAdapterInfo(adapters_tmp);       //Used for the IP addresses
	adapters.clear();
	if (pIfTable == nullptr)
		return;
	for (ULONG i{}; i < pIfTable->NumEntries; i++)
	{
		const MIB_IF_ROW2& row = pIfTable->Table[i];
		NetWorkConection connection;
		connection.description = connection.description_2 = CCommon::UnicodeToStr(row.Description);
		connection.index = static_cast<int>(i);
		connection.luid = row.InterfaceLuid;
		connection.in_bytes = row.InOctets;
		connection.out_bytes = row.OutOctets;
		for (const auto& adapter_tmp : adapters_tmp)
		{
			if (adapter_tmp.luid.Value == row.InterfaceLuid.Value)
			{
				connection.ip_address = adapter_tmp.ip_address;
				connection.subnet_mask = adapter_tmp.subnet_mask;
				connection.default_gateway = adapter_tmp.default_gateway;
				break;
			}
		}
		adapters.push_back(connection);
	}
}

const MIB_IF_ROW2* CAdapterCommon::FindIfRow(const MIB_IF_TABLE2* pIfTable, NET_LUID luid)
{
	int index = FindIfRowIndex(pIfTable, luid);
	if (index < 0)
		return nullptr;
	return &pIfTable->Table[index];
}

bool CAdapterCommon::IsPhysicalInterface(const MIB_IF_ROW2& row)
{
	//Bluetooth PAN (tethering) is a real link of its own, but its adapter is not flagged as hardware
	return (row.InterfaceAndOperStatusFlags.HardwareInterface || row.PhysicalMediumType == NdisPhysicalMediumBluetooth)
		&& !row.InterfaceAndOperStatusFlags.FilterInterface
		&& row.Type != IF_TYPE_SOFTWARE_LOOPBACK
		&& row.Type != IF_TYPE_TUNNEL
		&& row.TunnelType == TUNNEL_TYPE_NONE;
}

int CAdapterCommon::FindConnectionInIfTable(const wstring& description, const MIB_IF_TABLE2* pIfTable)
{
	if (pIfTable == nullptr || description.empty())
		return -1;
	for (ULONG i{}; i < pIfTable->NumEntries; i++)
	{
		const MIB_IF_ROW2& row = pIfTable->Table[i];
		if (row.InterfaceAndOperStatusFlags.FilterInterface)
			continue;
		if (description == row.Description)
			return static_cast<int>(i);
	}
	return -1;
}

int CAdapterCommon::FindIfRowIndex(const MIB_IF_TABLE2* pIfTable, NET_LUID luid)
{
	if (pIfTable == nullptr || luid.Value == 0)
		return -1;
	for (ULONG i{}; i < pIfTable->NumEntries; i++)
	{
		if (pIfTable->Table[i].InterfaceLuid.Value == luid.Value)
			return static_cast<int>(i);
	}
	return -1;
}
