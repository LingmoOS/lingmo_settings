// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-FileCopyrightText: 2026 LingmoOS Contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <cmath>
#include <ctime>
#include <memory>

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/timer.h"
#include "lingmo/timedate/time_date.h"
#include "pages/datetime/time.h"
#include "pages/datetime/timezonedialog.h"
#include "pages/datetime/timezonemap.h"
#include "ui/cell_layout.h"
#include "ui/label.h"
#include "ui/glyph_run.h"
#include "ui/painter.h"
#include "ui/text_layout.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/hero.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowicon.h"
#include "widgets/sections.h"
#include "window/page.h"
#include "window/pagelist.h"

using namespace Lingmo;
using namespace Lingmo::ui;
using Lingmo::i18n::tr;

namespace settings {

namespace {

// An analog clock face showing the real local time, drawn in the same style
// as the desktop clock widget: a circular white face with minute and hour
// ticks, hour numerals, ink hands with rounded ends and an accent second hand
// that sweeps continuously.
class ClockFace : public View
{
public:
    // Seconds since local midnight, fractional so the second hand sweeps.
    void setTime(double secondsOfDay)
    {
        if (m_seconds == secondsOfDay)
            return;
        m_seconds = secondsOfDay;
        requestPaint();
    }

    SizeF sizeHint() const override { return {100, 100}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double size = std::min(bounds.width, bounds.height);
        const double radius = size / 2;
        const PointF centre{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
        const Color ink = theme.text;
        const Color accent = theme.highlight;

        // White face with a hairline rim.
        painter.fillEllipse({centre.x - radius, centre.y - radius, size, size}, theme.background);
        painter.drawRoundedRect({centre.x - radius + 0.5, centre.y - radius + 0.5, size - 1, size - 1},
                                {radius - 0.5, 0, Corners::Circular}, Color {0, 0, 0, 0},
                                painter.borderWidth(1),
                                ink.withAlpha(theme.darkMode ? 0.22 : 0.12));

        // Sixty minute ticks, the twelve hours longer and darker.
        for (int i = 0; i < 60; ++i) {
            const bool hour = i % 5 == 0;
            const double angle = i * M_PI / 30;
            const double inner = radius - (hour ? radius * 0.20 : radius * 0.12);
            const double outer = radius - radius * 0.07;
            painter.drawLine({centre.x + std::sin(angle) * inner, centre.y - std::cos(angle) * inner},
                             {centre.x + std::sin(angle) * outer, centre.y - std::cos(angle) * outer},
                             ink.withAlpha(hour ? 0.72 : 0.30),
                             painter.borderWidth(hour ? 1.6 : 0.9));
        }

        // Hour numerals, centred on their positions.
        const double numeralRadius = radius * 0.70;
        const FontSpec font{theme.fontFamily, std::max(6.0, size * 0.082), true, false};
        const double scale = painter.scale();
        for (int i = 1; i <= 12; ++i) {
            const double angle = i * M_PI / 6;
            const PointF at{centre.x + std::sin(angle) * numeralRadius,
                            centre.y - std::cos(angle) * numeralRadius};
            TextLayout layout(std::to_string(i), font, scale);
            layout.setDefaultColor(ink.withAlpha(0.88));
            layout.beginLayout();
            layout.createLine(1e6, {0, 0});
            layout.endLayout();
            if (layout.lineCount() == 0)
                continue;
            const TextLayout::Line& line = layout.lineAt(0);
            layout.draw(painter, {at.x - line.naturalTextWidth / 2,
                                  at.y + (line.ascent - line.descent) / 2});
        }

        const auto hand = [&](double angle, double length, double width, Color color) {
            const PointF tip{centre.x + std::sin(angle) * length,
                             centre.y - std::cos(angle) * length};
            painter.drawLine(centre, tip, color, width);
            // Rounded ends.
            painter.fillEllipse({tip.x - width / 2, tip.y - width / 2, width, width}, color);
            painter.fillEllipse({centre.x - width / 2, centre.y - width / 2, width, width}, color);
        };
        const double seconds = m_seconds;
        const double hourAngle = std::fmod(seconds, 43200.0) / 43200.0 * 2 * M_PI;
        const double minuteAngle = std::fmod(seconds, 3600.0) / 3600.0 * 2 * M_PI;
        const double secondAngle = std::fmod(seconds, 60.0) / 60.0 * 2 * M_PI;
        hand(hourAngle, radius * 0.44, radius * 0.105, ink.withAlpha(0.92));
        hand(minuteAngle, radius * 0.66, radius * 0.075, ink.withAlpha(0.92));
        // Second hand with a short tail, in the accent colour, and a ringed hub.
        const PointF tail{centre.x - std::sin(secondAngle) * radius * 0.16,
                          centre.y + std::cos(secondAngle) * radius * 0.16};
        const PointF tip{centre.x + std::sin(secondAngle) * radius * 0.76,
                         centre.y - std::cos(secondAngle) * radius * 0.76};
        painter.drawLine(tail, tip, accent, std::max(1.0, radius * 0.035));
        const double hub = radius * 0.105;
        painter.fillEllipse({centre.x - hub, centre.y - hub, hub * 2, hub * 2}, accent);
        const double inner = radius * 0.045;
        painter.fillEllipse({centre.x - inner, centre.y - inner, inner * 2, inner * 2}, theme.background);
    }

private:
    double m_seconds = 0;
};

class DateTimePage : public Page
{
public:
    explicit DateTimePage(SettingsWindow& window)
        : Page(window, tr("Date & Time"))
        , m_time(m_timeDate)
        , m_map(m_timeDate)
    {
        buildHero();

        Section* section = content()->addChild<Section>(tr("Time settings"));
        section->setName("datetime:section");
        Card* card = section->addChild<Card>(Card::Style::List);
        m_autoSync = card->addChild<SwitchRow>(tr("Auto sync"));
        m_autoSync->setLeading<RowIcon>("datetime.svg", accent::blue);
        // Greyed out, with the note below, when no NTP service is installed.
        m_autoSync->setEnabled(m_time.canNtp());
        m_autoSync->onToggled = [this](bool checked) { m_time.setUseNtp(checked); };
        m_twentyFour = card->addChild<SwitchRow>(tr("24-hour time"));
        m_twentyFour->setLeading<RowIcon>("datetime.svg", accent::purple);
        m_twentyFour->onToggled = [this](bool checked) { m_time.setTwentyFour(checked); };
        m_timeZone = card->addChild<NavigationItem>(tr("Time zone"));
        m_timeZone->setLeading<RowIcon>("datetime.svg", accent::green);
        m_timeZone->onClicked = [this] {
            if (m_dialog)
                return;
            m_dialog = std::make_unique<TimeZoneDialog>(settingsWindow(), m_map);
            m_dialog->onClosed = [this] {
                std::shared_ptr<TimeZoneDialog> closing(m_dialog.release());
                base::EventLoop::current()->post([closing] {});
            };
            m_dialog->show();
        };

        Footnote* note = section->addChild<Footnote>(
                tr("Unable to use auto sync. Please ensure your NTP service is installed."));
        note->setVisible(!m_time.canNtp());

        m_subscriptions.push_back(m_time.useNtpChanged.connect([this] { update(); }));
        m_subscriptions.push_back(m_time.twentyFourChanged.connect([this] { update(); }));
        m_subscriptions.push_back(m_map.currentTimeZoneChanged.connect([this] { update(); }));
        // Repaint at roughly 60 fps so the second hand sweeps smoothly.
        m_clockTimer.setInterval(std::chrono::milliseconds(16));
        m_clockTimer.onTimeout = [this] { updateClock(); };
        m_clockTimer.start();
        update();
        updateClock();
    }

private:
    void buildHero()
    {
        m_hero = content()->addChild<HeroCard>();
        m_hero->setName("datetime:hero");

        RowLayout* row = m_hero->addChild<RowLayout>();
        row->setSpacing(metrics::l);
        row->setLayoutHints({.fillWidth = true});

        m_clockFace = row->addChild<ClockFace>();
        m_clockFace->setName("datetime:clock");
        m_clockFace->setLayoutHints({.verticalAlignment = Alignment::Center});

        ColumnLayout* text = row->addChild<ColumnLayout>();
        text->setSpacing(metrics::xs);
        text->setLayoutHints({.fillWidth = true, .verticalAlignment = Alignment::Center});

        Label* eyebrow = text->addChild<Label>(tr("Local time"));
        eyebrow->setFontSize(metrics::points(9));
        eyebrow->setColor(ColorId::DisabledText);
        eyebrow->setLayoutHints({.fillWidth = true});

        m_timeLabel = text->addChild<Label>();
        m_timeLabel->setName("datetime:time");
        m_timeLabel->setFontSize(metrics::points(20));
        m_timeLabel->setWeight(700);
        m_timeLabel->setLayoutHints({.fillWidth = true});

        m_dateLabel = text->addChild<Label>();
        m_dateLabel->setName("datetime:date");
        m_dateLabel->setFontSize(metrics::points(10));
        m_dateLabel->setColor(ColorId::DisabledText);
        m_dateLabel->setElide(Label::Elide::Right);
        m_dateLabel->setLayoutHints({.fillWidth = true});

        RowLayout* chips = text->addChild<RowLayout>();
        chips->setSpacing(metrics::s);
        chips->setLayoutHints({.fillWidth = true, .margins = {0, metrics::xs, 0, 0}});
        m_zoneChip = chips->addChild<HeroChip>();
        m_zoneChip->setName("datetime:chip-zone");
        m_formatChip = chips->addChild<HeroChip>();
        m_formatChip->setName("datetime:chip-format");
        m_formatChip->setTone(accent::purple);
        m_syncChip = chips->addChild<HeroChip>();
        m_syncChip->setName("datetime:chip-sync");
        m_syncChip->setTone(accent::green);
    }

