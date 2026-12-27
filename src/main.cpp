#include "window.h"
#include <QApplication>
#include <QIcon>
#include <QCommandLineParser>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QStyleFactory>
#include <QSystemTrayIcon>
#include <hidapi/hidapi.h>
#include <iostream>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("TuxClicker");
    app.setWindowIcon(QIcon(":/tuxclicker-tray.png"));
    app.setOrganizationName("TuxClicker");
    app.setApplicationVersion("0.1.0");
    app.setDesktopFileName("tuxclicker");
    app.setStyle(QStyleFactory::create("Fusion"));
    app.setQuitOnLastWindowClosed(false);
    QCommandLineParser parser;
    parser.setApplicationDescription("Native mouse configuration manager");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"demo", "Preview the UI without accessing hardware."});
    parser.addOption({"demo-naga-x", "Preview a Razer Naga X without accessing hardware."});
    parser.addOption({"list-devices", "List matched HID configuration interfaces and exit."});
    parser.addOption({"read-device", "Read the first matched device and exit (no setting writes)."});
    parser.addOption({"minimized", "Start in the system tray when available."});
    parser.process(app);

    if (hid_init() != 0) {
        std::cerr << "Failed to initialize HIDAPI.\n";
        return 1;
    }
    if (parser.isSet("list-devices") || parser.isSet("read-device")) {
        const auto devices = discoverDevices();
        for (const auto &device:devices)
            std::cout << device.name.toStdString() << " " << QString::number(device.vendor,16).toStdString()
                      << ":" << QString::number(device.product,16).toStdString() << " " << device.path.toStdString() << "\n";
        if (parser.isSet("read-device")) {
            if (devices.isEmpty()) { std::cerr << "No supported mouse.\n"; hid_exit(); return 1; }
            auto result=backendFor(devices[0]).read(devices[0]);
            QJsonObject output = QJsonObject::fromVariantMap(result.values);
            if (!result.model.isEmpty()) output["model"] = result.model;
            if (result.battery >= 0) output["battery"] = result.battery;
            if (result.profileSlot >= 0) output["profileSlot"] = result.profileSlot;
            if (!result.profileNames.isEmpty()) output["profileNames"] = QJsonArray::fromStringList(result.profileNames);
            if (!result.connection.isEmpty()) output["connection"] = result.connection;
            std::cout << QJsonDocument(output).toJson().toStdString();
            if(!result.error.isEmpty()) { std::cerr << result.error.toStdString() << "\n"; hid_exit(); return 1; }
        }
        hid_exit();
        return 0;
    }
    const bool nagaPreview=parser.isSet("demo-naga-x");
    const bool demo=parser.isSet("demo") || nagaPreview;
    // A local, user-scoped instance lock avoids competing HID sessions.
    const QString runtime=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    const QString directory=runtime.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation):runtime;
    QDir().mkpath(directory);
    const QString socketName=directory+"/tuxclicker"+(nagaPreview?"-demo-naga":demo?"-demo":"");
    QLockFile lock(socketName+".lock");
    if(!lock.tryLock(0)) {
        if (lock.error() != QLockFile::LockFailedError) {
            std::cerr << "Unable to create the local instance lock. Check the runtime directory permissions.\n";
            hid_exit();
            return 1;
        }
        if (!parser.isSet("minimized")) {
            QLocalSocket socket;
            socket.connectToServer(socketName);
            if(socket.waitForConnected(1000)){socket.write("open");socket.waitForBytesWritten(1000);}
        }
        hid_exit();
        return 0;
    }
    QLocalServer::removeServer(socketName);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(socketName)) {
        std::cerr << "Unable to create the local instance socket: " << server.errorString().toStdString() << "\n";
        hid_exit();
        return 1;
    }
    int exitCode;
    {
        Window window(demo,nagaPreview);
        QObject::connect(&server,&QLocalServer::newConnection,&window,[&]{
            while(auto *socket=server.nextPendingConnection()) {
                socket->abort(); socket->deleteLater();
                window.openWindow();
            }
        });
        if(!parser.isSet("minimized") || !QSystemTrayIcon::isSystemTrayAvailable() || demo) window.show();
        exitCode=app.exec();
    }
    hid_exit();
    return exitCode;
}
