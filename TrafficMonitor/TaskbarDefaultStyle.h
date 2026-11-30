#pragma once
#include "CommonData.h"

#define TASKBAR_DEFAULT_STYLE_NUM 6
#define TASKBAR_DEFAULT_LIGHT_STYLE_INDEX 3
#define TASKBAR_DEFAULT_LIGHT_STYLE(i) (i == 2 || i == 3 || i == 5)       //定义预设3和预设4为浅色模式的预设 (preset 6, "Vivid" light, too)
#define TASKBAR_VIVID_DARK_STYLE_INDEX 4        //preset 5: "Vivid" colour style for dark taskbars
#define TASKBAR_VIVID_LIGHT_STYLE_INDEX 5       //preset 6: "Vivid" colour style for light taskbars

class CTaskbarDefaultStyle
{
public:
	struct TaskBarStyleData
	{
        std::map<CommonDisplayItem, TaskbarItemColor> text_colors{};
		COLORREF back_color{};
		COLORREF transparent_color{};
		COLORREF status_bar_color{};
		bool specify_each_item_color{};
	};

	CTaskbarDefaultStyle();
	~CTaskbarDefaultStyle();

	void LoadConfig();
	void SaveConfig() const;
    void SetReadOnly() { m_read_only = true; }     // render test: never write the presets back (not even on exit)

	void ApplyDefaultStyle(int index, TaskBarSettingData& data) const;		//应用一个颜色预设
	//static void ApplyDefaultLightStyle(TaskBarSettingData& data);		//应用默认的浅色模式预设
	void ModifyDefaultStyle(int index, TaskBarSettingData& data);     //将当前颜色设置保存到一个预设方案

    static bool IsTaskBarStyleDataValid(const TaskBarStyleData& data);     //判断一个颜色模式是否有效

    // "Vivid" colour style: per-metric label colours (light variant for light taskbars, dark variant for dark ones)
    static COLORREF GetVividMetricColor(const CommonDisplayItem& item, bool light);
    static COLORREF GetVividValueColor(bool light);
    static COLORREF GetVividLabelColor(const CommonDisplayItem& item, bool light);
    static COLORREF GetVividItemValueColor(const CommonDisplayItem& item, bool light);
    static bool MigrateVividColors(std::map<CommonDisplayItem, TaskbarItemColor>& colors);    // old Vivid preset colours -> refined
    static void GetVividStyle(bool light, TaskBarStyleData& data);
    static std::wstring GetVividTextColorString(bool light);   // colour list in the format of LoadTaskbarWndColors
    static CString GetStyleName(int index);                     // name shown in the preset menus

    // Default taskbar font for new configs: "Segoe UI Variable Text" when it is installed and the language uses Segoe UI
    static CString GetDefaultFontName(const CString& language_default_font);

private:
	TaskBarStyleData m_default_style[TASKBAR_DEFAULT_STYLE_NUM];    //预设样式
    bool m_read_only{};

};
