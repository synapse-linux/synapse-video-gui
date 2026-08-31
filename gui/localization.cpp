#include "localization.h"

#include <QCoreApplication>
#include <QFile>
#include <QLocale>
#include <QSet>

bool Localization::install(QCoreApplication &application, const QString &requestedLocale) {
    QFile inventory(QStringLiteral(":/i18n/locales.txt"));
    QSet<QString> allowed;
    if (inventory.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const auto lines = QString::fromUtf8(inventory.readAll()).split(QChar('\n'), Qt::SkipEmptyParts);
        for (const QString &line : lines) {
            allowed.insert(line.trimmed());
        }
    }
    QString candidate = requestedLocale;
    if (candidate.isEmpty()) {
        candidate = QLocale::system().name();
    }
    if (!allowed.contains(candidate)) {
        const QString base = candidate.section(QChar('_'), 0, 0);
        candidate = allowed.contains(base) ? base : QStringLiteral("en_US");
    }
    if (candidate != QStringLiteral("en_US")
        && m_translator.load(QStringLiteral(":/i18n/synapse-video-gui_%1.qm").arg(candidate))) {
        application.installTranslator(&m_translator);
        m_activeLocale = candidate;
        return true;
    }
    m_activeLocale = QStringLiteral("en_US");
    return candidate == QStringLiteral("en_US");
}

QString Localization::activeLocale() const {
    return m_activeLocale;
}
