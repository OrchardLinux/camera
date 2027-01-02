#include "wifijoin.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QThread>

#include <algorithm>

using Settings = QMap<QString, QVariantMap>; // a{sa{sv}}
Q_DECLARE_METATYPE(Settings)

namespace omacam {

namespace {

const QString Root = QStringLiteral("/org/freedesktop/NetworkManager");
const QString Manager = QStringLiteral("org.freedesktop.NetworkManager");
const QString Security = QStringLiteral("802-11-wireless-security");
const QString Wireless = QStringLiteral("802-11-wireless");
constexpr uint WifiDevice = 2, Activated = 2, Deactivated = 4;

struct Bus
{
    QDBusConnection connection;
    QString service;

    QDBusMessage call(const QString &path, const QString &interface, const QString &method,
                      const QVariantList &arguments = {}) const
    {
        auto message = QDBusMessage::createMethodCall(service, path, interface, method);
        message.setArguments(arguments);
        return connection.call(message, QDBus::Block, 10000);
    }
    QVariant property(const QString &path, const QString &interface, const QString &name) const
    {
        const auto reply = call(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"),
                                {interface, name});
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return {};
        return reply.arguments().first().value<QDBusVariant>().variant();
    }
    QList<QDBusObjectPath> paths(const QString &path, const QString &interface, const QString &method) const
    {
        const auto reply = call(path, interface, method);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return {};
        return qdbus_cast<QList<QDBusObjectPath>>(reply.arguments().first());
    }
    Settings settings(const QString &path, const QString &method, const QVariantList &arguments = {}) const
    {
        const auto reply = call(path, Manager + QStringLiteral(".Settings.Connection"), method, arguments);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return {};
        return qdbus_cast<Settings>(reply.arguments().first());
    }
};

QString keyManagement(const WifiNetwork &network)
{
    return network.security == WifiNetwork::Sae ? QStringLiteral("sae") : QStringLiteral("wpa-psk");
}

Settings profile(const WifiNetwork &network)
{
    Settings out;
    out[QStringLiteral("connection")] = {{QStringLiteral("id"), network.ssid},
                                         {QStringLiteral("type"), Wireless}};
    out[Wireless] = {{QStringLiteral("ssid"), network.ssid.toUtf8()}, {QStringLiteral("hidden"), network.hidden}};
    if (network.security != WifiNetwork::Open)
        out[Security] = {{QStringLiteral("key-mgmt"), keyManagement(network)},
                         {QStringLiteral("psk"), network.password}};
    return out;
}

// A saved profile for this very network, with this passphrase. Saved ones are
// never changed: a code must not overwrite a passphrase that works.
QString savedProfile(const Bus &bus, const WifiNetwork &network)
{
    const auto list = bus.paths(Root + QStringLiteral("/Settings"), Manager + QStringLiteral(".Settings"),
                                QStringLiteral("ListConnections"));
    for (const QDBusObjectPath &entry : list) {
        const Settings saved = bus.settings(entry.path(), QStringLiteral("GetSettings"));
        if (saved.value(Wireless).value(QStringLiteral("ssid")).toByteArray() != network.ssid.toUtf8())
            continue;
        const QString management = saved.value(Security).value(QStringLiteral("key-mgmt")).toString();
        if (network.security == WifiNetwork::Open) {
            if (management.isEmpty())
                return entry.path();
        } else if (management == keyManagement(network)
                   && bus.settings(entry.path(), QStringLiteral("GetSecrets"), {Security})
                              .value(Security)
                              .value(QStringLiteral("psk"))
                              .toString()
                       == network.password) {
            return entry.path();
        }
    }
    return {};
}

} // namespace

QString joinRefusal(const WifiNetwork &network)
{
    switch (network.security) {
    case WifiNetwork::Wep:
        return QStringLiteral("WEP: Camera can't join it");
    case WifiNetwork::Enterprise:
        return QStringLiteral("Company sign-in: Camera can't join it");
    case WifiNetwork::Unknown:
        return QStringLiteral("Unknown security: Camera can't join it");
    default:
        break;
    }
    if (network.ssid.isEmpty() || network.ssid.toUtf8().size() > 32)
        return QStringLiteral("No usable network name in this code");
    if (network.security == WifiNetwork::Open)
        return {};
    if (network.password.isEmpty())
        return QStringLiteral("No password in this code");
    // WPA2: 8 to 63 characters, or the key itself as 64 hex digits.
    const QString &key = network.password;
    const bool hex = key.size() == 64 && std::all_of(key.begin(), key.end(), [](QChar c) {
        return QStringLiteral("0123456789abcdefABCDEF").contains(c);
    });
    if (network.security == WifiNetwork::Wpa && !hex && (key.toUtf8().size() < 8 || key.toUtf8().size() > 63))
        return QStringLiteral("The password in this code is not a valid length");
    return {};
}

bool canJoin(const WifiNetwork &network)
{
    return joinRefusal(network).isEmpty();
}

bool joinWifi(const QDBusConnection &connection, const WifiNetwork &network, const std::atomic_bool &cancel,
              int timeoutMs, const QString &service)
{
    if (!canJoin(network) || !connection.isConnected())
        return false;
    qDBusRegisterMetaType<Settings>();
    const Bus bus{connection, service};

    QString device;
    for (const QDBusObjectPath &entry : bus.paths(Root, Manager, QStringLiteral("GetDevices"))) {
        if (bus.property(entry.path(), Manager + QStringLiteral(".Device"), QStringLiteral("DeviceType")).toUInt()
            == WifiDevice) {
            device = entry.path();
            break;
        }
    }
    if (device.isEmpty())
        return false;

    const QDBusObjectPath wifi(device), none(QStringLiteral("/"));
    const QString saved = savedProfile(bus, network);
    QString added, active;
    if (!saved.isEmpty()) {
        const auto reply = bus.call(Root, Manager, QStringLiteral("ActivateConnection"),
                                    {QVariant::fromValue(QDBusObjectPath(saved)), QVariant::fromValue(wifi),
                                     QVariant::fromValue(none)});
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 1)
            return false;
        active = reply.arguments().first().value<QDBusObjectPath>().path();
    } else if (cancel) {
        return false;
    } else {
        const auto reply = bus.call(Root, Manager, QStringLiteral("AddAndActivateConnection"),
                                    {QVariant::fromValue(profile(network)), QVariant::fromValue(wifi),
                                     QVariant::fromValue(none)});
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() < 2)
            return false;
        added = reply.arguments().at(0).value<QDBusObjectPath>().path();
        active = reply.arguments().at(1).value<QDBusObjectPath>().path();
    }

    QElapsedTimer waited;
    waited.start();
    const auto activeState = [&] {
        return bus.property(active, Manager + QStringLiteral(".Connection.Active"), QStringLiteral("State"));
    };
    while (!cancel && waited.elapsed() < timeoutMs) {
        const QVariant state = activeState();
        if (state.toUInt() == Activated)
            return true;
        if (!state.isValid() || state.toUInt() == Deactivated)
            break; // refused, or a wrong passphrase
        QThread::msleep(200);
    }
    // Also when Camera closes mid-join: a profile that has not connected may
    // hold a wrong passphrase, so it goes unless it is connected by now.
    if (cancel && activeState().toUInt() == Activated)
        return true;
    if (!added.isEmpty())
        bus.call(added, Manager + QStringLiteral(".Settings.Connection"), QStringLiteral("Delete"));
    return false;
}

} // namespace omacam
