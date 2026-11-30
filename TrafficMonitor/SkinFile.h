#pragma once
#include "CommonData.h"
#include "TinyXml2Helper.h"
#include "DrawCommon.h"
#include <gdiplus.h>

class CSkinFile
{
public:
    CSkinFile();
    ~CSkinFile();


    //
    /**
     * @brief  从文件载入皮肤信息
     * @param skin_name 皮肤名称
     */
    bool Load(const wstring& skin_name);

    //皮肤信息
    struct SkinInfo
    {
        std::vector<COLORREF> text_color;   //文本颜色
        bool specify_each_item_color{};     //是否指定每个项目的颜色
        wstring skin_author;                //皮肤的作者
        FontInfo font_info;                 //字体信息
        DispStrings display_text;    //每一项的显示文本

        COLORREF TextColor(size_t i) const
        {
            if (i >= 0 && i < text_color.size())
                return text_color[i];
            else if (!text_color.empty())
                return text_color.front();
            else
                return 0;
        }
    };

    //对齐方式
    enum class Alignment
    {
        LEFT,       //左对齐
        RIGHT,      //右对齐
        CENTER,     //居中
        SIDE        //两端对齐
    };

    //皮肤中每一项的布局信息
    struct LayoutItem
    {
        int x{};            //X位置
        int y{};            //Y位置
        int width{};        //宽度
        Alignment align{};  //对齐方式
        bool show{};        //是否显示
        int height{};       //Height of the item; 0 means the skin's text_height (gauges are taller)
        bool custom_draw{}; //The item is drawn by a procedural element (e.g. a <gauge>), not as text
    };

    //Procedural (GDI+) skin elements. They are optional and additive: skins without them are drawn as before.
    //Positions and sizes are already scaled to the current DPI (device pixels).

    //<gauge item="cpu" x y size thickness color track_alpha text_size label_size label/> in <layout_l>/<layout_s>
    struct GaugeInfo
    {
        CommonDisplayItem item;
        float x{};
        float y{};
        float size{};           //diameter of the ring
        float thickness{};      //stroke width of the ring
        bool has_color{};       //false: use the item's text colour
        COLORREF color{};
        BYTE track_alpha{ 51 }; //alpha of the track (the colour at ~20%)
        float text_size{};      //em size of the value text in the ring
        float label_size{};     //em size of the label under the ring (0: no label)
        wstring label;          //label used when the item has no display text
    };

    //<sparkline items="down,up" x y width height colors fill_alpha stroke points floor/> in <layout_l>/<layout_s>
    struct SparklineInfo
    {
        std::vector<DisplayItem> items;     //TDI_DOWN / TDI_UP, the first one is drawn behind
        std::vector<COLORREF> colors;       //optional, one per item; empty: use the items' text colours
        float x{};
        float y{};
        float width{};
        float height{};
        BYTE fill_alpha{ 140 };             //alpha at the top of the area gradient
        float stroke{ 1.0f };               //stroke width
        int points{ 30 };                   //number of samples shown
        unsigned __int64 floor{ 16 * 1024 };    //smallest full-scale value in bytes/s, so idle traffic stays low
    };

    //<card radius background background_alpha border_gradient border_width border_angle shadow shadow_alpha/> at the root
    struct CardInfo
    {
        bool enabled{};
        float radius{};
        COLORREF background{};
        BYTE background_alpha{ 255 };
        std::vector<COLORREF> border_colors;
        BYTE border_alpha{ 255 };
        float border_width{};
        float border_angle{ 135.0f };   //gradient direction in CSS degrees (0: to top, 90: to right, 135: to bottom right)
        float shadow{};             //width of the shadow around the card; the card is inset by it
        BYTE shadow_alpha{ 60 };
    };

    //<text_style value_color unit_color unit_scale label_weight/> at the root
    struct TextStyle
    {
        bool enabled{};
        bool has_value_color{};     //false: values use the item's text colour
        COLORREF value_color{};
        bool has_unit_color{};      //false: units use the value colour
        COLORREF unit_color{};
        float unit_scale{ 1.0f };   //size of the unit relative to the value
        int label_weight{};         //>= 600: labels are semibold (or bold when the font has no semibold face)
    };

    //皮肤布局
    struct Layout
    {
        int width{};        //宽度
        int height{};       //高度
        std::map<CommonDisplayItem, LayoutItem> layout_items; //每一项的布局信息
        std::vector<GaugeInfo> gauges;          //procedural ring gauges
        std::vector<SparklineInfo> sparklines;  //procedural network sparklines
        LayoutItem GetItem(CommonDisplayItem display_item) const
        {
            auto iter = layout_items.find(display_item);
            if (iter != layout_items.end())
                return iter->second;
            return LayoutItem();
        }
    };

    //皮肤布局信息
    struct LayoutInfo
    {
        int text_height{};  //皮肤文本的高度
        bool no_label{};    //是否不显示标签
        Layout layout_l;    //“显示更多信息”时的布局
        Layout layout_s;    //不“显示更多信息”时的布局
    };

