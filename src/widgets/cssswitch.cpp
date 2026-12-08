// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgets/cssswitch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>
#include <vector>

#include "lingmo/graphics/canvas.h"
#include "lingmo/graphics/controls.h"
#include "lingmo/graphics/icon.h"
#include "lingmo/graphics/style_context.h"
#include "ui/frame_client.h"
#include "ui/painter.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "ui/window.h"

namespace ui = Lingmo::ui;
namespace rg = Lingmo::render;

using settings::CssSwitch;

namespace
{

std::string readFile(const std::string& path)
{
    std::ifstream file(path);
    if (!file)
        return {};
    std::ostringstream contents;
    contents << file.rdbuf();
    return contents.str();
}

// 控件样式来自 lingmo-graphics 安装的 BeerCSS 主题；环境变量可覆盖，便于开发时指定。
const std::string& loadCssTheme()
{
    static const std::string css = [] {
        std::vector<std::string> candidates;
        if (const char* path = std::getenv("LINGMO_SETTINGS_THEME"))
            candidates.emplace_back(path);
#ifdef LINGMO_SETTINGS_THEME
        candidates.emplace_back(LINGMO_SETTINGS_THEME);
#endif
        candidates.emplace_back("/usr/share/lingmo-graphics/themes/material-you.css");
        candidates.emplace_back("/usr/local/share/lingmo-graphics/themes/material-you.css");
        for (const std::string& path : candidates) {
            std::string contents = readFile(path);
            if (!contents.empty())
                return contents;
        }
        std::fprintf(stderr, "lingmo-settings: material-you.css not found; CSS controls use engine defaults\n");
        return std::string{};
    }();
    return css;
}

ui::Color mix(ui::Color a, ui::Color b, double t)
{
    const auto channel = [t](std::uint8_t from, std::uint8_t to) {
        return std::uint8_t(std::lround(double(from) + (double(to) - from) * t));
    };
    return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), 255};
}

double linearChannel(std::uint8_t value)
{
    const double channel = double(value) / 255.0;
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

double luminance(ui::Color color)
{
    return 0.2126 * linearChannel(color.r) + 0.7152 * linearChannel(color.g) + 0.0722 * linearChannel(color.b);
}

// 主题里没有 Switch 规则时，参考控件只能画出引擎的裸样式，不如用 SDK 原生开关。
bool hasSwitchRule(const rg::StyleSheet& sheet)
{
    for (const rg::Rule& rule : sheet.rules()) {
        for (const rg::Selector& selector : rule.selectors) {
            if (selector.type() == "Switch")
                return true;
        }
    }
    return false;
}

// 让强调色上的文字保持可读；系统给出的颜色对比不足时退回黑或白。
ui::Color onColor(ui::Color background, ui::Color preferred)
{
    const double contrast = std::abs(luminance(background) - luminance(preferred));
    if (contrast >= 0.35)
        return preferred;
    return luminance(background) > 0.45 ? ui::Color::rgb(0x1B1B1F) : ui::Color::rgb(0xFFFFFF);
}

std::string hex(ui::Color color)
{
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", color.r, color.g, color.b);
    return buffer;
}

// 把桌面的强调色映射成主题的主色，替代 material-you.css 里固定的紫色。
std::map<std::string, std::string> accentVariables(const ui::Theme& theme, bool dark)
{
    const ui::Color accent = theme.highlight;
    const ui::Color primary = dark ? mix(accent, ui::Color::rgb(0xFFFFFF), 0.55) : accent;
    const ui::Color onPrimary =
            dark ? mix(accent, ui::Color::rgb(0x000000), 0.72) : onColor(primary, theme.highlightedText);
    return {
            {"--primary", hex(primary)},
            {"--on-primary", hex(onPrimary)},
    };
}

} // namespace

namespace settings
{

const std::string& cssTheme()
{
    return loadCssTheme();
}

} // namespace settings

