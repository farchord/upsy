// SPDX-License-Identifier: GPL-2.0-or-later
#include "stateicons.h"

#include "branding.h"

#include <QColor>
#include <QPainter>
#include <QSvgRenderer>

using namespace Qt::StringLiterals;

namespace
{
/// The name used for badge files and CMake options.
QString iconName(const QString &state)
{
    static const QHash<QString, QString> names{
        {u"UpToDate"_s, u"up-to-date"_s},
        {u"UpdatesAvailable"_s, u"updates-available"_s},
        {u"Downloading"_s, u"downloading"_s},
        {u"Installing"_s, u"installing"_s},
        {u"RestartToInstall"_s, u"restart-needed"_s},
        {u"RestartToFinish"_s, u"restart-needed"_s},
        {u"RestartToUpgrade"_s, u"restart-needed"_s},
        {u"AppsNeedRestart"_s, u"apps-need-restart"_s},
        {u"Paused"_s, u"paused"_s},
    };
    return names.value(state, u"error"_s);
}
}

QIcon StateIcons::icon(const QString &state, const QColor &textColor)
{
    const QString name = state.isEmpty() ? QString() : iconName(state);
    const std::pair key(name, textColor.rgba());
    auto it = m_cache.constFind(key);
    if (it == m_cache.constEnd()) {
        it = m_cache.insert(key, compose(name, textColor));
    }
    return *it;
}

QIcon StateIcons::load(const QString &nameOrFile)
{
    return nameOrFile.startsWith(u':') ? QIcon(nameOrFile) : QIcon::fromTheme(nameOrFile);
}

QPixmap StateIcons::logo(int size, const QColor &textColor)
{
    QIcon icon = load(QString::fromUtf8(Branding::TrayLogo));
    if (icon.isNull()) {
        icon = QIcon::fromTheme(u"system-software-update"_s);
    }
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    icon.paint(&painter, 0, 0, size, size);
    if (Branding::TrayLogoSymbolic) {
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(), textColor);
    }
    return pixmap;
}

QIcon StateIcons::compose(const QString &name, const QColor &textColor)
{
    for (const auto &[state, icon] : Branding::StateIcons) {
        if (name == QLatin1StringView(state) && *icon) {
            const QIcon complete = load(QString::fromUtf8(icon));
            if (!complete.isNull()) {
                return complete;
            }
        }
    }

    QSvgRenderer badge;
    if (!name.isEmpty()) {
        badge.load(u":/badges/"_s + name + u".svg"_s);
    }
    QIcon result;
    for (const int size : {16, 22, 24, 32, 44, 48, 64, 128}) {
        QPixmap pixmap = logo(size, textColor);
        if (badge.isValid()) {
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            // Whole pixels keep the badge sharp at 22 pixels, the usual tray size.
            const int badgeSize = qRound(size * 0.56);
            const QRectF area(size - badgeSize, size - badgeSize, badgeSize, badgeSize);
            const double gap = size / 20.0;
            painter.setCompositionMode(QPainter::CompositionMode_Clear);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.drawEllipse(area.adjusted(-gap, -gap, gap, gap));
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            badge.render(&painter, area);
        }
        result.addPixmap(pixmap);
    }
    return result;
}
