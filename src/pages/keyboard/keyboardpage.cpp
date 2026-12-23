// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cmath>
#include <cstdlib>
#include <vector>

#include "base/i18n.h"
#include "base/dbus.h"
#include "ui/button.h"
#include "pages/input/checkrow.h"
#include "pages/keyboard/inputmethod.h"
#include "pages/keyboard/keyboard.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "widgets/sliderrow.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;
using Lingmo::i18n::trc;

namespace settings {

// Slider stops, slowest first, in milliseconds.
static const std::vector<int> kRepeatDelays{1500, 1000, 750, 500, 400, 300, 250, 200, 150};
static const std::vector<int> kRepeatIntervals{500, 250, 100, 67, 50, 40, 33, 25, 20};

static int nearestStop(const std::vector<int>& stops, int value)
{
    size_t best = 0;
    for (size_t i = 1; i < stops.size(); ++i) {
        if (std::abs(stops[i] - value) < std::abs(stops[best] - value))
            best = i;
    }
    return int(best);
}

namespace {

// A wrapped secondary text in a padded card.
class NoteCard : public Card
{
public:
    explicit NoteCard(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setWrap(true);
        m_label->setLayoutHints({.fillWidth = true});
    }

protected:
    void layout() override
    {
        m_label->setColor(Theme::current().disabledText);
        Card::layout();
    }

private:
    Label* m_label;
};

// A compact keyboard drawn from the current shortcut convention: the key
// that works as the shortcut modifier takes the accent.
class KeyboardPreview : public View
{
public:
    void setConvention(const std::string& convention)
    {
        if (m_convention == convention)
            return;
        m_convention = convention;
        requestPaint();
    }

