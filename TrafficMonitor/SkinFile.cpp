#include "stdafx.h"
#include "SkinFile.h"
#include "Common.h"
#include "FilePathHelper.h"
#include "TrafficMonitor.h"
#include "SettingsHelper.h"
#include "DrawCommon.h"
#include "DrawCommonEx.h"
#include "SkinManager.h"
#include "DrawCommonHelper.h"
#include <charconv>
#include <deque>
#include <mutex>

namespace
{
    //Background images used instead of background.png / background_l.png at 150% scale and above (VIS-05)
    const wchar_t* BACKGROUND_IMAGE_S_PNG_2X = L"background@2x.png";
    const wchar_t* BACKGROUND_IMAGE_L_PNG_2X = L"background_l@2x.png";

    //Network speed history shown by <sparkline> and read by the Rings speed ring (GetSpeedPeaks): (download, upload) in bytes/s,
    //oldest first. 300 samples are 60 s at the shortest monitor interval (200 ms).
    std::mutex g_speed_history_mutex;
    std::deque<std::pair<unsigned __int64, unsigned __int64>> g_speed_history;
    const size_t SPEED_HISTORY_MAX = 300;
    const size_t SPARKLINE_POINTS_MAX = 120;     //most points a <sparkline> can show

    void GetSpeedHistory(std::vector<std::pair<unsigned __int64, unsigned __int64>>& history, size_t max_count)
    {
        std::lock_guard<std::mutex> lock(g_speed_history_mutex);
        size_t start = (g_speed_history.size() > max_count ? g_speed_history.size() - max_count : 0);
        history.assign(g_speed_history.begin() + start, g_speed_history.end());
    }

    //Scales a length from 96-DPI logical pixels to the current DPI
    float SkinDpi(float value)
    {
        return value * static_cast<float>(theApp.GetDpi()) / 96.0f;
    }

    //Reads a number attribute independently of the C locale; returns default_value when it is missing or invalid
    float SkinAttrFloat(tinyxml2::XMLElement* ele, const char* attr, float default_value)
    {
        std::string str = CTinyXml2Helper::ElementAttribute(ele, attr);
        size_t first = str.find_first_not_of(' ');
        if (first == std::string::npos)
            return default_value;
        float value{};
        auto result = std::from_chars(str.data() + first, str.data() + str.size(), value);
        if (result.ec != std::errc())
            return default_value;
        return value;
    }

    BYTE SkinAttrAlpha(tinyxml2::XMLElement* ele, const char* attr, BYTE default_value)
    {
        float value = SkinAttrFloat(ele, attr, static_cast<float>(default_value));
        if (value < 0.0f)
            value = 0.0f;
        else if (value > 255.0f)
            value = 255.0f;
        return static_cast<BYTE>(value + 0.5f);
    }

    //Parses "#RRGGBB" or a decimal COLORREF (the format of <text_color>)
    bool ParseSkinColor(std::string str, COLORREF& color)
    {
        size_t first = str.find_first_not_of(' ');
        size_t last = str.find_last_not_of(' ');
        if (first == std::string::npos)
            return false;
        str = str.substr(first, last - first + 1);
        if (str[0] == '#')
        {
            if (str.size() != 7)
                return false;
            unsigned int rgb{};
            auto result = std::from_chars(str.data() + 1, str.data() + str.size(), rgb, 16);
            if (result.ec != std::errc() || result.ptr != str.data() + str.size())
                return false;
            color = RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
            return true;
        }
        unsigned long value{};
        auto result = std::from_chars(str.data(), str.data() + str.size(), value);
        if (result.ec != std::errc())
            return false;
        color = static_cast<COLORREF>(value);
        return true;
    }

    //Parses a comma separated colour list; invalid entries are skipped
    std::vector<COLORREF> ParseSkinColorList(const std::string& str)
    {
        std::vector<COLORREF> colors;
        size_t start{};
        while (start <= str.size())
        {
            size_t end = str.find(',', start);
            if (end == std::string::npos)
                end = str.size();
            COLORREF color{};
            if (ParseSkinColor(str.substr(start, end - start), color))
                colors.push_back(color);
            start = end + 1;
        }
        return colors;
    }

    //Finds a built-in display item by its xml node name ("up", "cpu", ...)
    bool DisplayItemFromXmlName(const std::string& name, DisplayItem& display_item)
    {
        for (auto item : AllDisplayItems)
        {
            if (name == CSkinFile::GetDisplayItemXmlNodeName(item))
            {
                display_item = item;
                return true;
            }
        }
        return false;
    }
}


CSkinFile::CSkinFile()
{
}


CSkinFile::~CSkinFile()
{
    SAFE_DELETE(m_background_png_s);
    SAFE_DELETE(m_background_png_l);
}

static CSkinFile::LayoutItem LayoutItemFromXmlNode(tinyxml2::XMLElement* ele)
{
    CSkinFile::LayoutItem layout_item;
    layout_item.x = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele, "x")));
    layout_item.y = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele, "y")));
    layout_item.width = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele, "width")));
    layout_item.align = static_cast<CSkinFile::Alignment>(atoi(CTinyXml2Helper::ElementAttribute(ele, "align")));
    layout_item.show = CTinyXml2Helper::StringToBool(CTinyXml2Helper::ElementAttribute(ele, "show"));
    return layout_item;
}

CSkinFile::Layout CSkinFile::LayoutFromXmlNode(tinyxml2::XMLElement* ele)
{
    CSkinFile::Layout layout;
    layout.width = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele, "width")));
    layout.height = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele, "height")));
    CTinyXml2Helper::IterateChildNode(ele, [&](tinyxml2::XMLElement* ele_layout_item)
        {
            string str_layout_item = CTinyXml2Helper::ElementName(ele_layout_item);
            //Procedural ring gauge
            if (str_layout_item == "gauge")
            {
                CSkinFile::GaugeInfo gauge;
                DisplayItem display_item{};
                if (!DisplayItemFromXmlName(CTinyXml2Helper::ElementAttribute(ele_layout_item, "item"), display_item))
                    return;
                gauge.item = display_item;
                gauge.x = SkinDpi(SkinAttrFloat(ele_layout_item, "x", 0.0f));
                gauge.y = SkinDpi(SkinAttrFloat(ele_layout_item, "y", 0.0f));
                float size = SkinAttrFloat(ele_layout_item, "size", 36.0f);
                gauge.size = SkinDpi(size);
                gauge.thickness = SkinDpi(SkinAttrFloat(ele_layout_item, "thickness", size / 10.0f));
                gauge.has_color = ParseSkinColor(CTinyXml2Helper::ElementAttribute(ele_layout_item, "color"), gauge.color);
                gauge.track_alpha = SkinAttrAlpha(ele_layout_item, "track_alpha", 51);
                gauge.text_size = SkinDpi(SkinAttrFloat(ele_layout_item, "text_size", size * 0.3f));
                gauge.label_size = SkinDpi(SkinAttrFloat(ele_layout_item, "label_size", 0.0f));
                gauge.label = CCommon::StrToUnicode(CTinyXml2Helper::ElementAttribute(ele_layout_item, "label"), true);
                layout.gauges.push_back(gauge);
                //Register the item, so it counts as shown (settings, tooltips, UI Automation, clicks) unless a text element exists
                auto iter = layout.layout_items.find(display_item);
                if (iter == layout.layout_items.end() || !iter->second.show)
                {
                    CSkinFile::LayoutItem layout_item;
                    layout_item.x = static_cast<int>(gauge.x);
                    layout_item.y = static_cast<int>(gauge.y);
                    layout_item.width = static_cast<int>(gauge.size + 0.5f);
                    layout_item.height = static_cast<int>(gauge.size + gauge.label_size * 1.6f + 0.5f);
                    layout_item.show = true;
                    layout_item.custom_draw = true;
                    layout.layout_items[display_item] = layout_item;
                }
                return;
            }
            //Procedural network sparkline
            if (str_layout_item == "sparkline")
            {
                CSkinFile::SparklineInfo sparkline;
                std::string items = CTinyXml2Helper::ElementAttribute(ele_layout_item, "items");
                if (items.empty())
                    items = "down,up";
                size_t start{};
                while (start <= items.size())
                {
                    size_t end = items.find(',', start);
                    if (end == std::string::npos)
                        end = items.size();
                    std::string name = items.substr(start, end - start);
                    name.erase(0, name.find_first_not_of(' '));
                    name.erase(name.find_last_not_of(' ') + 1);
                    DisplayItem display_item{};
                    if (DisplayItemFromXmlName(name, display_item) && (display_item == TDI_UP || display_item == TDI_DOWN))
                        sparkline.items.push_back(display_item);
                    start = end + 1;
                }
                if (sparkline.items.empty())
                    return;
                sparkline.colors = ParseSkinColorList(CTinyXml2Helper::ElementAttribute(ele_layout_item, "colors"));
                sparkline.x = SkinDpi(SkinAttrFloat(ele_layout_item, "x", 0.0f));
                sparkline.y = SkinDpi(SkinAttrFloat(ele_layout_item, "y", 0.0f));
                sparkline.width = SkinDpi(SkinAttrFloat(ele_layout_item, "width", 48.0f));
                sparkline.height = SkinDpi(SkinAttrFloat(ele_layout_item, "height", 20.0f));
                sparkline.fill_alpha = SkinAttrAlpha(ele_layout_item, "fill_alpha", 140);
                sparkline.stroke = SkinDpi(SkinAttrFloat(ele_layout_item, "stroke", 1.0f));
                sparkline.points = static_cast<int>(SkinAttrFloat(ele_layout_item, "points", 30.0f));
                sparkline.points = (std::max)(2, (std::min)(sparkline.points, static_cast<int>(SPARKLINE_POINTS_MAX)));
                float floor_kb = SkinAttrFloat(ele_layout_item, "floor", 16.0f);    //KB/s
                sparkline.floor = static_cast<unsigned __int64>((std::max)(1.0f, floor_kb) * 1024.0f);
                layout.sparklines.push_back(sparkline);
                return;
            }
            for (auto display_item : AllDisplayItems)
            {
                if (str_layout_item == CSkinFile::GetDisplayItemXmlNodeName(display_item))
                {
                    layout.layout_items[display_item] = LayoutItemFromXmlNode(ele_layout_item);
                    break;
                }
            }
            wstring plugin_id = CCommon::StrToUnicode(m_plugin_map[str_layout_item].c_str(), true);
            if (!plugin_id.empty())
            {
                for (const auto& plugin_item : theApp.m_plugins.GetPluginItems())
                {
                    if (plugin_id == plugin_item->GetItemId())
                    {
                        layout.layout_items[plugin_item] = LayoutItemFromXmlNode(ele_layout_item);
                        break;
                    }
                }
            }
        });
    return layout;
}

