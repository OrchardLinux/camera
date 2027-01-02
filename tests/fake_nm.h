// A stand-in for NetworkManager, for the tests.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>

using Settings = QMap<QString, QVariantMap>;

inline const QString Root = QStringLiteral("/org/freedesktop/NetworkManager");

class FakeManager : public QDBusVirtualObject
{
public:
    uint state = 2;    // what the join ends in
    QString savedPsk;  // a saved profile for "Home" with this passphrase
    QStringList calls; // the methods that change something
    Settings added;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        const QString method = message.member();
        const auto path = [](const QString &p) { return QVariant::fromValue(QDBusObjectPath(p)); };
        const auto paths = [](const QStringList &list) {
            QList<QDBusObjectPath> out;
            for (const QString &p : list)
                out << QDBusObjectPath(p);
            return QVariant::fromValue(out);
        };
        QVariantList reply;
        if (method == QLatin1String("GetDevices")) {
            reply << paths({Root + "/Devices/1"});
        } else if (method == QLatin1String("Get")) {
            const bool device = message.arguments().at(1).toString() == QLatin1String("DeviceType");
            reply << QVariant::fromValue(QDBusVariant(device ? 2u : state));
        } else if (method == QLatin1String("ListConnections")) {
            reply << paths(savedPsk.isEmpty() ? QStringList() : QStringList{Root + "/Settings/1"});
        } else if (method == QLatin1String("GetSettings") || method == QLatin1String("GetSecrets")) {
            Settings saved;
            saved["802-11-wireless"] = {{"ssid", QByteArray("Home")}};
            saved["802-11-wireless-security"] = {{"key-mgmt", "wpa-psk"}};
            if (method == QLatin1String("GetSecrets"))
                saved["802-11-wireless-security"] = {{"psk", savedPsk}};
            reply << QVariant::fromValue(saved);
        } else if (method == QLatin1String("AddAndActivateConnection")) {
            calls << method;
            added = qdbus_cast<Settings>(message.arguments().at(0));
            reply << path(Root + "/Settings/2") << path(Root + "/ActiveConnection/1");
        } else if (method == QLatin1String("ActivateConnection")) {
            calls << method;
            reply << path(Root + "/ActiveConnection/1");
        } else if (method == QLatin1String("Delete")) {
            calls << method;
        }
        bus.send(message.createReply(reply));
        return true;
    }
};
