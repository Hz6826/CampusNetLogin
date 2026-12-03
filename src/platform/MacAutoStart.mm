#include "AutoStart.h"

#import <ServiceManagement/ServiceManagement.h>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>

#include <unistd.h>

namespace {
    QString legacyPlistPath() {
        return QDir::homePath() + QStringLiteral("/Library/LaunchAgents/CampusNetLogin.plist");
    }

    bool isLegacyAgent(const QString &path) {
        if (!QFile::exists(path)) return false;
        NSDictionary *plist = [NSDictionary dictionaryWithContentsOfFile:path.toNSString()];
        return [[plist objectForKey:@"Label"] isEqual:@"com.hz6826.campusnetlogin"];
    }

    void retireLegacyAgent() {
        const QString path = legacyPlistPath();
        if (!isLegacyAgent(path)) return;

        if (!QFile::remove(path)) {
            qWarning() << "无法移除旧版校园网络助手登录项";
            return;
        }

        const QString service = QStringLiteral("gui/%1/com.hz6826.campusnetlogin").arg(getuid());
        if (!QProcess::startDetached(QStringLiteral("/bin/launchctl"),
                                     {QStringLiteral("bootout"), service})) {
            qWarning() << "无法卸载旧版校园网络助手登录项";
        }
    }
}

namespace AutoStart {
    LoginItemStatus loginItemStatus() {
        if (![NSBundle.mainBundle.bundleURL.pathExtension isEqualToString:@"app"]) {
            return LoginItemStatus::Unavailable;
        }
        switch (SMAppService.mainAppService.status) {
            case SMAppServiceStatusEnabled:
                return LoginItemStatus::Enabled;
            case SMAppServiceStatusRequiresApproval:
                return LoginItemStatus::RequiresApproval;
            case SMAppServiceStatusNotFound:
            case SMAppServiceStatusNotRegistered:
                return LoginItemStatus::Disabled;
        }
        return LoginItemStatus::Unavailable;
    }

    bool isEnabled() {
        return loginItemStatus() == LoginItemStatus::Enabled;
    }

    bool setEnabled(bool enabled) {
        SMAppService *service = SMAppService.mainAppService;
        const LoginItemStatus before = loginItemStatus();
        if (before == LoginItemStatus::Unavailable) return false;
        NSError *error = nil;
        if (enabled && before != LoginItemStatus::Enabled &&
            before != LoginItemStatus::RequiresApproval) {
            [service registerAndReturnError:&error];
        } else if (!enabled && (before == LoginItemStatus::Enabled ||
                               before == LoginItemStatus::RequiresApproval)) {
            [service unregisterAndReturnError:&error];
        }

        const LoginItemStatus after = loginItemStatus();
        const bool success = enabled
            ? after == LoginItemStatus::Enabled || after == LoginItemStatus::RequiresApproval
            : after == LoginItemStatus::Disabled;
        if (success && after != LoginItemStatus::RequiresApproval) {
            retireLegacyAgent();
        }
        if (!success && error) {
            qWarning() << "无法修改 macOS 登录项:" << QString::fromNSString(error.localizedDescription);
        }
        return success;
    }

    bool hasLegacyLoginItem() {
        return isLegacyAgent(legacyPlistPath());
    }

    void openLoginItemSettings() {
        [SMAppService openSystemSettingsLoginItems];
    }
}