// CSS 过渡动画期间逐帧推进。
class CssSwitch::Ticker : public ui::FrameClient
{
public:
    Ticker(ui::Window* window, CssSwitch* view)
        : FrameClient(window)
        , m_view(view)
    {
    }

    void start()
    {
        m_lastFrameNs = 0;
        startTicking();
    }

    void stop()
    {
        stopTicking();
        m_lastFrameNs = 0;
    }

protected:
    void tick(std::uint64_t frameTimeNs) override
    {
        if (m_lastFrameNs == 0)
            m_lastFrameNs = frameTimeNs;
        const double seconds = double(frameTimeNs - m_lastFrameNs) / 1e9;
        m_lastFrameNs = frameTimeNs;
        m_view->advanceAnimations(seconds);
    }

private:
    CssSwitch* m_view = nullptr;
    std::uint64_t m_lastFrameNs = 0;
};

CssSwitch::CssSwitch(std::string css, std::map<std::string, std::string> variables)
    : m_css(std::move(css))
    , m_hostVariables(std::move(variables))
{
    // 尺寸跟随设置页的统一规格；调用方传入的变量优先。
    m_hostVariables.emplace("--switch-track-width", std::to_string(int(kCssSwitchWidth)) + "px");
    m_hostVariables.emplace("--switch-track-height", std::to_string(int(kCssSwitchHeight)) + "px");
    m_hostVariables.emplace("--switch-thumb-size", std::to_string(int(kCssSwitchThumbSize)) + "px");
    setLayoutHints({.stretch = 0, .preferredWidth = kCssSwitchWidth, .preferredHeight = kCssSwitchHeight});

    const rg::ParseResult parsed = rg::StyleSheet::parse(m_css);
    for (const rg::ParseError& error : parsed.errors)
        std::fprintf(stderr, "lingmo-settings: theme:%zu:%zu: %s\n", error.line, error.column, error.message.c_str());
    m_sheet.emplace(parsed.sheet);
    if (!parsed.ok() || !hasSwitchRule(parsed.sheet)) {
        createFallback();
        return;
    }
    syncTheme();
}

CssSwitch::~CssSwitch() = default;

void CssSwitch::createFallback()
{
    static bool reported = false;
    if (!reported) {
        reported = true;
        std::fprintf(stderr, "lingmo-settings: CSS switch theme unavailable; using the SDK switch\n");
    }
    m_fallback = addChild<ui::Switch>();
    m_fallback->setChecked(m_checked);
    m_fallback->onToggled = [this](bool checked) {
        m_checked = checked;
        markDirty();
        if (onToggled)
            onToggled(checked);
    };
}

void CssSwitch::setChecked(bool checked)
{
    if (m_checked == checked)
        return;
    m_checked = checked;
    if (m_fallback)
        m_fallback->setChecked(m_checked);
    else if (m_widget)
        m_widget->setState("checked", m_checked);
    markDirty();
}

void CssSwitch::setIcon(std::string name, std::string checked_name)
{
    if (m_icon == name && m_checkedIcon == checked_name)
        return;
    m_icon = std::move(name);
    m_checkedIcon = std::move(checked_name);
    if (m_widget)
        rebuild();
    markDirty();
}

void CssSwitch::syncTheme()
{
    const ui::Theme& theme = ui::Theme::current();
    const std::uint64_t generation = ui::Theme::generation();
    if (m_context && generation == m_themeGeneration)
        return;
    m_themeGeneration = generation;
    m_dark = theme.darkMode;

    m_styleVariables = accentVariables(theme, m_dark);
    for (const auto& [name, value] : m_hostVariables)
        m_styleVariables[name] = value;
    if (m_context)
        rebuild();
}

void CssSwitch::layout()
{
    if (m_fallback) {
        // SDK 开关自己把 38×20 的指示器居中在这个 44×24 的视图里。
        m_fallback->setGeometry(localRect());
        return;
    }
    const ui::RectF rect = geometry();
    if (!m_widget || std::abs(m_renderedSize.width - rect.width) > 0.5 ||
        std::abs(m_renderedSize.height - rect.height) > 0.5)
        rebuild();
}

