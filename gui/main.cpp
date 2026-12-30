// SPDX-License-Identifier: MIT
#include "localization.h"
#include "main_window.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QTimer>

int main(int argc, char **argv) {
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("synapse-video-gui"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0-dev6"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Synapse Video Silence Cut GUI projection"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption facade(QStringLiteral("facade"), QStringLiteral("Absolute synapse-video façade path"), QStringLiteral("path"));
    QCommandLineOption locale(QStringLiteral("locale"), QStringLiteral("Requested GUI locale"), QStringLiteral("locale"));
    QCommandLineOption smoke(QStringLiteral("smoke-test"), QStringLiteral("Construct the GUI offscreen and exit"));
    parser.addOption(facade);
    parser.addOption(locale);
    parser.addOption(smoke);
    parser.process(application);
    const QString facadePath = parser.value(facade);
    if (!QFileInfo(facadePath).isAbsolute()) {
        return 2;
    }
    Localization localization;
    localization.install(application, parser.value(locale));
    MainWindow window(facadePath);
    if (parser.isSet(smoke)) {
        return window.smokeReady() ? 0 : 9;
    }
    window.show();
    return application.exec();
}