void CSkinFile::DrawSkinText(IDrawCommon& drawer, DrawStr draw_str, CRect rect, COLORREF color, Alignment align)
{
    int text_width = drawer.GetTextWidth(draw_str.GetStr());
    //标签和数值两端对齐
    if (align == Alignment::SIDE && text_width < rect.Width())      //只有文本宽度小于矩形的宽度时才使用两端对齐
    {
        //绘制标签
        drawer.DrawWindowText(rect, draw_str.label, color, IDrawCommon::Alignment::LEFT);
        //绘制数值
        drawer.DrawWindowText(rect, draw_str.value, color, IDrawCommon::Alignment::RIGHT);
    }
    else
    {
        IDrawCommon::Alignment text_align = IDrawCommon::Alignment::LEFT;
        if (align == Alignment::RIGHT)
            text_align = IDrawCommon::Alignment::RIGHT;
        else if (align == Alignment::CENTER)
            text_align = IDrawCommon::Alignment::CENTER;
        drawer.DrawWindowText(rect, draw_str.GetStr(), color, text_align);
    }
}

bool CSkinFile::Load(const wstring& skin_name)
{
    std::wstring file_path{ theApp.m_skin_path + skin_name + L"\\skin.xml" };
    if (!CCommon::FileExist(file_path.c_str()))
        file_path = theApp.m_skin_path + skin_name + L"\\skin.ini";
    CFilePathHelper file_path_helper{ file_path };
    wstring ext = file_path_helper.GetFileExtension();
    m_is_error = false;
    if (ext == L"ini")
    {
        LoadFromIni(file_path);
    }
    else
    {
        if (!LoadFromXml(file_path))
        {
            LoadFromIni(std::wstring());
            m_skin_info.text_color = { RGB(255, 255, 255) };
            m_is_error = true;
        }
    }

    CSkinManager::SkinSettingDataFronSkin(m_setting_data, *this);

    if (m_font.m_hObject)
        m_font.DeleteObject();

    //创建字体对象
    if (!m_skin_info.font_info.name.IsEmpty() && m_skin_info.font_info.size > 0)
    {
        m_skin_info.font_info.Create(m_font, theApp.GetDpi());
    }
    else
    {
        FontInfo font_info;
        font_info.name = theApp.m_str_table.GetLanguageInfo().default_font_name.c_str();
        font_info.size = 10;
        font_info.Create(m_font, theApp.GetDpi());
    }

    wstring path_dir = file_path_helper.GetDir();

    //载入png背景图
    m_is_png = true;
    //先尝试加载png格式，失败则加载bmp格式
    //At 150% scale and above, prefer background@2x.png / background_l@2x.png when the skin has them, so the image is
    //scaled down instead of blurred up
    auto loadBackgroundPng = [&](const wchar_t* file_name, const wchar_t* file_name_2x) -> Gdiplus::Image*
    {
        if (theApp.GetDpi() >= 144 && CCommon::FileExist((path_dir + file_name_2x).c_str()))
        {
            Gdiplus::Image* image_2x = new Gdiplus::Image((path_dir + file_name_2x).c_str());
            if (image_2x->GetLastStatus() == Gdiplus::Ok)
                return image_2x;
            delete image_2x;
        }
        return new Gdiplus::Image((path_dir + file_name).c_str());
    };
    SAFE_DELETE(m_background_png_s);
    m_background_png_s = loadBackgroundPng(BACKGROUND_IMAGE_S_PNG, BACKGROUND_IMAGE_S_PNG_2X);
    if (m_background_png_s->GetLastStatus() != Gdiplus::Ok)
    {
        m_is_png = false;
    }
    SAFE_DELETE(m_background_png_l);
    m_background_png_l = loadBackgroundPng(BACKGROUND_IMAGE_L_PNG, BACKGROUND_IMAGE_L_PNG_2X);
    if (m_background_png_l->GetLastStatus() != Gdiplus::Ok)
    {
        m_is_png = false;
    }

    //png背景图加载失败，使用bmp背景图
    if (!m_is_png)
    {
        m_background_s.Destroy();
        m_background_s.Load((path_dir + BACKGROUND_IMAGE_S).c_str());
        m_background_l.Destroy();
        m_background_l.Load((path_dir + BACKGROUND_IMAGE_L).c_str());
    }
    return CCommon::FileExist(file_path.c_str());
}

