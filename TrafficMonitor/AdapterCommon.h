#pragma once
#include "Common.h"

//保存一个网络连接信息
struct NetWorkConection
{
	int index{ -1 };		//该连接在MIB_IFTABLE中的索引 (row in the last MIB_IF_TABLE2, informational only: rows are looked up by luid; -1 if not found)
	NET_LUID luid{};		// Stable interface identifier (InterfaceLuid); zero if no matching interface row was found
	string description;		//网络描述（获取自GetAdapterInfo）
	string description_2;	//网络描述（获取自GetIfTable）
	ULONG64 in_bytes{};	//初始时已接收字节数
	ULONG64 out_bytes{};	//初始时已发送字节数
	wstring ip_address{ L"-.-.-.-" };	//IP地址
	wstring subnet_mask{ L"-.-.-.-" };	//子网掩码
	wstring default_gateway{ L"-.-.-.-" };	//默认网关
};

class CAdapterCommon
{
public:
	CAdapterCommon();
	~CAdapterCommon();

	//获取网络连接列表，填充网络描述、IP地址、子网掩码、默认网关信息
	static void GetAdapterInfo(vector<NetWorkConection>& adapters);

	//刷新网络连接列表中的IP地址、子网掩码、默认网关信息
	static void RefreshIpAddress(vector<NetWorkConection>& adapters);

	//获取网络列表中每个网络连接的MIB_IFTABLE中的索引、初始时已接收/发送字节数的信息
	// Adapters are matched to interface rows by LUID (exact description match as a fallback). pIfTable may be nullptr.
	static void GetIfTableInfo(vector<NetWorkConection>& adapters, const MIB_IF_TABLE2* pIfTable);

	//直接将MIB_IFTABLE中的所有连接添加到adapters容器中
	static void GetAllIfTableInfo(vector<NetWorkConection>& adapters, const MIB_IF_TABLE2* pIfTable);

	// Find the row of an interface by its LUID. Returns nullptr if the interface is not in the table.
	static const MIB_IF_ROW2* FindIfRow(const MIB_IF_TABLE2* pIfTable, NET_LUID luid);

	// True if the row is a real hardware network interface: not loopback, not a tunnel, not a lightweight
	// filter (WFP/QoS/...) duplicate row and not a virtual adapter (VPN, Hyper-V vEthernet, ...).
	// Only these are summed in "all connections" mode, so that traffic is not counted twice.
	static bool IsPhysicalInterface(const MIB_IF_ROW2& row);

private:
	// Find a non-filter interface row whose description equals the given one. Returns -1 if not found.
	static int FindConnectionInIfTable(const wstring& description, const MIB_IF_TABLE2* pIfTable);

	// Find the row index of an interface by its LUID. Returns -1 if not found.
	static int FindIfRowIndex(const MIB_IF_TABLE2* pIfTable, NET_LUID luid);
};

