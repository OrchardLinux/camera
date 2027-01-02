// Joining a network, against a stand-in for NetworkManager on the session bus.
#include "fake_nm.h"
#include "wifijoin.h"

#include <QDBusMetaType>
#include <QTest>
#include <QThread>

#include <memory>

using namespace omacam;

namespace {

const QString Service = QStringLiteral("org.orchardlinux.camera.TestNetworkManager");

} // namespace

class WifiJoinTest : public QObject
{
    Q_OBJECT
    FakeManager m_fake;

    bool join(const WifiNetwork &network, int timeoutMs = 5000)
    {
        bool result = false;
        std::atomic_bool cancel{false};
        const std::unique_ptr<QThread> thread(QThread::create([&] {
            result = joinWifi(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "client"), network, cancel,
                              timeoutMs, Service);
        }));
        thread->start();
        [&] { QTRY_VERIFY_WITH_TIMEOUT(thread->isFinished(), 20000); }();
        thread->wait();
        return result;
    }

private Q_SLOTS:
    void initTestCase()
    {
        qDBusRegisterMetaType<Settings>();
        QDBusConnection server = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "server");
        if (!server.isConnected())
            QSKIP("no session bus");
        QVERIFY(server.registerService(Service));
        QVERIFY(server.registerVirtualObject(Root, &m_fake, QDBusConnection::SubPath));
    }

    void init()
    {
        m_fake.state = 2;
        m_fake.savedPsk.clear();
        m_fake.calls.clear();
        m_fake.added.clear();
    }

    void what_can_be_joined()
    {
        QVERIFY(canJoin(parseWifi("WIFI:T:WPA;S:Home;P:12345678;;")));
        QVERIFY(canJoin(parseWifi("WIFI:T:SAE;S:Home;P:1;;")));
        QVERIFY(canJoin(parseWifi("WIFI:T:nopass;S:Home;;")));
        for (const char *text : {"WIFI:T:WEP;S:Home;P:abcde;;", "WIFI:T:WPA2-EAP;S:Home;P:12345678;;",
                                 "WIFI:T:WPA;S:Home;;", "WIFI:T:WPA;S:Home;P:short;;", "WIFI:T:WPA;P:12345678;;",
                                 "WIFI:T:XYZ;S:Home;P:12345678;;", "WIFI:"}) {
            QVERIFY2(!canJoin(parseWifi(text)), text);
            QVERIFY2(!joinRefusal(parseWifi(text)).isEmpty(), text);
        }
    }

    void joinsAHiddenNetwork()
    {
        QVERIFY(join(parseWifi(QString::fromUtf8("WIFI:T:WPA;S:Café;P:pass\\;word;H:true;;"))));
        QCOMPARE(m_fake.calls, QStringList{"AddAndActivateConnection"});
        QCOMPARE(m_fake.added["802-11-wireless"]["ssid"].toByteArray(), QString::fromUtf8("Café").toUtf8());
        QCOMPARE(m_fake.added["802-11-wireless"]["hidden"].toBool(), true);
        QCOMPARE(m_fake.added["802-11-wireless-security"]["psk"].toString(), QStringLiteral("pass;word"));
    }

    void anOpenNetworkHasNoSecurity()
    {
        QVERIFY(join(parseWifi("WIFI:T:nopass;S:Home;;")));
        QVERIFY(!m_fake.added.contains("802-11-wireless-security"));
    }

    void aFailedJoinLeavesNoProfile()
    {
        m_fake.state = 4;
        QVERIFY(!join(parseWifi("WIFI:T:WPA;S:Home;P:wrong-one;;")));
        QCOMPARE(m_fake.calls, (QStringList{"AddAndActivateConnection", "Delete"}));
    }

    void aJoinThatNeverEndsFails()
    {
        m_fake.state = 1;
        QVERIFY(!join(parseWifi("WIFI:T:WPA;S:Home;P:12345678;;"), 600));
        QCOMPARE(m_fake.calls.last(), QStringLiteral("Delete"));
    }

    void closingMidJoinRemovesTheNewProfile()
    {
        m_fake.state = 1;
        bool result = true;
        std::atomic_bool cancel{false};
        const std::unique_ptr<QThread> thread(QThread::create([&] {
            result = joinWifi(QDBusConnection::connectToBus(QDBusConnection::SessionBus, "client"),
                              parseWifi("WIFI:T:WPA;S:Home;P:12345678;;"), cancel, 30000, Service);
        }));
        thread->start();
        QTRY_VERIFY(m_fake.calls.contains("AddAndActivateConnection"));
        cancel = true;
        QTRY_VERIFY(thread->isFinished());
        QVERIFY(!result);
        QCOMPARE(m_fake.calls.last(), QStringLiteral("Delete"));
    }

    void aSavedProfileIsUsedAndNeverRemoved()
    {
        m_fake.savedPsk = "12345678";
        QVERIFY(join(parseWifi("WIFI:T:WPA;S:Home;P:12345678;;")));
        QCOMPARE(m_fake.calls, QStringList{"ActivateConnection"});
        m_fake.calls.clear();
        m_fake.state = 4;
        QVERIFY(!join(parseWifi("WIFI:T:WPA;S:Home;P:12345678;;")));
        QCOMPARE(m_fake.calls, QStringList{"ActivateConnection"});
    }
};

QTEST_GUILESS_MAIN(WifiJoinTest)
#include "tst_wifijoin.moc"
