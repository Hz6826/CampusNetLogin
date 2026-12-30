#include <AppInfo.h>

#include "cli/CliApp.h"

#include <QCoreApplication>
#include <QTimer>

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QString::fromUtf8(AppInfo::Author));
    QCoreApplication::setApplicationName(QString::fromUtf8(AppInfo::Name));
    QCoreApplication::setApplicationVersion(QString::fromUtf8(AppInfo::Version));

    CliApp cli;
    const int prepCode = cli.prepare(QCoreApplication::arguments());
    if (cli.shouldExitEarly()) {
        return prepCode;
    }

    QTimer::singleShot(0, &cli, &CliApp::start);
    return QCoreApplication::exec();
}
