// Scripts drive Camera over the session bus, as they drove John Beatty's
// app: the GLib actions interface (org.gtk.Actions) with two actions,
//   camera (s)  show the named camera: "Rear", "Front", "Telephoto", or a node
//   photo       take a photo, as the shutter does
// at his bus name and path (org.omarchy.camera, /org/omarchy/camera), so his
// scripts keep working, and at Camera's own (org.orchardlinux.camera,
// /org/orchardlinux/camera):
//   gdbus call --session --dest org.omarchy.camera --object-path /org/omarchy/camera \
//     --method org.gtk.Actions.Activate camera "[<'Front'>]" {}
#pragma once

#include <QDBusContext>
#include <QDBusSignature>
#include <QDBusVariant>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class QDBusArgument;

namespace omacam {

class Controller;

// (bgav): enabled, the parameter's type, the state (none here).
struct ActionDescription
{
    bool enabled = true;
    QDBusSignature parameterType;
    QVariantList state;
};
using ActionDescriptions = QMap<QString, ActionDescription>;

QDBusArgument &operator<<(QDBusArgument &argument, const ActionDescription &d);
const QDBusArgument &operator>>(const QDBusArgument &argument, ActionDescription &d);

// Exported as it is (every public slot is a D-Bus method), so that it is
// the D-Bus context of the calls and can answer with an error.
class Actions : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.gtk.Actions")
    Q_CLASSINFO("D-Bus Introspection",
        "<interface name=\"org.gtk.Actions\">"
        "<method name=\"List\"><arg type=\"as\" name=\"list\" direction=\"out\"/></method>"
        "<method name=\"Describe\">"
        "<arg type=\"s\" name=\"action_name\" direction=\"in\"/>"
        "<arg type=\"(bgav)\" name=\"description\" direction=\"out\"/>"
        "<annotation name=\"org.qtproject.QtDBus.QtTypeName.Out0\" value=\"omacam::ActionDescription\"/>"
        "</method>"
        "<method name=\"DescribeAll\">"
        "<arg type=\"a{s(bgav)}\" name=\"descriptions\" direction=\"out\"/>"
        "<annotation name=\"org.qtproject.QtDBus.QtTypeName.Out0\" value=\"omacam::ActionDescriptions\"/>"
        "</method>"
        "<method name=\"Activate\">"
        "<arg type=\"s\" name=\"action_name\" direction=\"in\"/>"
        "<arg type=\"av\" name=\"parameter\" direction=\"in\"/>"
        "<arg type=\"a{sv}\" name=\"platform_data\" direction=\"in\"/>"
        "<annotation name=\"org.qtproject.QtDBus.QtTypeName.In2\" value=\"QVariantMap\"/>"
        "</method>"
        "<method name=\"SetState\">"
        "<arg type=\"s\" name=\"action_name\" direction=\"in\"/>"
        "<arg type=\"v\" name=\"value\" direction=\"in\"/>"
        "<arg type=\"a{sv}\" name=\"platform_data\" direction=\"in\"/>"
        "<annotation name=\"org.qtproject.QtDBus.QtTypeName.In2\" value=\"QVariantMap\"/>"
        "</method>"
        "<signal name=\"Changed\">"
        "<arg type=\"as\" name=\"removals\"/>"
        "<arg type=\"a{sb}\" name=\"enable_changes\"/>"
        "<arg type=\"a{sv}\" name=\"state_changes\"/>"
        "<arg type=\"a{s(bgav)}\" name=\"additions\"/>"
        "</signal>"
        "</interface>")
public:
    explicit Actions(Controller *controller, QObject *parent = nullptr);
    // Claims the bus names and exports the actions; false without a session bus.
    bool publish();

public Q_SLOTS:
    QStringList List();
    omacam::ActionDescription Describe(const QString &action_name);
    omacam::ActionDescriptions DescribeAll();
    void Activate(const QString &action_name, const QVariantList &parameter, const QVariantMap &platform_data);
    void SetState(const QString &action_name, const QDBusVariant &value, const QVariantMap &platform_data);

private:
    void fail(const QString &message);
    Controller *m_controller;
};

// The parameter a script passed (the av's first value), as a string.
QString firstString(const QVariantList &parameter);

} // namespace omacam

Q_DECLARE_METATYPE(omacam::ActionDescription)