void CssSwitch::paint(ui::Painter& painter)
{
    if (m_fallback)
        return;
    syncTheme();
    if (!m_widget)
        rebuild();
    if (m_dirty)
        render();
    if (!m_image.isNull())
        painter.drawImage(m_image, localRect());
    ensureTicking();
}

void CssSwitch::pointerMove(const ui::PointerEvent& event)
{
    const bool hovered = localRect().contains(event.position);
    if (hovered == m_hovered)
        return;
    m_hovered = hovered;
    if (m_widget)
        m_widget->setState("hover", m_hovered);
    markDirty();
}

void CssSwitch::pointerLeave()
{
    if (m_hovered) {
        m_hovered = false;
        if (m_widget)
            m_widget->setState("hover", false);
        markDirty();
    }
    if (m_pressed) {
        m_pressed = false;
        if (m_widget)
            m_widget->setState("active", false);
        markDirty();
    }
}

void CssSwitch::pointerPress(const ui::PointerEvent& event)
{
    if (event.button != ui::MouseButton::Left || !localRect().contains(event.position))
        return;
    m_pressed = true;
    if (m_widget)
        m_widget->setState("active", true);
    markDirty();
}

void CssSwitch::pointerRelease(const ui::PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    if (m_widget)
        m_widget->setState("active", false);

    if (localRect().contains(event.position)) {
        m_checked = !m_checked;
        if (m_widget)
            m_widget->setState("checked", m_checked);
        if (onToggled)
            onToggled(m_checked);
    }
    markDirty();
}

void CssSwitch::rebuild()
{
    if (m_ticker)
        m_ticker->stop();
    const double width = std::max(16.0, geometry().width);
    const double height = std::max(16.0, geometry().height);
    m_renderedSize = {width, height};

    if (!m_sheet)
        return;

    m_context = std::make_unique<rg::StyleContext>(*m_sheet, m_dark, m_styleVariables);
    auto control = std::make_unique<rg::Switch>();
    if (!m_icon.empty()) {
        control->setIcon(rg::iconFromName(m_icon));
        if (!m_checkedIcon.empty())
            control->setCheckedIcon(rg::iconFromName(m_checkedIcon));
    }
    control->setState("checked", m_checked);
    control->setBounds({0, 0, width, height});
    control->setContext(m_context.get());
    control->setState("hover", m_hovered);
    m_widget = std::move(control);
    m_dirty = true;
}

void CssSwitch::render()
{
    if (!m_widget || !m_context)
        return;

    const int width = std::max(1, int(std::lround(m_renderedSize.width)));
    const int height = std::max(1, int(std::lround(m_renderedSize.height)));
    const double renderScale = window() ? window()->scale() : 1.0;
    rg::Canvas canvas(width, height, renderScale > 1.0 ? 2 : 3, renderScale);
    canvas.clear({0x00, 0x00, 0x00, 0x00});
    m_widget->paint(canvas);

    const rg::Image image = canvas.image();
    m_image = ui::Image(image.width(), image.height());
    std::copy(image.pixels().begin(), image.pixels().end(), m_image.bits());
    m_dirty = false;
}

void CssSwitch::markDirty()
{
    m_dirty = true;
    requestPaint();
}

void CssSwitch::ensureTicking()
{
    if (!m_widget || !m_widget->isAnimating()) {
        if (m_ticker)
            m_ticker->stop();
        return;
    }
    if (!m_ticker) {
        if (!window())
            return;
        m_ticker = std::make_unique<Ticker>(window(), this);
    }
    if (!m_ticker->isTicking())
        m_ticker->start();
}

void CssSwitch::advanceAnimations(double seconds)
{
    if (!m_widget)
        return;
    m_widget->advance(seconds);
    markDirty();
    if (!m_widget->isAnimating() && m_ticker)
        m_ticker->stop();
}
