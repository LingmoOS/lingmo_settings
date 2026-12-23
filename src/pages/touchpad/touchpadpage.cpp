// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>

#include "base/i18n.h"
#include "pages/input/availability.h"
#include "pages/touchpad/touchpad.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/slider.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowcombobox.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "widgets/sliderrow.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

// libinput's speed runs from -1 to 1; eleven steps put its default in the
// middle.
static constexpr int kPointerSteps = 10;
// Ten steps doubling every third, from a quarter to twice libinput's speed;
// the default half is step 4.
static constexpr int kScrollSteps = 9;
static constexpr int kDefaultScrollStep = 3;
static constexpr double kDefaultScrollSpeed = 0.5;

namespace {

// A realistic touchpad: a glass clickpad set in a thin metallic rim, with a
// soft reflection across the surface and two fingertips resting on it. It
// dims while the pad is disabled.
class TouchpadPreview : public View
{
public:
    void setEnabled(bool enabled)
    {
        if (m_enabled == enabled)
            return;
        m_enabled = enabled;
        requestPaint();
    }

    SizeF sizeHint() const override { return {176, 108}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double w = 140;
        const double h = 92;
        const RectF pad{(bounds.width - w) / 2, (bounds.height - h) / 2, w, h};
        const double radius = 13;
        const Color ink = theme.highlight;

        // Chassis recess, then the thin metal rim around the glass surface.
        painter.drawShadow(pad, radius, 10, Color::rgb(0).withAlpha(theme.darkMode ? 0.48 : 0.16), {0, 3});
        const Color rimTop = theme.darkMode ? Color::rgb(0x555C69) : Color::rgb(0xFFFFFF);
        const Color rimBottom = theme.darkMode ? Color::rgb(0x2A2F38) : Color::rgb(0xC9D0DB);
        painter.fillRoundedRect(pad, radius, LinearGradient::vertical(pad, rimTop, rimBottom), themeCorners());
        const RectF glass = pad.adjusted(1.5, 1.5, -1.5, -1.5);
        painter.fillRoundedRect(glass, radius - 1.5,
                                LinearGradient::vertical(glass,
                                                         theme.darkMode ? Color::rgb(0x262B34) : Color::rgb(0xF2F4F8),
                                                         theme.darkMode ? Color::rgb(0x171B21) : Color::rgb(0xDDE2EA)),
                                themeCorners());

        painter.save();
        painter.clipRoundedRect(glass, radius - 1.5, themeCorners());
        // Glass reflection: a broad diagonal band across the top-left.
        const RectF sheen{glass.x - glass.width * 0.15, glass.y - glass.height * 0.55,
                          glass.width * 0.85, glass.height * 1.25};
        painter.fillRoundedRect(sheen, glass.height * 0.6,
                                LinearGradient::vertical(sheen,
                                                         Color::rgb(0xFFFFFF).withAlpha(theme.darkMode ? 0.07 : 0.55),
                                                         Color::rgb(0xFFFFFF).withAlpha(0.0)),
                                themeCorners());
        // Soft inset shading along the top and bottom edges of the glass.
        painter.fillRoundedRect({glass.x, glass.y, glass.width, 5}, 2,
                                Color::rgb(0).withAlpha(theme.darkMode ? 0.22 : 0.06));
        painter.fillRoundedRect({glass.x, glass.bottom() - 5, glass.width, 5}, 2,
                                Color::rgb(0xFFFFFF).withAlpha(theme.darkMode ? 0.04 : 0.45));

        // Two fingertips resting on the surface.
        const Color finger = m_enabled ? ink : theme.disabledText;
        const double alpha = m_enabled ? (theme.darkMode ? 0.34 : 0.24) : 0.14;
        painter.fillEllipse({pad.x + pad.width * 0.44, pad.y + pad.height * 0.46, 24, 24},
                            finger.withAlpha(alpha * 0.55));
        painter.fillEllipse({pad.x + pad.width * 0.47, pad.y + pad.height * 0.43, 17, 17},
                            finger.withAlpha(alpha));
        painter.fillEllipse({pad.x + pad.width * 0.63, pad.y + pad.height * 0.34, 15, 15},
                            finger.withAlpha(alpha * 0.8));
        painter.restore();

        // A hairline where the click zones meet along the bottom edge.
        painter.drawHorizontalLine(glass.x + 14, glass.bottom() - 1, glass.width - 28,
                                   theme.text.withAlpha(theme.darkMode ? 0.16 : 0.10), painter.borderWidth(1));
        painter.strokeRoundedRect(pad.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.28 : 0.14),
                                  painter.borderWidth(1), themeCorners());
    }

private:
    bool m_enabled = true;
};

