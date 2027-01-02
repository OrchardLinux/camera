#include "actions.h"

#include "controller.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMetaType>

#include <cstdio>

namespace omacam {

QDBusArgument &operator<<(QDBusArgument &argument, const ActionDescription &d)
{
    argument.beginStructure();
    argument << d.enabled << d.parameterType;
    argument.beginArray(QMetaType::fromType<QDBusVariant>());
    for (const QVariant &v : d.state)
        argument << QDBusVariant(v);
    argument.endArray();
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, ActionDescription &d)
{
    argument.beginStructure();
    argument >> d.enabled >> d.parameterType >> d.state;
    argument.endStructure();
    return argument;
}

QString firstString(const QVariantList &parameter)
{
    if (parameter.isEmpty())
        return {};
    QVariant v = parameter.first();
    if (v.canConvert<QDBusVariant>() && v.metaType() == QMetaType::fromType<QDBusVariant>())
        v = v.value<QDBusVariant>().variant();
    return v.metaType() == QMetaType::fromType<QString>() ? v.toString() : QString();
}

Actions::Actions(Controller *controller, QObject *parent)
    : QObject(parent)
    , m_controller(controller)
{
    qDBusRegisterMetaType<ActionDescription>();
    qDBusRegisterMetaType<ActionDescriptions>();
}

bool Actions::publish()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        fprintf(stderr, "omacam: no session bus: scripts cannot reach the actions\n");
        return false;
    }
    bool ok = true;
    for (const auto &[name, path] : {std::pair{"org.omarchy.camera", "/org/omarchy/camera"},
                                     std::pair{"org.orchardlinux.camera", "/org/orchardlinux/camera"}}) {
        if (!bus.registerObject(QLatin1String(path), this, QDBusConnection::ExportAllSlots)
            || !bus.registerService(QLatin1String(name))) {
            fprintf(stderr, "omacam: cannot publish %s on the session bus: %s\n", name,
                    qPrintable(bus.lastError().message()));
            ok = false;
        }
    }
    return ok;
}

QStringList Actions::List()
{
    return {QStringLiteral("camera"), QStringLiteral("photo")};
}

ActionDescription Actions::Describe(const QString &name)
{
    const ActionDescriptions all = DescribeAll();
    if (!all.contains(name)) {
        fail(QStringLiteral("no action %1").arg(name));
        return {};
    }
    return all.value(name);
}

ActionDescriptions Actions::DescribeAll()
{
    ActionDescriptions all;
    all.insert(QStringLiteral("camera"), {m_controller->available(), QDBusSignature(QStringLiteral("s")), {}});
    all.insert(QStringLiteral("photo"), {m_controller->available(), QDBusSignature(QString()), {}});
    return all;
}

void Actions::Activate(const QString &name, const QVariantList &parameter, const QVariantMap &)
{
    if (name == QLatin1String("photo")) {
        if (m_controller->paused())
            fail(QStringLiteral("Camera is in the background: bring it to the front to take a photo"));
        else
            m_controller->takePhoto();
    } else if (name == QLatin1String("camera")) {
        const QString wanted = firstString(parameter);
        if (wanted.isEmpty())
            fail(QStringLiteral("the camera action takes a camera's name (s)"));
        else if (!m_controller->chooseCamera(wanted))
            fail(QStringLiteral("no camera %1; there are: %2").arg(wanted, m_controller->cameraNames().join(QLatin1String(", "))));
    } else {
        fail(QStringLiteral("no action %1").arg(name));
    }
}

void Actions::SetState(const QString &name, const QDBusVariant &, const QVariantMap &)
{
    fail(QStringLiteral("the action %1 has no state").arg(name));
}

void Actions::fail(const QString &message)
{
    fprintf(stderr, "omacam: %s\n", qPrintable(message));
    if (calledFromDBus())
        sendErrorReply(QDBusError::InvalidArgs, message);
}

} // namespace omacam
