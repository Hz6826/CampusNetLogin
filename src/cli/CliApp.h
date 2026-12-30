#ifndef CLIAPP_H
#define CLIAPP_H

#include "config/Config.h"

#include <QDate>
#include <QFile>
#include <QObject>
#include <QString>
#include <QStringList>

class AutoLoginController;
class INotifier;
class QJsonObject;
class SingleInstance;
class SrunClient;
class UnixSignalHandler;

class CliApp : public QObject {
    Q_OBJECT

public:
    enum class Command {
        None,
        Daemon,
        Login,
        Logout,
        Status,
        Check,
    };
    Q_ENUM(Command)

    explicit CliApp(QObject *parent = nullptr, INotifier *notifier = nullptr);
    ~CliApp() override;

    // 同步解析参数、加载配置、校验凭据与单实例锁（进入 event loop 之前）
    // 返回值即为退出码（若 shouldExitEarly() 为 true 则直接退出）。
    int prepare(const QStringList &arguments);
    bool shouldExitEarly() const;

    Command command() const;
    const Config &config() const;
    QString resolvedConfigPath() const;

public slots:
    // 在 QCoreApplication::exec() 内由 QTimer::singleShot(0, ...) 调用
    void start();

private slots:
    void writeLog(const QString &level, const QString &message);
    void onSigTermOrInt();
    void onSigHup();

private:
    static QStringList preScanLogFileOption(const QStringList &rawArgs,
                                            bool &enabled,
                                            QString &path);
    static void qtMessageHandler(QtMsgType type,
                                 const QMessageLogContext &context,
                                 const QString &msg);

    int failPrepare(const QString &error, const QString &helpText = {});
    int parseArguments(const QStringList &filteredArgs);
    int loadAndValidateConfig();
    int acquireDaemonLockIfNeeded();

    void runDaemon();
    void runLogin();
    void runLogout();
    void runStatus();
    void runCheck();

    void reloadDaemonConfig();
    void syncCredentialsToController();

    void ensureLogFileForToday();
    QString computeDailyLogFilePath(const QDate &date) const;
    QString redactText(const QString &text) const;

    void writeJsonOutput(const QJsonObject &obj) const;
    void finishCommand(int exitCode);

    static CliApp *s_instance;
    QtMessageHandler m_prevMessageHandler = nullptr;

    Command m_command = Command::None;
    bool m_exitEarly = false;
    bool m_finished = false;

    QString m_explicitConfigPath;
    QString m_resolvedConfigPath;
    bool m_forceAutoLogin = false;
    bool m_logFileEnabled = false;
    QString m_logFileOptionPath;
    bool m_json = false;
    bool m_noNotify = false;

    Config m_config;

    QFile m_logFile;
    QDate m_logFileDate;

    INotifier *m_notifier = nullptr;
    bool m_ownsNotifier = false;

    SingleInstance *m_singleInstance = nullptr;
    SrunClient *m_client = nullptr;
    AutoLoginController *m_controller = nullptr;
    UnixSignalHandler *m_signalHandler = nullptr;
};

#endif // CLIAPP_H