    SizeF sizeHint() const override { return {188, 108}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const RectF deck{bounds.x + 4, bounds.y + 10, bounds.width - 8, bounds.height - 20};
        painter.drawShadow(deck, 10, 8, Color::rgb(0).withAlpha(theme.darkMode ? 0.42 : 0.14), {0, 3});
        painter.fillRoundedRect(deck, 10,
                                LinearGradient::vertical(deck,
                                                         theme.darkMode ? Color::rgb(0x333946) : Color::rgb(0xF3F6FA),
                                                         theme.darkMode ? Color::rgb(0x1C212A) : Color::rgb(0xDDE3EC)),
                                themeCorners());
        painter.strokeRoundedRect(deck.adjusted(0.5, 0.5, -0.5, -0.5), 9.5,
                                  theme.text.withAlpha(theme.darkMode ? 0.24 : 0.12),
                                  painter.borderWidth(1), themeCorners());

        const double padX = 12;
        const double padTop = deck.y + 10;
        const double gap = 3.5;
        const double rowH = 9;
        const double usableW = deck.width - 2 * padX;
        const Color keyFill = theme.darkMode ? Color::rgb(0x4A5160) : Color::rgb(0xFFFFFF);
        const Color keyEdge = theme.text.withAlpha(theme.darkMode ? 0.20 : 0.10);
        // Four key rows: three full rows and a bottom row with a wide space bar.
        for (int row = 0; row < 3; ++row) {
            const int count = 10;
            const double kw = (usableW - (count - 1) * gap) / count;
            for (int i = 0; i < count; ++i) {
                const double x = deck.x + padX + i * (kw + gap);
                const double y = padTop + row * (rowH + gap);
                const bool accent = row == 2 && i == 0 && m_convention == "command";
                painter.fillRoundedRect({x, y, kw, rowH}, 2.5, accent ? theme.highlight : keyFill);
                if (!accent)
                    painter.strokeRoundedRect({x + 0.5, y + 0.5, kw - 1, rowH - 1}, 2, keyEdge,
                                              painter.borderWidth(1));
            }
        }
        const double bottomY = padTop + 3 * (rowH + gap);
        const double kw = (usableW - 6 * gap) / 7;
        // Ctrl, Option, Space, Command and the arrow cluster.
        const bool ctrlAccent = m_convention != "command";
        const double ctrlW = kw * 1.3;
        const double cmdW = kw * 1.3;
        const double spaceW = usableW - 2 * ctrlW - cmdW - 2 * gap;
        double x = deck.x + padX;
        const auto key = [&](double width, bool accent) {
            painter.fillRoundedRect({x, bottomY, width, rowH}, 2.5, accent ? theme.highlight : keyFill);
            if (!accent)
                painter.strokeRoundedRect({x + 0.5, bottomY + 0.5, width - 1, rowH - 1}, 2, keyEdge,
                                          painter.borderWidth(1));
            x += width + gap;
        };
        key(ctrlW, ctrlAccent);
        key(kw * 0.9, false);
        key(spaceW, false);
        key(kw * 0.9, false);
        key(cmdW, !ctrlAccent);
        const double left = x;
        key(kw, false);
        key(std::max(4.0, usableW - (left - deck.x - padX) - kw - gap), false);
    }

private:
    std::string m_convention = "pc";
};

class KeyboardPage : public Page
{
public:
    explicit KeyboardPage(SettingsWindow& window)
        : Page(window, tr("Keyboard"))
    {
        buildHero();

        auto* screenSection = content()->addChild<Section>(tr("Screen keyboard"));
        auto* screenCard = screenSection->addChild<Card>(Card::Style::List);
        auto* screenRow = screenCard->addChild<ListRow>(tr("Type using the mouse or touch screen"));
        screenRow->setInteractive(false);
        screenRow->setLeading<RowIcon>("keyboard.svg", accent::purple);
        m_screenButton = screenRow->addContent<Button>(tr("Show keyboard"));
        m_screenButton->setName("keyboard:screen-keyboard");
        m_screenButton->setEnabled(false);
        m_screenButton->onClicked = [this] {
            auto* bus = base::dbus::Connection::session();
            if (!bus) return;
            base::dbus::Proxy keyboard(bus, "org.lingmo.ScreenKeyboard", "/org/lingmo/ScreenKeyboard", "org.lingmo.ScreenKeyboard");
            m_screenRequest = keyboard.callAsync("show", [this](const base::dbus::Reply& reply) {
                if (reply.isError()) m_screenNote->setText(tr("Screen keyboard is unavailable. Start a Lingmo desktop session."));
            });
        };
        m_screenNote = screenSection->addChild<Footnote>(tr("Super+Ctrl+K toggles the keyboard. Select an input field before typing."));
        if (auto* bus = base::dbus::Connection::session())
            m_screenWatch = bus->watchName("org.lingmo.ScreenKeyboard", [this](const std::string& owner) {
                m_screenButton->setEnabled(!owner.empty());
                m_screenNote->setText(owner.empty() ? tr("Screen keyboard is unavailable. Start a Lingmo desktop session.")
                    : tr("Super+Ctrl+K toggles the keyboard. Select an input field before typing."));
            });

        Section* inputMethods = content()->addChild<Section>(tr("Input method"));
        m_noInputMethods = inputMethods->addChild<NoteCard>(
                tr("Input methods can only be selected in a Lingmo Wayland session."));
        m_inputMethodCard = inputMethods->addChild<Card>(Card::Style::List);
        m_inputMethodCard->setName("keyboard:inputMethods");
        m_notRunning = inputMethods->addChild<Footnote>(tr("The selected input method is not running."));
        m_restartNote = inputMethods->addChild<Footnote>(
                tr("Applications started before the input method may need to be restarted."));
        m_restartNote->setOpacity(0.8);

        m_shortcutKey = content()->addChild<Section>(tr("Shortcut key"));
        Card* conventions = m_shortcutKey->addChild<Card>(Card::Style::List);
        m_pc = conventions->addChild<CheckRow>(trc("key", "Ctrl"));
        m_pc->onClicked = [this] { m_keyboard.setShortcutConvention("pc"); };
        m_command = conventions->addChild<CheckRow>(trc("key", "Command"));
        m_command->onClicked = [this] { m_keyboard.setShortcutConvention("command"); };
        m_conventionNote = m_shortcutKey->addChild<Footnote>();

        Section* navigationSection = content()->addChild<Section>(tr("Layout and shortcuts"));
        Card* navigation = navigationSection->addChild<Card>(Card::Style::List);
        m_layout = navigation->addChild<NavigationItem>(tr("Layout"));
        m_layout->setLeading<RowIcon>("keyboard.svg", accent::blue);
        m_layout->onClicked = [&window] { window.pushPage("keyboardlayout"); };
        NavigationItem* shortcuts = navigation->addChild<NavigationItem>(tr("Keyboard Shortcuts"));
        shortcuts->setLeading<RowIcon>("keyboard.svg", accent::orange);
        shortcuts->onClicked = [&window] { window.pushPage("shortcuts"); };

        m_repeatCard = content()->addChild<Card>(Card::Style::List);
        m_repeatCard->setName("keyboard:repeat");
        m_repeat = m_repeatCard->addChild<SwitchRow>(tr("Key repeat"));
        m_repeat->setLeading<RowIcon>("keyboard.svg", accent::green);
        m_repeat->onToggled = [this](bool checked) { m_keyboard.setRepeatEnabled(checked); };
        m_delay = m_repeatCard->addChild<SliderRow>(tr("Delay until repeat"));
        m_delay->setLeading<RowIcon>("keyboard.svg", accent::green);
        m_delay->setRange(0, double(kRepeatDelays.size() - 1));
        m_delay->setStepSize(1);
        m_delay->onMoved = [this](double value) { m_keyboard.setRepeatDelay(kRepeatDelays[size_t(std::round(value))]); };
        m_rate = m_repeatCard->addChild<SliderRow>(tr("Repeat rate"));
        m_rate->setLeading<RowIcon>("keyboard.svg", accent::green);
        m_rate->setRange(0, double(kRepeatIntervals.size() - 1));
        m_rate->setStepSize(1);
        m_rate->onMoved = [this](double value) {
            m_keyboard.setRepeatInterval(kRepeatIntervals[size_t(std::round(value))]);
        };

        m_inputMethodChanged = m_inputMethod.changed().connect([this] { updateInputMethods(); });
        m_keyboardChanged = m_keyboard.changed().connect([this] { updateKeyboard(); });
        updateInputMethods();
        updateKeyboard();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("keyboard:hero");
        m_hero->setTone(accent::purple);

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_preview = row->addChild<KeyboardPreview>();
        m_preview->setName("keyboard:preview");
        m_preview->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Input device"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        m_heroTitle = text->addChild<Label>();
        m_heroTitle->setName("keyboard:hero-title");
        m_heroTitle->setFontSize(metrics::points(15));
        m_heroTitle->setWeight(700);
        m_heroTitle->setElide(Label::Elide::Right);
        m_heroTitle->setLayoutHints({.fillWidth = true});

        m_heroSubtitle = text->addChild<Label>();
        m_heroSubtitle->setName("keyboard:hero-subtitle");
        m_heroSubtitle->setFontSize(metrics::points(9));
        m_heroSubtitle->setColor(ColorId::DisabledText);
        m_heroSubtitle->setElide(Label::Elide::Right);
        m_heroSubtitle->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_layoutChip = chips->addChild<HeroChip>();
        m_layoutChip->setName("keyboard:chip-layout");
        m_conventionChip = chips->addChild<HeroChip>();
        m_conventionChip->setName("keyboard:chip-convention");
        m_conventionChip->setTone(accent::purple);
        m_repeatChip = chips->addChild<HeroChip>();
        m_repeatChip->setName("keyboard:chip-repeat");
        m_repeatChip->setTone(accent::green);
    }