class TouchpadPage : public Page
{
public:
    explicit TouchpadPage(SettingsWindow& window)
        : Page(window, tr("Touchpad"))
    {
        buildHero();

        Section* device = content()->addChild<Section>(tr("Device"));
        device->setName("touchpad:device-section");
        m_deviceCard = device->addChild<Card>(Card::Style::List);
        m_deviceCard->setName("touchpad:device");
        m_enabled = m_deviceCard->addChild<SwitchRow>(tr("Enable"));
        m_enabled->setLeading<RowIcon>("touchpad.svg", accent::blue);
        m_enabled->onToggled = [this](bool checked) { m_touchpad.setEnabled(checked); };
        m_disableWithMouse = m_deviceCard->addChild<SwitchRow>(tr("Disable when a mouse is connected"));
        m_disableWithMouse->setLeading<RowIcon>("touchpad.svg", accent::purple);
        m_disableWithMouse->onToggled = [this](bool checked) { m_touchpad.setDisableWithMouse(checked); };
        m_disableWhileTyping = m_deviceCard->addChild<SwitchRow>(tr("Disable while typing"));
        m_disableWhileTyping->setLeading<RowIcon>("touchpad.svg", accent::green);
        m_disableWhileTyping->onToggled = [this](bool checked) { m_touchpad.setDisableWhileTyping(checked); };

        Section* gestures = content()->addChild<Section>(tr("Gestures and scrolling"));
        gestures->setName("touchpad:gestures-section");
        m_gestureCard = gestures->addChild<Card>(Card::Style::List);
        m_gestureCard->setName("touchpad:gestures");
        m_tapToClick = m_gestureCard->addChild<SwitchRow>(tr("Tap to click"));
        m_tapToClick->setLeading<RowIcon>("touchpad.svg", accent::orange);
        m_tapToClick->onToggled = [this](bool checked) { m_touchpad.setTapToClick(checked); };
        m_tapDragging = m_gestureCard->addChild<SwitchRow>(tr("Tap and drag"));
        m_tapDragging->setName("touchpad:tapDragging");
        m_tapDragging->setLeading<RowIcon>("touchpad.svg", accent::orange);
        m_tapDragging->onToggled = [this](bool checked) { m_touchpad.setTapDragging(checked); };
        m_secondaryClick = m_gestureCard->addChild<ListRow>(tr("Secondary click"));
        m_secondaryClick->setName("touchpad:secondaryClick");
        m_secondaryClick->setInteractive(false);
        m_secondaryClick->setLeading<RowIcon>("touchpad.svg", accent::purple);
        m_secondaryClickMethod = m_secondaryClick->addContent<RowComboBox>(
                std::vector<std::string>{tr("Two-finger press"), tr("Bottom-right corner press")});
        m_secondaryClickMethod->onActivated = [this](int index) { m_touchpad.setTwoFingerSecondaryClick(index == 0); };
        m_naturalScroll = m_gestureCard->addChild<SwitchRow>(tr("Natural scrolling"));
        m_naturalScroll->setLeading<RowIcon>("touchpad.svg", accent::green);
        m_naturalScroll->onToggled = [this](bool checked) { m_touchpad.setNaturalScroll(checked); };
        m_pointerSpeed = m_gestureCard->addChild<SliderRow>(tr("Pointer speed"));
        m_pointerSpeed->setLeading<RowIcon>("touchpad.svg", accent::blue);
        m_pointerSpeed->setRange(0, kPointerSteps);
        m_pointerSpeed->setStepSize(1);
        m_pointerSpeed->slider()->setSnapMode(Slider::SnapMode::SnapAlways);
        m_pointerSpeed->onMoved = [this](double value) {
            m_touchpad.setPointerAcceleration(std::round(value) * 2 / kPointerSteps - 1);
        };
        m_scrollSpeed = m_gestureCard->addChild<SliderRow>(tr("Scroll speed"));
        m_scrollSpeed->setLeading<RowIcon>("touchpad.svg", accent::green);
        m_scrollSpeed->setName("touchpad:scrollSpeed");
        m_scrollSpeed->setRange(0, kScrollSteps);
        m_scrollSpeed->setStepSize(1);
        m_scrollSpeed->slider()->setSnapMode(Slider::SnapMode::SnapAlways);
        m_scrollSpeed->onMoved = [this](double value) {
            m_touchpad.setScrollSpeed(kDefaultScrollSpeed * std::pow(2, (std::round(value) - kDefaultScrollStep) / 3));
        };
        gestures->addChild<Footnote>(
                tr("Tap and drag needs Tap to click. Secondary click is only shown on pads that support both click methods."));

        m_changed = m_touchpad.changed().connect([this] { update(); });
        update();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("touchpad:hero");
        m_hero->setTone(accent::blue);

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_preview = row->addChild<TouchpadPreview>();
        m_preview->setName("touchpad:preview");
        m_preview->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Pointer device"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        Label* title = text->addChild<Label>(tr("Touchpad"));
        title->setName("touchpad:hero-title");
        title->setFontSize(metrics::points(15));
        title->setWeight(700);
        title->setLayoutHints({.fillWidth = true});

        m_subtitle = text->addChild<Label>();
        m_subtitle->setName("touchpad:hero-subtitle");
        m_subtitle->setFontSize(metrics::points(9));
        m_subtitle->setColor(ColorId::DisabledText);
        m_subtitle->setElide(Label::Elide::Right);
        m_subtitle->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_stateChip = chips->addChild<HeroChip>();
        m_stateChip->setName("touchpad:chip-state");
        m_tapChip = chips->addChild<HeroChip>();
        m_tapChip->setName("touchpad:chip-tap");
        m_tapChip->setTone(accent::orange);
        m_scrollChip = chips->addChild<HeroChip>();
        m_scrollChip->setName("touchpad:chip-scroll");
        m_scrollChip->setTone(accent::green);
    }