bool CSkinFile::LoadFromXml(const wstring& file_path)
{
    m_skin_info = SkinInfo();
    m_layout_info = LayoutInfo();
    m_preview_info = PreviewInfo();
    m_card = CardInfo();
    m_text_style = TextStyle();
    std::map<std::string, std::wstring> display_text_map;  //显示项目的文本和xml节点的映射关系。key是xml节点，value是显示文本

    tinyxml2::XMLDocument doc;
    if (CTinyXml2Helper::LoadXmlFile(doc, file_path.c_str()))
    {
        CTinyXml2Helper::IterateChildNode(doc.FirstChildElement(), [&](tinyxml2::XMLElement* child) {
            string ele_name = CTinyXml2Helper::ElementName(child);
            //读取皮肤信息
            if (ele_name == "skin")
            {
                CTinyXml2Helper::IterateChildNode(child, [&](tinyxml2::XMLElement* skin_item) {
                    string skin_item_name = CTinyXml2Helper::ElementName(skin_item);
                    //文本颜色
                    if (skin_item_name == "text_color")
                    {
                        string str_text_color = CTinyXml2Helper::ElementText(skin_item);
                        std::vector<string> split_result;
                        CCommon::StringSplit(str_text_color, L',', split_result);
                        for (const auto& str : split_result)
                        {
                            m_skin_info.text_color.push_back(atoi(str.c_str()));
                        }
                        if (m_skin_info.text_color.size() < theApp.m_plugins.AllDisplayItemsWithPlugins().size())
                        {
                            COLORREF default_color{};
                            if (!m_skin_info.text_color.empty())
                                default_color = m_skin_info.text_color.front();
                            m_skin_info.text_color.resize(theApp.m_plugins.AllDisplayItemsWithPlugins().size(), default_color);
                        }
                    }
                    //指定每个项目的颜色
                    else if (skin_item_name == "specify_each_item_color")
                    {
                        m_skin_info.specify_each_item_color = CTinyXml2Helper::StringToBool(CTinyXml2Helper::ElementText(skin_item));
                    }
                    //皮肤作者
                    else if (skin_item_name == "skin_author")
                    {
                        m_skin_info.skin_author = CCommon::StrToUnicode(CTinyXml2Helper::ElementText(skin_item), true);
                    }
                    //字体
                    else if (skin_item_name == "font")
                    {
                        m_skin_info.font_info.name = CCommon::StrToUnicode(CTinyXml2Helper::ElementAttribute(skin_item, "name"), true).c_str();
                        m_skin_info.font_info.size = atoi(CTinyXml2Helper::ElementAttribute(skin_item, "size"));
                        int font_style = atoi(CTinyXml2Helper::ElementAttribute(skin_item, "style"));
                        m_skin_info.font_info.bold = CCommon::GetNumberBit(font_style, 0);
                        m_skin_info.font_info.italic = CCommon::GetNumberBit(font_style, 1);
                        m_skin_info.font_info.underline = CCommon::GetNumberBit(font_style, 2);
                        m_skin_info.font_info.strike_out = CCommon::GetNumberBit(font_style, 3);
                    }
                    else if (skin_item_name == "display_text")
                    {
                        //这里先保存所有显示文本到display_text_map
                        CTinyXml2Helper::IterateChildNode(skin_item, [&](tinyxml2::XMLElement* display_text_item) {
                            string item_name = CTinyXml2Helper::ElementName(display_text_item);
                            wstring item_text = CCommon::StrToUnicode(CTinyXml2Helper::ElementText(display_text_item), true);
                            display_text_map[item_name] = item_text;
                        });
                    }
                });
            }
            //布局信息
            else if (ele_name == "layout")
            {
                m_layout_info.text_height = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(child, "text_height")));
                m_layout_info.no_label = CTinyXml2Helper::StringToBool(CTinyXml2Helper::ElementAttribute(child, "no_label"));
                CTinyXml2Helper::IterateChildNode(child, [this](tinyxml2::XMLElement* ele_layout) {
                    string str_layout = CTinyXml2Helper::ElementName(ele_layout);
                    if (str_layout == "layout_l")
                        m_layout_info.layout_l = LayoutFromXmlNode(ele_layout);
                    else if (str_layout == "layout_s")
                        m_layout_info.layout_s = LayoutFromXmlNode(ele_layout);
                });
            }
            //预览图
            else if (ele_name == "preview")
            {
                m_preview_info.width = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(child, "width")));
                m_preview_info.height = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(child, "height")));
                CTinyXml2Helper::IterateChildNode(child, [this](tinyxml2::XMLElement* ele_priview_item) {
                    string str_item_name = CTinyXml2Helper::ElementName(ele_priview_item);
                    if (str_item_name == "l")
                    {
                        m_preview_info.l_pos.x = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele_priview_item, "x")));
                        m_preview_info.l_pos.y = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele_priview_item, "y")));
                    }
                    else if (str_item_name == "s")
                    {
                        m_preview_info.s_pos.x = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele_priview_item, "x")));
                        m_preview_info.s_pos.y = theApp.DPI(atoi(CTinyXml2Helper::ElementAttribute(ele_priview_item, "y")));
                    }
                });
            }
            //Procedural card drawn instead of a background image
            else if (ele_name == "card")
            {
                m_card.enabled = true;
                m_card.radius = SkinDpi(SkinAttrFloat(child, "radius", 8.0f));
                if (!ParseSkinColor(CTinyXml2Helper::ElementAttribute(child, "background"), m_card.background))
                    m_card.background = RGB(32, 32, 32);
                m_card.background_alpha = SkinAttrAlpha(child, "background_alpha", 255);
                m_card.border_colors = ParseSkinColorList(CTinyXml2Helper::ElementAttribute(child, "border_gradient"));
                if (m_card.border_colors.empty())
                    m_card.border_colors = ParseSkinColorList(CTinyXml2Helper::ElementAttribute(child, "border_color"));
                m_card.border_alpha = SkinAttrAlpha(child, "border_alpha", 255);
                m_card.border_width = (m_card.border_colors.empty() ? 0.0f : SkinDpi(SkinAttrFloat(child, "border_width", 1.0f)));
                m_card.border_angle = SkinAttrFloat(child, "border_angle", 135.0f);
                m_card.shadow = SkinDpi(SkinAttrFloat(child, "shadow", 0.0f));
                m_card.shadow_alpha = SkinAttrAlpha(child, "shadow_alpha", 60);
            }
            //Procedural text style (label / value / unit)
            else if (ele_name == "text_style")
            {
                m_text_style.enabled = true;
                m_text_style.has_value_color = ParseSkinColor(CTinyXml2Helper::ElementAttribute(child, "value_color"), m_text_style.value_color);
                m_text_style.has_unit_color = ParseSkinColor(CTinyXml2Helper::ElementAttribute(child, "unit_color"), m_text_style.unit_color);
                m_text_style.unit_scale = SkinAttrFloat(child, "unit_scale", 1.0f);
                if (m_text_style.unit_scale < 0.3f || m_text_style.unit_scale > 2.0f)
                    m_text_style.unit_scale = 1.0f;
                m_text_style.label_weight = static_cast<int>(SkinAttrFloat(child, "label_weight", 0.0f));
            }
            //插件名称映射
            else if (ele_name == "plugin_map")
            {
                CTinyXml2Helper::IterateChildNode(child, [this](tinyxml2::XMLElement* plugin_item) {
                    string ele_name = CTinyXml2Helper::ElementName(plugin_item);
                    string ele_text = CTinyXml2Helper::ElementText(plugin_item);
                    m_plugin_map[ele_name] = ele_text;
                });
            }
        });
    }
    else
    {
        //xml解析失败
        return false;
    }

    //载入显示文本
    for (const auto& display_text_item : display_text_map)
    {
        std::string node_name = display_text_item.first;
        std::wstring item_text = display_text_item.second;
        //查找内建显示项目
        for (auto display_item : AllDisplayItems)
        {
            if (node_name == CSkinFile::GetDisplayItemXmlNodeName(display_item))
            {
                m_skin_info.display_text.Get(display_item) = item_text;
                break;
            }
        }
        //查找插件项目
        for (const auto& item : m_plugin_map)
        {
            if (node_name == item.first && !item.second.empty())
            {
                std::wstring plugin_id = CCommon::StrToUnicode(item.second.c_str(), true);
                IPluginItem* plugin_item = theApp.m_plugins.GetItemById(plugin_id);
                if (plugin_item != nullptr)
                    m_skin_info.display_text.Get(plugin_item) = item_text;
            }
        }
    }
    return true;
}