    void updateInputMethods()
    {
        const bool available = m_inputMethod.isAvailable();
        const std::string current = m_inputMethod.current();
        m_noInputMethods->setVisible(!available);
        m_inputMethodCard->setVisible(available);
        m_notRunning->setVisible(available && !current.empty() && !m_inputMethod.isRunning());
        m_restartNote->setVisible(available);

        std::vector<InputMethod::Method> methods{{"", tr("None"), ""}};
        methods.insert(methods.end(), m_inputMethod.methods().begin(), m_inputMethod.methods().end());
        std::vector<std::string> ids;
        for (const InputMethod::Method& method : methods)
            ids.push_back(method.id);
        if (ids != m_methodIds) {
            while (!m_inputMethodCard->children().empty())
                m_inputMethodCard->takeChild(m_inputMethodCard->children().back().get());
            m_methodRows.clear();
            for (const InputMethod::Method& method : methods) {
                CheckRow* row = m_inputMethodCard->addChild<CheckRow>(method.name);
                row->setIcon(method.icon.empty() ? "input-keyboard" : method.icon);
                row->onClicked = [this, id = method.id] { m_inputMethod.select(id); };
                m_methodRows.push_back(row);
            }
            m_methodIds = ids;
        }
        for (size_t i = 0; i < m_methodRows.size(); ++i)
            m_methodRows[i]->setChecked(m_methodIds[i] == current);
    }

