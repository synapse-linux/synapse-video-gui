// SPDX-License-Identifier: MIT
#pragma once

#include <QTranslator>

class QCoreApplication;

class Localization final {
public:
    bool install(QCoreApplication &application, const QString &requestedLocale);
    QString activeLocale() const;

private:
    QTranslator m_translator;
    QString m_activeLocale = QStringLiteral("en_US");
};
