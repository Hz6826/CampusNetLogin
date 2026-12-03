//
// Created by Hz6826 on 2026/10/15.
//

#ifndef AUTOSTART_H
#define AUTOSTART_H

class QString;

#include <QtGlobal>

namespace AutoStart {

    bool isEnabled();
    bool setEnabled(bool enabled);

    QString identifier();

#ifdef Q_OS_MACOS
    enum class LoginItemStatus { Disabled, Enabled, RequiresApproval, Unavailable };
    LoginItemStatus loginItemStatus();
    bool hasLegacyLoginItem();
    void openLoginItemSettings();
#endif
} // namespace AutoStart

#endif // AUTOSTART_H