    void updateKeyboard()
    {
        const bool available = m_keyboard.isAvailable();
        const std::string convention = m_keyboard.shortcutConvention();
        m_shortcutKey->setVisible(available);
        m_pc->setChecked(convention == "pc");
        m_command->setChecked(convention == "command");
        m_conventionNote->setText(
                convention == "command"
                        ? tr("The key next to the space bar works as Command and the one beside it as Option, on "
                             "any keyboard: Command+C copies, Command+Tab switches windows, Command+Q quits. The "
                             "shortcuts can be changed in Keyboard Shortcuts.")
                        : tr("Ctrl is the shortcut key and Alt switches windows. The shortcuts can be changed in "
                             "Keyboard Shortcuts."));
        m_layout->setVisible(available);
        m_layout->setValue(m_keyboard.layoutName());
        m_repeatCard->setVisible(available);
        const bool repeat = m_keyboard.repeatEnabled();
        m_repeat->setChecked(repeat);
        m_delay->setEnabled(repeat);
        m_delay->setValue(nearestStop(kRepeatDelays, m_keyboard.repeatDelay()));
        m_rate->setEnabled(repeat);
        m_rate->setValue(nearestStop(kRepeatIntervals, m_keyboard.repeatInterval()));

        m_preview->setConvention(convention);
        const std::string layoutName = m_keyboard.layoutName();
        m_heroTitle->setText(layoutName.empty() ? tr("Keyboard") : layoutName);
        m_heroSubtitle->setText(available ? (convention == "command" ? tr("Command is the shortcut key")
                                                                     : tr("Ctrl is the shortcut key"))
                                          : tr("No keyboard service is running"));
        m_layoutChip->setVisible(!layoutName.empty());
        m_layoutChip->setText(layoutName);
        m_conventionChip->setText(convention == "command" ? trc("key", "Command") : trc("key", "Ctrl"));
        m_repeatChip->setText(repeat ? tr("Key repeat on") : tr("Key repeat off"));
    }

    HeroCard* m_hero = nullptr;
    KeyboardPreview* m_preview = nullptr;
    Label* m_heroTitle = nullptr;
    Label* m_heroSubtitle = nullptr;
    HeroChip* m_layoutChip = nullptr;
    HeroChip* m_conventionChip = nullptr;
    HeroChip* m_repeatChip = nullptr;
    Button* m_screenButton;
    Footnote* m_screenNote;
    base::dbus::NameWatch m_screenWatch;
    base::dbus::PendingCall m_screenRequest;
    InputMethod m_inputMethod;
    Keyboard m_keyboard;
    base::Subscription m_inputMethodChanged;
    base::Subscription m_keyboardChanged;
    NoteCard* m_noInputMethods;
    Card* m_inputMethodCard;
    Footnote* m_notRunning;
    Footnote* m_restartNote;
    std::vector<std::string> m_methodIds;
    std::vector<CheckRow*> m_methodRows;
    Section* m_shortcutKey;
    CheckRow* m_pc;
    CheckRow* m_command;
    Footnote* m_conventionNote;
    NavigationItem* m_layout;
    Card* m_repeatCard;
    SwitchRow* m_repeat;
    SliderRow* m_delay;
    SliderRow* m_rate;
};

} // namespace

static const PageRegistration registration("keyboard", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<KeyboardPage>(window);
});

} // namespace settings
