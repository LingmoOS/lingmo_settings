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
#include "ui/painter.h"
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

// An analog clock face showing the real local time, with the accent colour on
// the second hand and the twelve hour marks.
class ClockFace : public View
{
public:
    void setTime(const base::DateTime& now)
    {
        m_hour = now.time.hour;
        m_minute = now.time.minute;
        m_second = now.time.second;
        requestPaint();
    }

    SizeF sizeHint() const override { return {100, 100}; }

protected:
    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        const RectF bounds = localRect();
        const double size = std::min(bounds.width, bounds.height);
        const RectF face{bounds.x + (bounds.width - size) / 2, bounds.y + (bounds.height - size) / 2, size, size};
        const double radius = size / 2;
        const PointF centre{face.x + radius, face.y + radius};

        painter.drawShadow(face, radius, 9, Color::rgb(0).withAlpha(theme.darkMode ? 0.45 : 0.16), {0, 3});
        painter.fillRoundedRect(face, radius, LinearGradient::vertical(face,
                                                                     theme.darkMode ? Color::rgb(0x2D333E) : Color::rgb(0xFFFFFF),
                                                                     theme.darkMode ? Color::rgb(0x1B2028) : Color::rgb(0xEDF1F7)),
                                themeCorners());
        painter.strokeRoundedRect(face.adjusted(0.5, 0.5, -0.5, -0.5), radius,
                                  theme.text.withAlpha(theme.darkMode ? 0.26 : 0.12),
                                  painter.borderWidth(1));

        // Twelve hour ticks, the quarters a little longer.
        for (int i = 0; i < 12; ++i) {
            const double angle = i * M_PI / 6;
            const double inner = radius - (i % 3 == 0 ? 9 : 7);
            const double outer = radius - 4;
            painter.drawLine({centre.x + std::sin(angle) * inner, centre.y - std::cos(angle) * inner},
                             {centre.x + std::sin(angle) * outer, centre.y - std::cos(angle) * outer},
                             theme.text.withAlpha(i % 3 == 0 ? 0.55 : 0.28),
                             painter.borderWidth(i % 3 == 0 ? 1.5 : 1.0));
        }

        const auto hand = [&](double angle, double length, double width, Color color) {
            const PointF tip{centre.x + std::sin(angle) * length, centre.y - std::cos(angle) * length};
            painter.drawLine({centre.x - std::sin(angle) * length * 0.12,
                              centre.y + std::cos(angle) * length * 0.12},
                             tip, color, width);
        };
        const double hourAngle = ((m_hour % 12) + m_minute / 60.0) * M_PI / 6;
        const double minuteAngle = (m_minute + m_second / 60.0) * M_PI / 30;
        const double secondAngle = m_second * M_PI / 30;
        hand(hourAngle, radius * 0.48, painter.borderWidth(2.4), theme.text.withAlpha(0.88));
        hand(minuteAngle, radius * 0.68, painter.borderWidth(1.8), theme.text.withAlpha(0.88));
        hand(secondAngle, radius * 0.74, painter.borderWidth(1.0), theme.highlight);
        painter.fillEllipse({centre.x - 3, centre.y - 3, 6, 6}, theme.highlight);
        painter.fillEllipse({centre.x - 1.2, centre.y - 1.2, 2.4, 2.4}, theme.darkMode ? Color::rgb(0x1B2028) : Color::rgb(0xFFFFFF));
    }

private:
    int m_hour = 0;
    int m_minute = 0;
    int m_second = 0;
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
        m_clockTimer.setInterval(std::chrono::seconds(1));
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
        m_hero->setTone(accent::blue);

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
        const base::DateTime now = base::DateTime::fromSecondsSinceEpoch(std::time(nullptr));
        const base::Locale& locale = base::Locale::system();
        m_clockFace->setTime(now);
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