    void update()
    {
        const bool available = m_touchpad.isAvailable();
        const bool enabled = m_touchpad.enabled();
        m_deviceCard->setEnabled(available);
        m_enabled->setChecked(enabled);
        m_disableWithMouse->setEnabled(enabled);
        m_disableWithMouse->setChecked(m_touchpad.disableWithMouse());
        m_disableWhileTyping->setEnabled(enabled);
        m_disableWhileTyping->setChecked(m_touchpad.disableWhileTyping());

        m_gestureCard->setEnabled(available && enabled);
        m_tapToClick->setChecked(m_touchpad.tapToClick());
        // Tap and drag starts with a tap, so it needs tapping on.
        m_tapDragging->setEnabled(m_touchpad.tapToClick());
        m_tapDragging->setChecked(m_touchpad.tapDragging());
        m_secondaryClick->setVisible(m_touchpad.secondaryClickConfigurable());
        m_secondaryClickMethod->setCurrentIndex(m_touchpad.twoFingerSecondaryClick() ? 0 : 1);
        m_naturalScroll->setChecked(m_touchpad.naturalScroll());
        m_pointerSpeed->setValue(std::round((m_touchpad.pointerAcceleration() + 1) * kPointerSteps / 2));
        m_scrollSpeed->setValue(
                std::round(kDefaultScrollStep + 3 * std::log2(m_touchpad.scrollSpeed() / kDefaultScrollSpeed)));

        m_preview->setEnabled(available && enabled);
        m_subtitle->setText(available ? (enabled ? tr("Tap, drag and scroll with two or more fingers")
                                                 : tr("Touchpad is turned off"))
                                      : tr("No touchpad is connected"));
        m_stateChip->setText(enabled ? tr("Enabled") : tr("Disabled"));
        m_stateChip->setTone(enabled ? accent::blue : Theme::current().disabledText.lighter(1.6));
        m_tapChip->setText(m_touchpad.tapToClick() ? tr("Tap to click") : tr("Tap to click off"));
        m_scrollChip->setText(m_touchpad.naturalScroll() ? tr("Natural scrolling") : tr("Natural scrolling off"));
    }

    Touchpad m_touchpad;
    base::Subscription m_changed;
    HeroCard* m_hero = nullptr;
    TouchpadPreview* m_preview = nullptr;
    Label* m_subtitle = nullptr;
    HeroChip* m_stateChip = nullptr;
    HeroChip* m_tapChip = nullptr;
    HeroChip* m_scrollChip = nullptr;
    Card* m_deviceCard;
    SwitchRow* m_enabled;
    SwitchRow* m_disableWithMouse;
    SwitchRow* m_disableWhileTyping;
    Card* m_gestureCard;
    SwitchRow* m_tapToClick;
    SwitchRow* m_tapDragging;
    ListRow* m_secondaryClick;
    RowComboBox* m_secondaryClickMethod;
    SwitchRow* m_naturalScroll;
    SliderRow* m_pointerSpeed;
    SliderRow* m_scrollSpeed;
};

} // namespace

static const PageRegistration registration(
        "touchpad",
        [](SettingsWindow& window) -> std::unique_ptr<Page> { return std::make_unique<TouchpadPage>(window); },
        [](SettingsWindow&, AvailabilityCallback callback) {
            return answerOnce(Touchpad().isAvailable(), std::move(callback));
        });

} // namespace settings
