// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "lingmo/graphics/style_sheet.h"
#include "ui/image.h"
#include "ui/view.h"

namespace Lingmo::render
{
class StyleContext;
class Widget;
}

namespace Lingmo::ui
{
class Switch;
}

namespace settings
{

// 设置页统一的 CSS 开关尺寸：比 SDK 原生的 38×20 稍大。
inline constexpr double kCssSwitchWidth = 44.0;
inline constexpr double kCssSwitchHeight = 24.0;
inline constexpr double kCssSwitchThumbSize = 20.0;

// lingmo-graphics 安装的 BeerCSS 主题；找不到时返回空串，控件退回引擎默认样式。
const std::string& cssTheme();

// 把 lingmo-graphics 的 CSS Switch 参考控件作为普通视图嵌入设置应用。
// 颜色跟随系统强调色与明暗主题；默认图标关闭为叉号、开启为对号。
class CssSwitch : public Lingmo::ui::View
{
public:
    explicit CssSwitch(std::string css, std::map<std::string, std::string> variables = {});
    ~CssSwitch() override;

    void setChecked(bool checked);
    bool isChecked() const { return m_checked; }

    // 圆形手柄里的矢量图标。只传 name 时开启后保持同一图标；
    // 传 checked_name 时开启后换成另一个图标。
    void setIcon(std::string name, std::string checked_name = {});

    std::function<void(bool)> onToggled;

    Lingmo::ui::SizeF sizeHint() const override { return {kCssSwitchWidth, kCssSwitchHeight}; }
    bool acceptsPointer() const override { return m_fallback == nullptr; }

protected:
    void layout() override;
    void paint(Lingmo::ui::Painter& painter) override;
    void pointerMove(const Lingmo::ui::PointerEvent& event) override;
    void pointerLeave() override;
    void pointerPress(const Lingmo::ui::PointerEvent& event) override;
    void pointerRelease(const Lingmo::ui::PointerEvent& event) override;

private:
    class Ticker;

    // 主题缺失或解析失败时，退回 SDK 原生开关。
    void createFallback();
    void syncTheme();
    void rebuild();
    void render();
    void markDirty();
    void ensureTicking();
    void advanceAnimations(double seconds);

    std::string m_css;
    std::map<std::string, std::string> m_hostVariables;
    std::map<std::string, std::string> m_styleVariables;
    std::string m_icon = "close";
    std::string m_checkedIcon = "check";
    std::optional<Lingmo::render::StyleSheet> m_sheet;
    bool m_dark = false;
    std::uint64_t m_themeGeneration = 0;

    std::unique_ptr<Lingmo::render::StyleContext> m_context;
    std::unique_ptr<Lingmo::render::Widget> m_widget;
    Lingmo::ui::Switch* m_fallback = nullptr;
    std::unique_ptr<Ticker> m_ticker;
    Lingmo::ui::Image m_image;
    Lingmo::ui::SizeF m_renderedSize;
    bool m_dirty = true;
    bool m_hovered = false;
    bool m_pressed = false;
    bool m_checked = false;
};

} // namespace settings