    void updateClock()
    {
        const auto nowPoint = std::chrono::system_clock::now();
        const std::time_t nowSeconds = std::chrono::system_clock::to_time_t(nowPoint);
        const double fraction = std::chrono::duration<double>(nowPoint.time_since_epoch()).count()
                - static_cast<double>(nowSeconds);
        std::tm local{};
        localtime_r(&nowSeconds, &local);
        m_clockFace->setTime(local.tm_hour * 3600.0 + local.tm_min * 60.0 + local.tm_sec + fraction);
        // The labels only change once a second; skip the formatting in between.
        if (nowSeconds == m_lastSecond)
            return;
        m_lastSecond = nowSeconds;
        const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(nowSeconds);
        const base::Locale& locale = base::Locale::system();
        m_timeLabel->setText(locale.toString(now, m_time.twentyFour() ? "HH:mm" : "h:mm Ap"));
        m_dateLabel->setText(locale.toString(now.date, base::Locale::FormatType::Long));
    }

    void update()
    {
        m_autoSync->setChecked(m_time.useNtp());
        m_twentyFour->setChecked(m_time.twentyFour());
        m_timeZone->setValue(m_map.currentTimeZone());
        m_zoneChip->setText(m_map.currentTimeZone().empty() ? tr("Time zone") : m_map.currentTimeZone());
        m_formatChip->setText(m_time.twentyFour() ? tr("24-hour time") : tr("12-hour time"));
        m_syncChip->setText(m_time.useNtp() ? tr("Auto sync on") : tr("Auto sync off"));
        m_syncChip->setTone(m_time.useNtp() ? accent::green : Theme::current().disabledText.lighter(1.6));
        updateClock();
    }

    timedate::TimeDate m_timeDate;
    TimeSettings m_time;
    TimeZoneMap m_map;
    std::vector<base::Subscription> m_subscriptions;
    HeroCard* m_hero = nullptr;
    ClockFace* m_clockFace = nullptr;
    Label* m_timeLabel = nullptr;
    Label* m_dateLabel = nullptr;
    HeroChip* m_zoneChip = nullptr;
    HeroChip* m_formatChip = nullptr;
    HeroChip* m_syncChip = nullptr;
    base::Timer m_clockTimer;
    std::time_t m_lastSecond = 0;
    SwitchRow* m_autoSync;
    SwitchRow* m_twentyFour;
    NavigationItem* m_timeZone;
    std::unique_ptr<TimeZoneDialog> m_dialog;
};

} // namespace

static const PageRegistration registration("datetime", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DateTimePage>(window);
});

} // namespace settings