void CSkinFile::LoadFromIni(const wstring& file_path)
{
    m_skin_info = SkinInfo();
    m_layout_info = LayoutInfo();
    m_preview_info = PreviewInfo();
    m_card = CardInfo();
    m_text_style = TextStyle();

    //获取皮肤信息
    CSettingsHelper ini(file_path);
    //获取当前皮肤的文字颜色
    std::map<CommonDisplayItem, COLORREF> text_colors{};
    ini.LoadMainWndColors(_T("skin"), _T("text_color"), { TDI_UP, TDI_DOWN, TDI_CPU, TDI_MEMORY }, text_colors, 0);
    for (const auto& item : text_colors)
    {
        m_skin_info.text_color.push_back(item.second);
    }

    m_skin_info.specify_each_item_color = ini.GetBool(_T("skin"), _T("specify_each_item_color"), false);
    //获取当前皮肤的字体
    FontInfo default_font{};
    default_font.name = theApp.m_str_table.GetLanguageInfo().default_font_name.c_str();
    default_font.size = 10;
    ini.LoadFontData(L"skin", m_skin_info.font_info, default_font);
    //获取皮肤作者
    m_skin_info.skin_author = ini.GetString(_T("skin"), _T("skin_author"), _T("unknow"));
    //获取显示文本
    auto getDisplayTextFromIni = [&](DisplayItem display_item, const wchar_t* key_name) {
        std::wstring str;
        if (ini.GetString(L"skin", key_name, str))
            m_skin_info.display_text.Get(display_item) = str;
    };
    getDisplayTextFromIni(TDI_UP, L"up_string");
    getDisplayTextFromIni(TDI_DOWN, L"down_string");
    getDisplayTextFromIni(TDI_CPU, L"cpu_string");
    getDisplayTextFromIni(TDI_MEMORY, L"memory_string");
    //获取预览区大小
    m_preview_info.width = theApp.DPI(ini.GetInt(_T("layout"), _T("preview_width"), 238));
    m_preview_info.height = theApp.DPI(ini.GetInt(_T("layout"), _T("preview_height"), 105));

    //从ini文件读取皮肤布局，并根据DPI进行缩放
    m_layout_info.text_height = theApp.DPI(ini.GetInt(_T("layout"), _T("text_height"), 20));
    m_layout_info.no_label = ini.GetBool(_T("layout"), _T("no_text"), false);

    m_layout_info.layout_l.width = theApp.DPI(ini.GetInt(_T("layout"), _T("width_l"), 220));
    m_layout_info.layout_l.height = theApp.DPI(ini.GetInt(_T("layout"), _T("height_l"), 43));
    m_layout_info.layout_l.layout_items[TDI_UP].x = theApp.DPI(ini.GetInt(_T("layout"), _T("up_x_l"), 6));
    m_layout_info.layout_l.layout_items[TDI_UP].y = theApp.DPI(ini.GetInt(_T("layout"), _T("up_y_l"), 2));
    m_layout_info.layout_l.layout_items[TDI_UP].width = theApp.DPI(ini.GetInt(_T("layout"), _T("up_width_l"), 108));
    m_layout_info.layout_l.layout_items[TDI_UP].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("up_align_l"), 0));
    m_layout_info.layout_l.layout_items[TDI_DOWN].x = theApp.DPI(ini.GetInt(_T("layout"), _T("down_x_l"), 114));
    m_layout_info.layout_l.layout_items[TDI_DOWN].y = theApp.DPI(ini.GetInt(_T("layout"), _T("down_y_l"), 2));
    m_layout_info.layout_l.layout_items[TDI_DOWN].width = theApp.DPI(ini.GetInt(_T("layout"), _T("down_width_l"), 110));
    m_layout_info.layout_l.layout_items[TDI_DOWN].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("down_align_l"), 0));
    m_layout_info.layout_l.layout_items[TDI_CPU].x = theApp.DPI(ini.GetInt(_T("layout"), _T("cpu_x_l"), 6));
    m_layout_info.layout_l.layout_items[TDI_CPU].y = theApp.DPI(ini.GetInt(_T("layout"), _T("cpu_y_l"), 21));
    m_layout_info.layout_l.layout_items[TDI_CPU].width = theApp.DPI(ini.GetInt(_T("layout"), _T("cpu_width_l"), 108));
    m_layout_info.layout_l.layout_items[TDI_CPU].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("cpu_align_l"), 0));
    m_layout_info.layout_l.layout_items[TDI_MEMORY].x = theApp.DPI(ini.GetInt(_T("layout"), _T("memory_x_l"), 114));
    m_layout_info.layout_l.layout_items[TDI_MEMORY].y = theApp.DPI(ini.GetInt(_T("layout"), _T("memory_y_l"), 21));
    m_layout_info.layout_l.layout_items[TDI_MEMORY].width = theApp.DPI(ini.GetInt(_T("layout"), _T("memory_width_l"), 110));
    m_layout_info.layout_l.layout_items[TDI_MEMORY].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("memory_align_l"), 0));
    m_layout_info.layout_l.layout_items[TDI_UP].show = ini.GetBool(_T("layout"), _T("show_up_l"), true);
    m_layout_info.layout_l.layout_items[TDI_DOWN].show = ini.GetBool(_T("layout"), _T("show_down_l"), true);
    m_layout_info.layout_l.layout_items[TDI_CPU].show = ini.GetBool(_T("layout"), _T("show_cpu_l"), true);
    m_layout_info.layout_l.layout_items[TDI_MEMORY].show = ini.GetBool(_T("layout"), _T("show_memory_l"), true);
    m_preview_info.l_pos.x = theApp.DPI(ini.GetInt(_T("layout"), _T("preview_x_l"), 0));
    m_preview_info.l_pos.y = theApp.DPI(ini.GetInt(_T("layout"), _T("preview_y_l"), 47));

    m_layout_info.layout_s.width = theApp.DPI(ini.GetInt(_T("layout"), _T("width_s"), 220));
    m_layout_info.layout_s.height = theApp.DPI(ini.GetInt(_T("layout"), _T("height_s"), 28));
    m_layout_info.layout_s.layout_items[TDI_UP].x = theApp.DPI(ini.GetInt(_T("layout"), _T("up_x_s"), 6));
    m_layout_info.layout_s.layout_items[TDI_UP].y = theApp.DPI(ini.GetInt(_T("layout"), _T("up_y_s"), 4));
    m_layout_info.layout_s.layout_items[TDI_UP].width = theApp.DPI(ini.GetInt(_T("layout"), _T("up_width_s"), 108));
    m_layout_info.layout_s.layout_items[TDI_UP].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("up_align_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_DOWN].x = theApp.DPI(ini.GetInt(_T("layout"), _T("down_x_s"), 114));
    m_layout_info.layout_s.layout_items[TDI_DOWN].y = theApp.DPI(ini.GetInt(_T("layout"), _T("down_y_s"), 4));
    m_layout_info.layout_s.layout_items[TDI_DOWN].width = theApp.DPI(ini.GetInt(_T("layout"), _T("down_width_s"), 110));
    m_layout_info.layout_s.layout_items[TDI_DOWN].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("down_align_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_CPU].x = theApp.DPI(ini.GetInt(_T("layout"), _T("cpu_x_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_CPU].y = theApp.DPI(ini.GetInt(_T("layout"), _T("cpu_y_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_CPU].width = theApp.DPI(ini.GetInt(_T("layout"), _T("cpu_width_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_CPU].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("cpu_align_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_MEMORY].x = theApp.DPI(ini.GetInt(_T("layout"), _T("memory_x_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_MEMORY].y = theApp.DPI(ini.GetInt(_T("layout"), _T("memory_y_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_MEMORY].width = theApp.DPI(ini.GetInt(_T("layout"), _T("memory_width_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_MEMORY].align = static_cast<Alignment>(ini.GetInt(_T("layout"), _T("memory_align_s"), 0));
    m_layout_info.layout_s.layout_items[TDI_UP].show = ini.GetBool(_T("layout"), _T("show_up_s"), true);
    m_layout_info.layout_s.layout_items[TDI_DOWN].show = ini.GetBool(_T("layout"), _T("show_down_s"), true);
    m_layout_info.layout_s.layout_items[TDI_CPU].show = ini.GetBool(_T("layout"), _T("show_cpu_s"), false);
    m_layout_info.layout_s.layout_items[TDI_MEMORY].show = ini.GetBool(_T("layout"), _T("show_memory_s"), false);
    m_preview_info.s_pos.x = theApp.DPI(ini.GetInt(_T("layout"), _T("preview_x_s"), 0));
    m_preview_info.s_pos.y = theApp.DPI(ini.GetInt(_T("layout"), _T("preview_y_s"), 0));
}


void CSkinFile::SetAlpha(int alpha)
{
    m_alpha = alpha;
}

void CSkinFile::SetSettingData(const SkinSettingData& setting_data)
{
    //如果字体有变化，则重新创建字体
    if (m_setting_data.font != setting_data.font)
    {
        if (m_font.m_hObject)   //如果m_font已经关联了一个字体资源对象，则释放它
            m_font.DeleteObject();
        setting_data.font.Create(m_font, theApp.GetDpi());
    }
    m_setting_data = setting_data;
}

void CSkinFile::DrawPreview(CDC* pDC, CRect rect)
{
    CDrawCommon draw;
    draw.Create(pDC, nullptr);
    //设置字体
    draw.SetFont(&m_font);
    if (m_is_error)
    {
        //显示错误信息
        draw.DrawWindowText(rect, CCommon::LoadText(IDS_SKIN_FILE_ERROR_INFO), RGB(252, 128, 45));
    }
    else if (IsProcedural())
    {
        DrawPreviewProcedural(pDC);
    }
    else
    {
        //绘制背景
        CRect rect_s(CPoint(m_preview_info.s_pos.x, m_preview_info.s_pos.y), CSize(m_layout_info.layout_s.width, m_layout_info.layout_s.height));
        CRect rect_l(CPoint(m_preview_info.l_pos.x, m_preview_info.l_pos.y), CSize(m_layout_info.layout_l.width, m_layout_info.layout_l.height));
        if (IsPNG())    //png背景使用GDI+绘制
        {
            CDrawCommonEx gdiplus_drawer(pDC);
            gdiplus_drawer.DrawImage(m_background_png_s, rect_s.TopLeft(), rect_s.Size(), IDrawCommon::StretchMode::STRETCH);
            gdiplus_drawer.DrawImage(m_background_png_l, rect_l.TopLeft(), rect_l.Size(), IDrawCommon::StretchMode::STRETCH);
        }
        else
        {
            if (m_background_s.IsNull())
                draw.FillRect(rect_s, RGB(230, 230, 230));
            else
                draw.DrawBitmap(m_background_s, rect_s.TopLeft(), rect_s.Size());
            if (m_background_l.IsNull())
                draw.FillRect(rect_l, RGB(230, 230, 230));
            draw.DrawBitmap(m_background_l, rect_l.TopLeft(), rect_l.Size());
        }

        std::set<CommonDisplayItem> all_skin_items;
        GetSkinDisplayItems(all_skin_items);

        //获取每个项目显示的文本
        std::map<DisplayItem, DrawStr> map_str;
        for (auto iter = all_skin_items.begin(); iter != all_skin_items.end(); ++iter)
        {
            if (iter->IsPlugin())
                continue;
            DrawStr draw_str;
            draw_str.value = CommonDisplayItem(iter->ItemType()).GetItemValueSampleText(true);
            if (!m_layout_info.no_label)
            {
                if (m_setting_data.disp_str.IsInvalid())
                    draw_str.label = iter->DefaultString(true).c_str();
                else
                    draw_str.label = m_setting_data.disp_str.GetConst(*iter).c_str();
            }
            map_str[iter->ItemType()] = draw_str;
        }

        //获取文本颜色
        std::map<CommonDisplayItem, COLORREF> text_colors{};
        if (m_setting_data.specify_each_item_color)
        {
            text_colors = m_setting_data.text_colors;
        }
        else if (!m_setting_data.text_colors.empty())
        {
            for (const auto& item : all_skin_items)
            {
                text_colors[item] = m_setting_data.text_colors.begin()->second;
            }
        }

        //绘制预览图文本
        auto drawPreviewText = [&](const Layout& layout, const PreviewInfo::Pos& pos) {
            for (auto iter = map_str.begin(); iter != map_str.end(); ++iter)
            {
                auto layout_iter = layout.layout_items.find(iter->first);
                if (layout_iter == layout.layout_items.end())
                    continue;
                auto layout_item = layout_iter->second;
                if (layout_item.show)
                {
                    CPoint point;
                    point.SetPoint(layout_item.x, layout_item.y);
                    point.Offset(pos.x, pos.y);
                    CRect rect(point, CSize(layout_item.width, m_layout_info.text_height));
                    COLORREF text_color{};
                    text_color = text_colors[iter->first];
                    DrawSkinText(draw, iter->second, rect, text_color, layout_item.align);
                }
            }

            //绘制插件项目
            for (const auto& plugin_item : theApp.m_plugins.GetPluginItems())
            {
                LayoutItem layout_item = layout.GetItem(plugin_item);
                if (layout_item.show)
                {
                    COLORREF cl{};
                    auto iter = text_colors.find(plugin_item);
                    if (iter != text_colors.end())
                        cl = iter->second;
                    else if (!text_colors.empty())
                        cl = text_colors.begin()->second;
                    //矩形区域
                    CPoint point;
                    point.SetPoint(layout_item.x, layout_item.y);
                    point.Offset(pos.x, pos.y);
                    CRect rect(point, CSize(layout_item.width, m_layout_info.text_height));
                    ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(plugin_item);
                    if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
                    {
                        plugin->OnExtenedInfo(ITMPlugin::EI_DRAW_TASKBAR_WND, L"0");
                    }
                    if (plugin_item->IsCustomDraw())
                    {
                        int brightness{ (GetRValue(cl) + GetGValue(cl) + GetBValue(cl)) / 2 };
                        if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
                        {
                            plugin->OnExtenedInfo(ITMPlugin::EI_VALUE_TEXT_COLOR, std::to_wstring(cl).c_str());
                        }
                        draw.GetDC()->SetTextColor(cl);
                        plugin_item->DrawItem(draw.GetDC()->GetSafeHdc(), point.x, point.y, layout_item.width, m_layout_info.text_height, brightness >= 128);
                        if (plugin != nullptr && plugin->GetAPIVersion() >= 8)
                            plugin_item->DrawItemEx(&draw, rect.left, rect.top, rect.Width(), rect.Height(), brightness >= 128);
                    }
                    else
                    {
                        //绘制文本
                        DrawStr draw_str;
                        if (m_skin_info.display_text.IsInvalid())
                            draw_str.label = plugin_item->GetItemLableText();
                        else
                            draw_str.label = m_skin_info.display_text.GetConst(plugin_item).c_str();
                        draw_str.value = plugin_item->GetItemValueSampleText();
                        DrawSkinText(draw, draw_str, rect, cl, layout_item.align);
                    }
                }
            }
        };

        //绘制小预览图文本
        drawPreviewText(m_layout_info.layout_s, m_preview_info.s_pos);
        //绘制大预览图文本
        drawPreviewText(m_layout_info.layout_l, m_preview_info.l_pos);
    }
}

void CSkinFile::DrawInfo(CDC* pDC, bool show_more_info)
{
    //绘制背景图
    Layout& layout{ show_more_info ? m_layout_info.layout_l : m_layout_info.layout_s };

    CRect rect(CPoint(0, 0), CSize(layout.width, layout.height));

    //Procedural skin: drawn with GDI+ straight into a premultiplied 32bpp bitmap (no alpha repair needed)
    if (IsProcedural())
    {
        DrawInfoProcedural(pDC, layout);
    }
    //如果是PNG格式背景，使用UpdateLayeredWindow函数以支持透明背景，显示项目使用GDI+绘制
    else if (IsPNG())
    {
        HDC hdcMemory = CreateCompatibleDC(pDC->GetSafeHdc());
        HBITMAP hBitMap = CreateCompatibleBitmap(pDC->GetSafeHdc(), rect.Width(), rect.Height());
        SelectObject(hdcMemory, hBitMap);

        BLENDFUNCTION bf{};
        bf.BlendOp = AC_SRC_OVER;
        bf.BlendFlags = 0;
        bf.AlphaFormat = 1;
        bf.SourceConstantAlpha = m_alpha; // 窗口透明度最大为255，最小为0

        HWND hWnd = theApp.m_pMainWnd->GetSafeHwnd();
        //绘制背景
        CDrawCommonEx gdiplus_drawer;
        gdiplus_drawer.Create(CDC::FromHandle(hdcMemory));
        Gdiplus::Image* background_image{ show_more_info ? m_background_png_l : m_background_png_s };
        gdiplus_drawer.DrawImage(background_image, CPoint(0, 0), rect.Size(), CDrawCommon::StretchMode::FILL);
        
        //保存完全透明的像素点
        std::set<DrawCommonHelper::Point> alpha_points;
        DrawCommonHelper::GetBitmapAlphaPixel(hBitMap, alpha_points);

        //绘制显示项目
        DrawItemsInfo(gdiplus_drawer, layout, m_font);

        //找出绘制显示项目前不透明，但是绘制后透明的点，并修正其alpha值
        DrawCommonHelper::FixBitmapTextAlpha(hBitMap, m_alpha, alpha_points);

        SIZE sizeWindow = rect.Size();
        POINT ptSrc = { 0,0 };
        ::UpdateLayeredWindow(hWnd, pDC->GetSafeHdc(), nullptr, &sizeWindow, hdcMemory, &ptSrc, 0, &bf, ULW_ALPHA);

        gdiplus_drawer.GetGraphics()->ReleaseHDC(hdcMemory);
        DeleteObject(hBitMap);
        DeleteDC(hdcMemory);
    }
    //bmp格式背景，使用gdi绘制背景和显示项目
    else
    {
        CDrawDoubleBuffer draw_double_buffer(pDC, rect);
        CDrawCommon draw;
        draw.Create(draw_double_buffer.GetMemDC(), nullptr);

        CImage& background_image{ show_more_info ? m_background_l : m_background_s };
        draw.DrawBitmap(background_image, CPoint(0, 0), CSize(layout.width, layout.height));

        DrawItemsInfo(draw, layout, m_font);
    }
}

bool CSkinFile::RenderWindowImage(bool show_more_info, int& width, int& height, std::vector<uint32_t>& pixels)
{
    Layout& layout{ show_more_info ? m_layout_info.layout_l : m_layout_info.layout_s };
    width = layout.width;
    height = layout.height;
    pixels.clear();
    if (width <= 0 || height <= 0 || m_is_error)
        return false;

    //The same surfaces as DrawInfo: a 32bpp bitmap (top-down DIB section, so its bits can be read back)
    HDC hdc_screen = ::GetDC(nullptr);
    BITMAPINFO bitmap_info{};
    bitmap_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap_info.bmiHeader.biWidth = width;
    bitmap_info.bmiHeader.biHeight = -height;
    bitmap_info.bmiHeader.biPlanes = 1;
    bitmap_info.bmiHeader.biBitCount = 32;
    bitmap_info.bmiHeader.biCompression = BI_RGB;
    void* bits{};
    HBITMAP hbitmap = ::CreateDIBSection(hdc_screen, &bitmap_info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (hbitmap == NULL || bits == nullptr)
    {
        if (hbitmap != NULL)
            ::DeleteObject(hbitmap);
        ::ReleaseDC(nullptr, hdc_screen);
        return false;
    }
    HDC hdc_memory = ::CreateCompatibleDC(hdc_screen);
    HGDIOBJ old_bitmap = ::SelectObject(hdc_memory, hbitmap);
    DWORD* dib = static_cast<DWORD*>(bits);
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::fill(dib, dib + count, 0u);

    if (IsProcedural())
    {
        //Custom-drawn plugin items are left out (they draw with GDI into the window only)
        const bool large = (&layout == &m_layout_info.layout_l);
        {
            Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
            Gdiplus::Graphics graphics(&bitmap);
            RenderProcedural(graphics, layout, large, false);
        }
        ::GdiFlush();
    }
    else if (IsPNG())
    {
        {
            CDrawCommonEx gdiplus_drawer;
            gdiplus_drawer.Create(CDC::FromHandle(hdc_memory));
            Gdiplus::Image* background_image{ show_more_info ? m_background_png_l : m_background_png_s };
            gdiplus_drawer.DrawImage(background_image, CPoint(0, 0), CSize(width, height), CDrawCommon::StretchMode::FILL);
            ::GdiFlush();
            std::set<DrawCommonHelper::Point> alpha_points;
            DrawCommonHelper::GetBitmapAlphaPixel(hbitmap, alpha_points);
            DrawItemsInfo(gdiplus_drawer, layout, m_font);
            ::GdiFlush();
            DrawCommonHelper::FixBitmapTextAlpha(hbitmap, 255, alpha_points);
        }
        ::GdiFlush();
    }
    else
    {
        //Bitmap skins are opaque: GDI leaves alpha at 0, so make every pixel opaque afterwards
        {
            CDrawCommon draw;
            draw.Create(CDC::FromHandle(hdc_memory), nullptr);
            CImage& background_image{ show_more_info ? m_background_l : m_background_s };
            if (background_image.IsNull())
                draw.FillRect(CRect(0, 0, width, height), RGB(230, 230, 230));
            else
                draw.DrawBitmap(background_image, CPoint(0, 0), CSize(width, height));
            DrawItemsInfo(draw, layout, m_font);
        }
        ::GdiFlush();
        for (size_t i = 0; i < count; i++)
            dib[i] |= 0xFF000000;
    }

    pixels.assign(dib, dib + count);
    ::SelectObject(hdc_memory, old_bitmap);
    ::DeleteObject(hbitmap);
    ::DeleteDC(hdc_memory);
    ::ReleaseDC(nullptr, hdc_screen);
    return true;
}


void CSkinFile::DrawItemsInfo(IDrawCommon& drawer, Layout& layout, CFont& font) const
{
    //获取每个项目显示的文本和数值文本
    std::map<DisplayItem, DrawStr> map_str;
    for (const auto& display_item : AllDisplayItems)
    {
        if (!m_layout_info.no_label)
            map_str[display_item].label = theApp.m_main_wnd_data.disp_str.GetConst(display_item).c_str();
        map_str[display_item].value = CommonDisplayItem(display_item).GetItemValueText(true);
    }

    //获取文本颜色
    std::map<CommonDisplayItem, COLORREF> text_colors{};
    if (theApp.m_main_wnd_data.specify_each_item_color)
    {
        text_colors = theApp.m_main_wnd_data.text_colors;
    }
    else if (!theApp.m_main_wnd_data.text_colors.empty())
    {
        for (const auto& item : theApp.m_plugins.AllDisplayItemsWithPlugins())
        {
            text_colors[item] = theApp.m_main_wnd_data.text_colors.begin()->second;
        }
    }

    //绘制文本
    drawer.SetFont(&font);

    //绘制文本
    int index{};
    for (auto iter = map_str.begin(); iter != map_str.end(); ++iter)
    {
        const auto& layout_item = layout.GetItem(iter->first);
        if (layout_item.show)
        {
            //矩形区域
            CRect rect(CPoint(layout_item.x, layout_item.y), CSize(layout_item.width, m_layout_info.text_height));

            //文本颜色
            COLORREF text_color = text_colors[iter->first];

            //绘制文本
            DrawSkinText(drawer, map_str[iter->first], rect, text_color, layout_item.align);
        }
        index++;
    }

    //绘制插件项目
    for (const auto& plugin_item : theApp.m_plugins.GetPluginItems())
    {
        const auto& layout_item = layout.GetItem(plugin_item);
        if (layout_item.show)
        {
            //插件项目自绘
            COLORREF cl{};
            auto iter = text_colors.find(plugin_item);
            if (iter != text_colors.end())
                cl = iter->second;
            else if (!text_colors.empty())
                cl = text_colors.begin()->second;
            ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(plugin_item);
            if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
            {
                plugin->OnExtenedInfo(ITMPlugin::EI_DRAW_TASKBAR_WND, L"0");
            }
            if (plugin_item->IsCustomDraw())
            {
                int brightness{ (GetRValue(cl) + GetGValue(cl) + GetBValue(cl)) / 2 };
                ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(plugin_item);
                if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
                {
                    plugin->OnExtenedInfo(ITMPlugin::EI_VALUE_TEXT_COLOR, std::to_wstring(cl).c_str());
                }
                drawer.GetDC()->SetTextColor(cl);
                drawer.GetDC()->SetBkMode(TRANSPARENT);
                plugin_item->DrawItem(drawer.GetDC()->GetSafeHdc(), layout_item.x, layout_item.y, layout_item.width, m_layout_info.text_height, brightness >= 128);
                if (plugin != nullptr && plugin->GetAPIVersion() >= 8)
                    plugin_item->DrawItemEx(&drawer, layout_item.x, layout_item.y, layout_item.width, m_layout_info.text_height, brightness >= 128);
            }
            else
            {
                //矩形区域
                CRect rect(CPoint(layout_item.x, layout_item.y), CSize(layout_item.width, m_layout_info.text_height));

                //绘制文本
                DrawStr draw_str;
                draw_str.label = theApp.m_main_wnd_data.disp_str.GetConst(plugin_item).c_str();
                draw_str.value = plugin_item->GetItemValueText();
                DrawSkinText(drawer, draw_str, rect, cl, layout_item.align);
            }
        }
    }
}


string CSkinFile::GetDisplayItemXmlNodeName(DisplayItem display_item)
{
    switch (display_item)
    {
    case TDI_UP:
        return "up";
        break;
    case TDI_DOWN:
        return "down";
        break;
    case TDI_TOTAL_SPEED:
        return "total_speed";
        break;
    case TDI_TODAY_TRAFFIC:
        return "today_traffic";
        break;
    case TDI_CPU:
        return "cpu";
        break;
    case TDI_MEMORY:
        return "memory";
        break;
    case TDI_GPU_USAGE:
        return "gpu";
        break;
    case TDI_CPU_TEMP:
        return "cpu_temperature";
        break;
    case TDI_GPU_TEMP:
        return "gpu_temperature";
        break;
    case TDI_HDD_TEMP:
        return "hdd_temperature";
        break;
    case TDI_MAIN_BOARD_TEMP:
        return "main_board_temperature";
        break;
    case TDI_HDD_USAGE:
        return "hdd";
        break;
    case TDI_CPU_FREQ:
        return "cpu_freq";
        break;
    case TDI_GPU_VRAM:
        return "gpu_vram";
        break;
    default:
        return string();
        break;
    }
}

void CSkinFile::GetSkinDisplayItems(std::set<CommonDisplayItem>& skin_all_items) const
{
    skin_all_items.clear();
    for (const auto& layout_items : GetLayoutInfo().layout_l.layout_items)
        skin_all_items.insert(layout_items.first);
    for (const auto& layout_items : GetLayoutInfo().layout_s.layout_items)
        skin_all_items.insert(layout_items.first);
}


/////////////////////////////////////////////////////////////////////////////////////////////
// Procedural skins
// A skin that uses <card>, <gauge>, <sparkline> or <text_style> is drawn with GDI+ straight into a 32bpp premultiplied
// bitmap (anti-aliased shapes, grayscale anti-aliased text), so its alpha is right without DrawCommonHelper::FixBitmapTextAlpha.

namespace
{
    //Splits "12.3 KB/s" into "12.3 " and "KB/s" (a separating space stays with the number), "45%" into "45" and "%"
    void SplitValueUnit(const CString& value, CString& number, CString& unit)
    {
        const int length = value.GetLength();
        int i = 0;
        while (i < length && (iswdigit(value[i]) || value[i] == L'.' || value[i] == L',' || value[i] == L'-' || value[i] == L'+'))
            i++;
        if (i == 0)
        {
            number = value;
            unit.Empty();
            return;
        }
        while (i < length && value[i] == L' ')
            i++;
        number = value.Left(i);
        unit = value.Mid(i);
    }

    //Ascent and descent of a font in pixels
    void GetFontAscentDescent(const Gdiplus::Font& font, float& ascent, float& descent)
    {
        Gdiplus::FontFamily family;
        font.GetFamily(&family);
        const INT style = font.GetStyle();
        const float em_height = static_cast<float>(family.GetEmHeight(style));
        if (em_height <= 0.0f)
        {
            ascent = font.GetSize() * 0.92f;
            descent = font.GetSize() * 0.24f;
            return;
        }
        ascent = font.GetSize() * family.GetCellAscent(style) / em_height;
        descent = font.GetSize() * family.GetCellDescent(style) / em_height;
    }

    //"CPU: " -> "CPU", for the label under a gauge
    CString TrimGaugeLabel(CString label)
    {
        label.TrimRight(L" :\x00a0\xff1a");
        return label;
    }

    //Fill of a ring gauge (0~1). Usages come from the monitor data; other items (temperatures, preview samples) from the
    //leading number of their text, on a 0~100 scale.
    float GetGaugeFraction(DisplayItem item, const CString& value_text, bool preview)
    {
        int usage = -2;
        if (!preview)
        {
            switch (item)
            {
            case TDI_CPU: usage = theApp.m_cpu_usage; break;
            case TDI_MEMORY: usage = theApp.m_memory_usage; break;
            case TDI_GPU_USAGE: usage = theApp.m_gpu_usage; break;
            case TDI_HDD_USAGE: usage = theApp.m_hdd_usage; break;
            case TDI_GPU_VRAM: usage = theApp.m_gpu_vram_usage; break;
            default: break;
            }
        }
        if (usage == -2)
            usage = (!value_text.IsEmpty() && iswdigit(value_text[0])) ? _wtoi(value_text) : -1;
        if (usage <= 0)
            return 0.0f;
        return static_cast<float>((std::min)(usage, 100)) / 100.0f;
    }

    COLORREF GetColorOfItem(const std::map<CommonDisplayItem, COLORREF>& colors, const CommonDisplayItem& item)
    {
        auto iter = colors.find(item);
        if (iter != colors.end())
            return iter->second;
        if (!colors.empty())
            return colors.begin()->second;
        return RGB(255, 255, 255);
    }
}

//Fonts for one text size: value, unit (value size * unit_scale) and label (semibold when the skin asks for it)
struct CSkinFile::ProceduralFonts
{
    std::unique_ptr<Gdiplus::FontFamily> family;
    std::unique_ptr<Gdiplus::FontFamily> label_family;
    std::unique_ptr<Gdiplus::Font> value;
    std::unique_ptr<Gdiplus::Font> unit;
    std::unique_ptr<Gdiplus::Font> label;
    std::unique_ptr<Gdiplus::StringFormat> format;
    float em{};

    //em_size: size in pixels; 0 uses the size of hfont (the font chosen for the main window)
    ProceduralFonts(HFONT hfont, const TextStyle& text_style, float em_size)
    {
        LOGFONTW log_font{};
        if (hfont == NULL || ::GetObjectW(hfont, sizeof(log_font), &log_font) == 0)
        {
            wcscpy_s(log_font.lfFaceName, L"Segoe UI");
            log_font.lfHeight = -theApp.DPI(12);
        }
        if (em_size <= 0.0f)
            em_size = (log_font.lfHeight < 0 ? static_cast<float>(-log_font.lfHeight) : static_cast<float>(log_font.lfHeight) * 0.8f);  //a positive height is the cell height
        if (em_size < 1.0f)
            em_size = SkinDpi(12.0f);
        em = em_size;

        family = std::make_unique<Gdiplus::FontFamily>(log_font.lfFaceName);
        if (!family->IsAvailable())
            family.reset(Gdiplus::FontFamily::GenericSansSerif()->Clone());
        INT style = Gdiplus::FontStyleRegular;
        if (log_font.lfWeight >= FW_BOLD)
            style |= Gdiplus::FontStyleBold;
        if (log_font.lfItalic)
            style |= Gdiplus::FontStyleItalic;

        value = MakeFont(*family, em, style);
        unit = MakeFont(*family, em * (text_style.enabled ? text_style.unit_scale : 1.0f), style);
        if (text_style.enabled && text_style.label_weight >= 600 && (style & Gdiplus::FontStyleBold) == 0)
        {
            //Fonts like Segoe UI expose their semibold face as a family of its own
            label_family = std::make_unique<Gdiplus::FontFamily>((std::wstring(log_font.lfFaceName) + L" Semibold").c_str());
            if (label_family->IsAvailable())
                label = MakeFont(*label_family, em, style);
            else
                label = MakeFont(*family, em, style | Gdiplus::FontStyleBold);
        }
        else
        {
            label = MakeFont(*family, em, style);
        }

        format.reset(Gdiplus::StringFormat::GenericTypographic()->Clone());
        format->SetFormatFlags(format->GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
    }

    static std::unique_ptr<Gdiplus::Font> MakeFont(const Gdiplus::FontFamily& font_family, float size, INT style)
    {
        auto font = std::make_unique<Gdiplus::Font>(&font_family, size, style, Gdiplus::UnitPixel);
        if (font->GetLastStatus() != Gdiplus::Ok && style != Gdiplus::FontStyleRegular)
            font = std::make_unique<Gdiplus::Font>(&font_family, size, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        return font;
    }
};

bool CSkinFile::IsProcedural() const
{
    return m_card.enabled || m_text_style.enabled
        || !m_layout_info.layout_l.gauges.empty() || !m_layout_info.layout_s.gauges.empty()
        || !m_layout_info.layout_l.sparklines.empty() || !m_layout_info.layout_s.sparklines.empty();
}

void CSkinFile::AddSpeedSample(unsigned __int64 in_speed, unsigned __int64 out_speed)
{
    std::lock_guard<std::mutex> lock(g_speed_history_mutex);
    g_speed_history.emplace_back(in_speed, out_speed);
    while (g_speed_history.size() > SPEED_HISTORY_MAX)
        g_speed_history.pop_front();
}

void CSkinFile::GetSpeedPeaks(size_t count, unsigned __int64& in_peak, unsigned __int64& out_peak, unsigned __int64& total_peak)
{
    in_peak = out_peak = total_peak = 0;
    std::lock_guard<std::mutex> lock(g_speed_history_mutex);
    const size_t start = (g_speed_history.size() > count ? g_speed_history.size() - count : 0);
    for (size_t i = start; i < g_speed_history.size(); i++)
    {
        const auto& sample = g_speed_history[i];
        in_peak = (std::max)(in_peak, sample.first);
        out_peak = (std::max)(out_peak, sample.second);
        total_peak = (std::max)(total_peak, sample.first + sample.second);
    }
}

std::map<CommonDisplayItem, COLORREF> CSkinFile::GetItemColors(bool preview) const
{
    const bool specify_each_item_color = (preview ? m_setting_data.specify_each_item_color : theApp.m_main_wnd_data.specify_each_item_color);
    const auto& text_colors = (preview ? m_setting_data.text_colors : theApp.m_main_wnd_data.text_colors);
    if (specify_each_item_color)
        return text_colors;
    std::map<CommonDisplayItem, COLORREF> colors;
    if (!text_colors.empty())
    {
        for (const auto& item : theApp.m_plugins.AllDisplayItemsWithPlugins())
            colors[item] = text_colors.begin()->second;
    }
    return colors;
}

CString CSkinFile::GetItemLabel(const CommonDisplayItem& item, bool preview) const
{
    if (m_layout_info.no_label)
        return CString();
    if (!preview)
        return theApp.m_main_wnd_data.disp_str.GetConst(item).c_str();
    if (item.IsPlugin())
    {
        if (m_skin_info.display_text.IsInvalid())
            return item.PluginItem()->GetItemLableText();
        return m_skin_info.display_text.GetConst(item).c_str();
    }
    if (m_setting_data.disp_str.IsInvalid())
        return item.DefaultString(true).c_str();
    return m_setting_data.disp_str.GetConst(item).c_str();
}

CString CSkinFile::GetItemValue(const CommonDisplayItem& item, bool preview) const
{
    return preview ? item.GetItemValueSampleText(true) : item.GetItemValueText(true);
}

void CSkinFile::RenderProceduralText(Gdiplus::Graphics& graphics, const ProceduralFonts& fonts, const Gdiplus::RectF& rect, const CString& label,
    const CString& value, bool split_unit, COLORREF item_color, Alignment align) const
{
    CString number{ value };
    CString unit;
    if (split_unit)
        SplitValueUnit(value, number, unit);

    auto measure = [&](const CString& text, const Gdiplus::Font& font) -> float
    {
        if (text.IsEmpty())
            return 0.0f;
        Gdiplus::RectF bounds;
        graphics.MeasureString(text, text.GetLength(), &font, Gdiplus::PointF(0.0f, 0.0f), fonts.format.get(), &bounds);
        return bounds.Width;
    };
    const float label_width = measure(label, *fonts.label);
    const float number_width = measure(number, *fonts.value);
    const float unit_width = measure(unit, *fonts.unit);
    const bool has_value = !number.IsEmpty() || !unit.IsEmpty();
    const float gap = (!label.IsEmpty() && has_value && label.Right(1) != L" ") ? fonts.em * 0.3f : 0.0f;
    const float value_width = number_width + unit_width;
    const float total_width = label_width + gap + value_width;

    //Label and value positions
    float label_x = rect.X;
    if (align == Alignment::RIGHT)
        label_x = rect.GetRight() - total_width;
    else if (align == Alignment::CENTER)
        label_x = rect.X + (rect.Width - total_width) / 2.0f;
    float value_x = label_x + label_width + gap;
    if (align == Alignment::SIDE && total_width < rect.Width)
        value_x = rect.GetRight() - value_width;    //label on the left, value on the right

    //All runs share one baseline, centred vertically for the value font
    float value_ascent{}, value_descent{};
    GetFontAscentDescent(*fonts.value, value_ascent, value_descent);
    const float baseline = rect.Y + (rect.Height - value_ascent - value_descent) / 2.0f + value_ascent;
    auto drawRun = [&](const CString& text, const Gdiplus::Font& font, float x, COLORREF color)
    {
        if (text.IsEmpty())
            return;
        float ascent{}, descent{};
        GetFontAscentDescent(font, ascent, descent);
        Gdiplus::SolidBrush brush(CGdiPlusHelper::COLORREFToGdiplusColor(color));
        graphics.DrawString(text, text.GetLength(), &font, Gdiplus::PointF(x, baseline - ascent), fonts.format.get(), &brush);
    };
    const COLORREF value_color = (m_text_style.has_value_color ? m_text_style.value_color : item_color);
    const COLORREF unit_color = (m_text_style.has_unit_color ? m_text_style.unit_color : value_color);
    drawRun(label, *fonts.label, label_x, item_color);
    drawRun(number, *fonts.value, value_x, value_color);
    drawRun(unit, *fonts.unit, value_x + number_width, unit_color);
}

void CSkinFile::RenderProcedural(Gdiplus::Graphics& graphics, const Layout& layout, bool large, bool preview) const
{
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);

    const Gdiplus::RectF window_rect(0.0f, 0.0f, static_cast<float>(layout.width), static_cast<float>(layout.height));

    //Background: the procedural card, else the skin's background image
    if (m_card.enabled)
    {
        Gdiplus::RectF card_rect = window_rect;
        card_rect.Inflate(-m_card.shadow, -m_card.shadow);
        std::vector<Gdiplus::Color> border_colors;
        for (COLORREF color : m_card.border_colors)
            border_colors.push_back(CGdiPlusHelper::COLORREFToGdiplusColor(color, m_card.border_alpha));
        //border_angle uses the CSS convention (0 = to top, 90 = to right, 135 = to bottom right); GDI+ measures
        //clockwise from the positive x axis, so it is 90 degrees less
        CGdiPlusHelper::DrawCard(graphics, card_rect, m_card.radius, CGdiPlusHelper::COLORREFToGdiplusColor(m_card.background, m_card.background_alpha),
            border_colors, m_card.border_width, m_card.border_angle - 90.0f, m_card.shadow, m_card.shadow_alpha);
    }
    else if (m_is_png)
    {
        Gdiplus::Image* image = (large ? m_background_png_l : m_background_png_s);
        if (image != nullptr && image->GetLastStatus() == Gdiplus::Ok)
            graphics.DrawImage(image, window_rect);
    }
    else
    {
        const CImage& image = (large ? m_background_l : m_background_s);
        if (!image.IsNull())
        {
            Gdiplus::Bitmap bitmap(static_cast<HBITMAP>(image), NULL);
            graphics.DrawImage(&bitmap, window_rect);
        }
    }

    const std::map<CommonDisplayItem, COLORREF> colors = GetItemColors(preview);

    //Network sparklines (behind everything else)
    for (const auto& sparkline : layout.sparklines)
    {
        std::vector<std::pair<unsigned __int64, unsigned __int64>> history;
        if (preview)
        {
            //A calm sample wave for the skin preview
            for (int i = 0; i < sparkline.points; i++)
            {
                const double t = static_cast<double>(i) / (sparkline.points - 1);
                const double down = 0.5 + 0.3 * sin(t * 9.0) + 0.15 * sin(t * 23.0 + 1.0);
                const double up = 0.25 + 0.15 * sin(t * 13.0 + 2.0);
                history.emplace_back(static_cast<unsigned __int64>(sparkline.floor * down), static_cast<unsigned __int64>(sparkline.floor * up));
            }
        }
        else
        {
            GetSpeedHistory(history, static_cast<size_t>(sparkline.points));
        }
        if (history.size() < 2)
            continue;

        //Full scale: the largest visible sample of the series in this sparkline, never below the floor
        unsigned __int64 full_scale = sparkline.floor;
        for (const auto& sample : history)
        {
            for (DisplayItem item : sparkline.items)
                full_scale = (std::max)(full_scale, item == TDI_UP ? sample.second : sample.first);
        }
        //Samples are a fixed distance apart; while the history is short it grows in from the right
        const float step = sparkline.width / static_cast<float>(sparkline.points - 1);
        const float used_width = step * static_cast<float>(history.size() - 1);
        const Gdiplus::RectF rect(sparkline.x + sparkline.width - used_width, sparkline.y, used_width, sparkline.height);
        for (size_t i = 0; i < sparkline.items.size(); i++)
        {
            const DisplayItem item = sparkline.items[i];
            std::vector<float> values;
            values.reserve(history.size());
            for (const auto& sample : history)
                values.push_back(static_cast<float>(static_cast<double>(item == TDI_UP ? sample.second : sample.first) / static_cast<double>(full_scale)));
            const COLORREF color = (i < sparkline.colors.size() ? sparkline.colors[i] : GetColorOfItem(colors, item));
            CGdiPlusHelper::DrawSparkline(graphics, rect, values, CGdiPlusHelper::COLORREFToGdiplusColor(color), sparkline.fill_alpha, sparkline.stroke);
        }
    }

    const HFONT hfont = static_cast<HFONT>(m_font.GetSafeHandle());

    //Ring gauges
    for (const auto& gauge : layout.gauges)
    {
        const COLORREF color = (gauge.has_color ? gauge.color : GetColorOfItem(colors, gauge.item));
        CString value_text = GetItemValue(gauge.item, preview);
        if (!preview && gauge.item.ItemType() == TDI_MEMORY)
            value_text = CCommon::UsageToString(theApp.m_memory_usage, theApp.m_main_wnd_data);    //the ring always shows the usage
        const float fraction = GetGaugeFraction(gauge.item.ItemType(), value_text, preview);
        const Gdiplus::RectF ring_rect(gauge.x, gauge.y, gauge.size, gauge.size);
        CGdiPlusHelper::DrawRingGauge(graphics, ring_rect, gauge.thickness, CGdiPlusHelper::COLORREFToGdiplusColor(color), gauge.track_alpha, fraction);

        //Value in the ring
        ProceduralFonts value_fonts(hfont, m_text_style, gauge.text_size);
        RenderProceduralText(graphics, value_fonts, ring_rect, CString(), value_text, true, color, Alignment::CENTER);

        //Label under the ring: the item's display text, else the gauge's label attribute
        if (gauge.label_size > 0.0f && !m_layout_info.no_label)
        {
            CString label = TrimGaugeLabel(GetItemLabel(gauge.item, preview));
            if (label.IsEmpty())
                label = gauge.label.c_str();
            ProceduralFonts label_fonts(hfont, m_text_style, gauge.label_size);
            const Gdiplus::RectF label_rect(gauge.x - gauge.size / 2.0f, gauge.y + gauge.size, gauge.size * 2.0f, gauge.label_size * 1.6f);
            RenderProceduralText(graphics, label_fonts, label_rect, label, CString(), false, color, Alignment::CENTER);
        }
    }

    //Text items (custom-drawn plugin items are drawn by the caller with GDI)
    ProceduralFonts fonts(hfont, m_text_style, 0.0f);
    for (const auto& layout_item : layout.layout_items)
    {
        const CommonDisplayItem& item = layout_item.first;
        const LayoutItem& item_layout = layout_item.second;
        if (!item_layout.show || item_layout.custom_draw)
            continue;
        if (item.IsPlugin())
        {
            if (item.PluginItem()->IsCustomDraw())
                continue;
            if (!preview)
            {
                ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(item.PluginItem());
                if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
                    plugin->OnExtenedInfo(ITMPlugin::EI_DRAW_TASKBAR_WND, L"0");
            }
        }
        const Gdiplus::RectF rect(static_cast<float>(item_layout.x), static_cast<float>(item_layout.y), static_cast<float>(item_layout.width), static_cast<float>(m_layout_info.text_height));
        RenderProceduralText(graphics, fonts, rect, GetItemLabel(item, preview), GetItemValue(item, preview), !item.IsPlugin(), GetColorOfItem(colors, item), item_layout.align);
    }
}

void CSkinFile::DrawInfoProcedural(CDC* pDC, const Layout& layout)
{
    const int width = layout.width;
    const int height = layout.height;
    if (width <= 0 || height <= 0)
        return;

    //Top-down 32bpp DIB: GDI+ draws straight into its bits as premultiplied ARGB, the format UpdateLayeredWindow expects
    HDC hdc_screen = pDC->GetSafeHdc();
    BITMAPINFO bitmap_info{};
    bitmap_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap_info.bmiHeader.biWidth = width;
    bitmap_info.bmiHeader.biHeight = -height;
    bitmap_info.bmiHeader.biPlanes = 1;
    bitmap_info.bmiHeader.biBitCount = 32;
    bitmap_info.bmiHeader.biCompression = BI_RGB;
    void* bits{};
    HBITMAP hbitmap = CreateDIBSection(hdc_screen, &bitmap_info, DIB_RGB_COLORS, &bits, NULL, 0);
    if (hbitmap == NULL || bits == nullptr)
    {
        if (hbitmap != NULL)
            DeleteObject(hbitmap);
        return;
    }
    HDC hdc_memory = CreateCompatibleDC(hdc_screen);
    HGDIOBJ old_bitmap = SelectObject(hdc_memory, hbitmap);

    const bool large = (&layout == &m_layout_info.layout_l);
    {
        Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
        Gdiplus::Graphics graphics(&bitmap);
        RenderProcedural(graphics, layout, large, false);
    }
    GdiFlush();

    //Custom-drawn plugin items draw with GDI, which leaves the alpha of the pixels it touches at 0:
    //make those pixels opaque, only inside the item's rectangle
    const std::map<CommonDisplayItem, COLORREF> colors = GetItemColors(false);
    DWORD* pixels = static_cast<DWORD*>(bits);
    for (const auto& plugin_item : theApp.m_plugins.GetPluginItems())
    {
        const LayoutItem layout_item = layout.GetItem(plugin_item);
        if (!layout_item.show || !plugin_item->IsCustomDraw())
            continue;
        CRect item_rect(CPoint(layout_item.x, layout_item.y), CSize(layout_item.width, m_layout_info.text_height));
        item_rect.IntersectRect(item_rect, CRect(0, 0, width, height));
        if (item_rect.IsRectEmpty())
            continue;
        std::vector<DWORD> saved_pixels;
        saved_pixels.reserve(static_cast<size_t>(item_rect.Width()) * item_rect.Height());
        for (int y = item_rect.top; y < item_rect.bottom; y++)
            for (int x = item_rect.left; x < item_rect.right; x++)
                saved_pixels.push_back(pixels[y * width + x]);

        const COLORREF cl = GetColorOfItem(colors, plugin_item);
        const int brightness{ (GetRValue(cl) + GetGValue(cl) + GetBValue(cl)) / 2 };
        ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(plugin_item);
        if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
        {
            plugin->OnExtenedInfo(ITMPlugin::EI_DRAW_TASKBAR_WND, L"0");
            plugin->OnExtenedInfo(ITMPlugin::EI_VALUE_TEXT_COLOR, std::to_wstring(cl).c_str());
        }
        HGDIOBJ old_font = SelectObject(hdc_memory, m_font.GetSafeHandle());
        ::SetTextColor(hdc_memory, cl);
        ::SetBkMode(hdc_memory, TRANSPARENT);
        plugin_item->DrawItem(hdc_memory, layout_item.x, layout_item.y, layout_item.width, m_layout_info.text_height, brightness >= 128);
        if (plugin != nullptr && plugin->GetAPIVersion() >= 8)
        {
            CDrawCommonEx drawer(CDC::FromHandle(hdc_memory));
            plugin_item->DrawItemEx(&drawer, layout_item.x, layout_item.y, layout_item.width, m_layout_info.text_height, brightness >= 128);
        }
        SelectObject(hdc_memory, old_font);
        GdiFlush();

        size_t index{};
        for (int y = item_rect.top; y < item_rect.bottom; y++)
        {
            for (int x = item_rect.left; x < item_rect.right; x++)
            {
                DWORD& pixel = pixels[y * width + x];
                if ((pixel >> 24) == 0 && pixel != saved_pixels[index])
                    pixel |= 0xFF000000;
                index++;
            }
        }
    }

    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.AlphaFormat = AC_SRC_ALPHA;
    blend.SourceConstantAlpha = static_cast<BYTE>(m_alpha);
    SIZE window_size{ width, height };
    POINT source_point{ 0, 0 };
    ::UpdateLayeredWindow(theApp.m_pMainWnd->GetSafeHwnd(), hdc_screen, nullptr, &window_size, hdc_memory, &source_point, 0, &blend, ULW_ALPHA);

    SelectObject(hdc_memory, old_bitmap);
    DeleteObject(hbitmap);
    DeleteDC(hdc_memory);
}

void CSkinFile::DrawPreviewProcedural(CDC* pDC)
{
    const std::map<CommonDisplayItem, COLORREF> colors = GetItemColors(true);
    auto drawPreview = [&](const Layout& layout, bool large, const PreviewInfo::Pos& pos)
    {
        if (layout.width <= 0 || layout.height <= 0)
            return;
        //Render with sample values off screen, then blend onto the preview
        Gdiplus::Bitmap bitmap(layout.width, layout.height, PixelFormat32bppPARGB);
        {
            Gdiplus::Graphics graphics(&bitmap);
            graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
            RenderProcedural(graphics, layout, large, true);
        }
        {
            Gdiplus::Graphics dc_graphics(pDC->GetSafeHdc());
            dc_graphics.DrawImage(&bitmap, pos.x, pos.y, layout.width, layout.height);
        }

        //Custom-drawn plugin items, as in the bitmap skin preview
        for (const auto& plugin_item : theApp.m_plugins.GetPluginItems())
        {
            const LayoutItem layout_item = layout.GetItem(plugin_item);
            if (!layout_item.show || !plugin_item->IsCustomDraw())
                continue;
            const COLORREF cl = GetColorOfItem(colors, plugin_item);
            const int brightness{ (GetRValue(cl) + GetGValue(cl) + GetBValue(cl)) / 2 };
            ITMPlugin* plugin = theApp.m_plugins.GetPluginByItem(plugin_item);
            if (plugin != nullptr && plugin->GetAPIVersion() >= 2)
            {
                plugin->OnExtenedInfo(ITMPlugin::EI_DRAW_TASKBAR_WND, L"0");
                plugin->OnExtenedInfo(ITMPlugin::EI_VALUE_TEXT_COLOR, std::to_wstring(cl).c_str());
            }
            CDrawCommon draw;
            draw.Create(pDC, nullptr);
            draw.SetFont(&m_font);
            pDC->SetTextColor(cl);
            pDC->SetBkMode(TRANSPARENT);
            const int x = layout_item.x + pos.x;
            const int y = layout_item.y + pos.y;
            plugin_item->DrawItem(pDC->GetSafeHdc(), x, y, layout_item.width, m_layout_info.text_height, brightness >= 128);
            if (plugin != nullptr && plugin->GetAPIVersion() >= 8)
                plugin_item->DrawItemEx(&draw, x, y, layout_item.width, m_layout_info.text_height, brightness >= 128);
        }
    };
    drawPreview(m_layout_info.layout_s, false, m_preview_info.s_pos);
    drawPreview(m_layout_info.layout_l, true, m_preview_info.l_pos);
}