    //皮肤预览图信息
    struct PreviewInfo
    {
        struct Pos
        {
            int x{};
            int y{};
        };
        int width{};    //预览图的宽度
        int height{};   //预览图的高度
        Pos l_pos;      //“显示更多信息”时的窗口在预览图中的位置
        Pos s_pos;      //不“显示更多信息”时的窗口在预览图中的位置
    };

    const SkinInfo& GetSkinInfo() const { return m_skin_info; }
    const LayoutInfo& GetLayoutInfo() const { return m_layout_info; }
    const PreviewInfo& GetPreviewInfo() const { return m_preview_info; }

    const CImage& GetBackgroundL() const { return m_background_l; }
    const CImage& GetBackgroundS() const { return m_background_s; }

    //Procedurally drawn skins use the same per-pixel-alpha (layered window) path as PNG skins
    bool IsPNG() const { return m_is_png || IsProcedural(); }
    //The skin uses <card>, <gauge>, <sparkline> or <text_style>: it is drawn with GDI+ into a 32bpp premultiplied bitmap
    bool IsProcedural() const;

    //Adds one network speed sample (bytes/s) to the history shown by <sparkline>. Thread safe; called by the monitor thread.
    static void AddSpeedSample(unsigned __int64 in_speed, unsigned __int64 out_speed);
    //Largest download, upload and total speed (bytes/s) of the last `count` samples (at most 300). Thread safe.
    static void GetSpeedPeaks(size_t count, unsigned __int64& in_peak, unsigned __int64& out_peak, unsigned __int64& total_peak);
    void SetAlpha(int alpha);       //设置主窗口的不透明度，alpha:0~255，仅当使用png背景时有效

    void SetSettingData(const SkinSettingData& setting_data);

    //绘制预览图
    //pDC: 绘图的CDC
    //rect: 绘图区域
    void DrawPreview(CDC* pDC, CRect rect);

    //绘制主界面
    void DrawInfo(CDC* pDC, bool show_more_info);

    //The floating window as DrawInfo draws it (current readings, fully opaque window), into memory instead of the window:
    //premultiplied BGRA pixels, top-down, width x height (the layout's size). Used for the settings app's skin gallery.
    bool RenderWindowImage(bool show_more_info, int& width, int& height, std::vector<uint32_t>& pixels);

    static string GetDisplayItemXmlNodeName(DisplayItem display_item);

    //获取此皮肤上所有显示项目
    void GetSkinDisplayItems(std::set<CommonDisplayItem>& skin_all_items) const;

private:
    bool LoadFromXml(const wstring& file_path);     //从xml文件读取皮肤数据
    void LoadFromIni(const wstring& file_path);     //从ini文件读取皮肤数据（用于兼容旧版皮肤）

    CSkinFile::Layout LayoutFromXmlNode(tinyxml2::XMLElement* ele);

    struct DrawStr
    {
        CString label;
        CString value;
        CString GetStr() const
        {
            return label + value;
        }
    };

    static void DrawSkinText(IDrawCommon& drawer, DrawStr draw_str, CRect rect, COLORREF color, Alignment align);

    //绘制主界面中除背景图外所有显示项目
    void DrawItemsInfo(IDrawCommon& drawer, Layout& layout, CFont& font) const;

    //Procedural drawing (see SkinFile.cpp, "Procedural skins")
    struct ProceduralFonts;
    void DrawInfoProcedural(CDC* pDC, const Layout& layout);
    void DrawPreviewProcedural(CDC* pDC);
    //Draws everything except custom-drawn plugin items into graphics (a 32bpp PARGB surface), with sample values when preview is true
    void RenderProcedural(Gdiplus::Graphics& graphics, const Layout& layout, bool large, bool preview) const;
    void RenderProceduralText(Gdiplus::Graphics& graphics, const ProceduralFonts& fonts, const Gdiplus::RectF& rect, const CString& label,
        const CString& value, bool split_unit, COLORREF item_color, Alignment align) const;
    std::map<CommonDisplayItem, COLORREF> GetItemColors(bool preview) const;
    CString GetItemLabel(const CommonDisplayItem& item, bool preview) const;
    CString GetItemValue(const CommonDisplayItem& item, bool preview) const;

private:
    SkinInfo m_skin_info;
    LayoutInfo m_layout_info;
    PreviewInfo m_preview_info;
    std::map<std::string, std::string> m_plugin_map;  //插件名称与xml节点名称的映射关系。key是xml节点名称，value是插件ID

    CFont m_font;
    CImage m_background_s;
    CImage m_background_l;
    bool m_is_png{};
    Gdiplus::Image* m_background_png_s{};
    Gdiplus::Image* m_background_png_l{};
    int m_alpha{ 255 };     //不透明度，仅当背景为png时有效
    SkinSettingData m_setting_data;
    bool m_is_error{ false };
    CardInfo m_card;            //procedural card (<card>)
    TextStyle m_text_style;     //procedural text style (<text_style>)
};
