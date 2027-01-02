// QR codes are read from camera frames, and what may be done with them.
#include "core/qr.h"

#include <QPainter>
#include <QTest>

#include <algorithm>
#include <vector>

using namespace omacam;

namespace {

QString fixture(const QString &name)
{
    return QFINDTESTDATA("qr/" + name + ".png");
}

const QString Link = QStringLiteral("https://example.com/menu?table=4");

// A 1440x1080 frame as a camera gives it, rows padded, with the code of
// tests/qr/NAME.png on a grey wall: turned, mirrored, or with a square in its
// middle covered (DAMAGE: the covered share of its side).
struct Frame
{
    std::vector<uchar> data;
    YuvFrame yuv;

    Frame(YuvFrame::Format format, const QString &name, int rotation = 0, bool mirrored = false,
          double damage = 0, int module = 0)
    {
        const int width = 1440, height = 1080;
        const int pixel = format == YuvFrame::YUYV ? 2 : 1;
        const int stride = width * pixel + 64;
        data.assign(size_t(stride) * (format == YuvFrame::YUYV ? height : height * 3 / 2), 128);
        yuv.format = format;
        yuv.width = width;
        yuv.height = height;
        yuv.y = data.data();
        yuv.yStride = stride;
        if (format == YuvFrame::NV12) {
            yuv.uv = data.data() + size_t(stride) * height;
            yuv.uvStride = stride;
        }
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                data[size_t(y) * stride + size_t(x) * pixel] = uchar(110 + (x + y) % 13);
        if (name.isEmpty())
            return;
        QImage code(fixture(name));
        Q_ASSERT(!code.isNull());
        if (mirrored)
            code = code.flipped(Qt::Horizontal);
        if (rotation) {
            const QImage turned = code.scaled(code.width() * 8, code.height() * 8)
                                      .transformed(QTransform().rotate(rotation));
            code = QImage(turned.size(), QImage::Format_RGB32);
            code.fill(Qt::white); // the corners a slanted code leaves
            QPainter(&code).drawImage(0, 0, turned);
        }
        const int size = 600;
        code = code.scaled(size, size);
        const int left = (width - size) / 2, top = (height - size) / 2;
        const int hole = int(size * damage);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const bool covered = qAbs(x - size * 3 / 5) < hole / 2 && qAbs(y - size * 3 / 5) < hole / 2;
                const uchar luma = covered ? 110 : qGray(code.pixel(x, y)) > 127 ? 235 : 16;
                data[size_t(top + y) * stride + size_t(left + x) * pixel] = luma;
            }
        }
    }
};

std::optional<QString> read(const Frame &frame, double aspect = 0)
{
    return decodeQr(reducedGrey(frame.yuv, aspect));
}

} // namespace

class QrTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void frames_data()
    {
        QTest::addColumn<int>("format");
        QTest::newRow("NV12") << int(YuvFrame::NV12);
        QTest::newRow("YUYV") << int(YuvFrame::YUYV);
    }

    void frames()
    {
        QFETCH(int, format);
        const auto f = YuvFrame::Format(format);
        for (int turn : {0, 90, 180, 270, 25}) {
            const auto text = read(Frame(f, QStringLiteral("link"), turn));
            QVERIFY2(text.has_value(), qPrintable(QString::number(turn)));
            QCOMPARE(*text, Link);
        }
        QCOMPARE(read(Frame(f, QStringLiteral("link"), 0, true)).value_or(QString()), Link);
        QVERIFY(!read(Frame(f, QString())));
        QCOMPARE(read(Frame(f, QStringLiteral("link"), 0, false, 0.15)).value_or(QString()), Link);
        QVERIFY(!read(Frame(f, QStringLiteral("link"), 0, false, 0.6)));
        QCOMPARE(read(Frame(f, QStringLiteral("long"))).value_or(QString()),
                 QStringLiteral("long content ").repeated(200));
    }

    void onlyWhatIsOnScreen()
    {
        // A code at the far left of a wide frame is outside its square.
        Frame frame(YuvFrame::NV12, QString());
        const QImage code(fixture(QStringLiteral("link")));
        const int size = code.width() * 4;
        const QImage big = code.scaled(size, size);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                frame.data[size_t(400 + y) * frame.yuv.yStride + size_t(x)] = qGray(big.pixel(x, y)) > 127 ? 235 : 16;
        QCOMPARE(read(frame).value_or(QString()), Link);
        QVERIFY(!read(frame, 1));
    }

    void reduced()
    {
        const Frame frame(YuvFrame::YUYV, QString());
        QCOMPARE(reducedGrey(frame.yuv).size, QSize(720, 540));
        QCOMPARE(reducedGrey(frame.yuv, 1).size, QSize(540, 540));
        QCOMPARE(reducedGrey(frame.yuv, 0.75).size, QSize(405, 540)); // neither side longer than 960
        QVERIFY(reducedGrey(YuvFrame{}).size.isEmpty());
        QVERIFY(!decodeQr({}));
    }

    void onlyWebLinksOpen()
    {
        for (const char *name : {"javascript", "file"}) {
            const auto text = read(Frame(YuvFrame::NV12, QLatin1String(name)));
            QVERIFY(text.has_value());
            QCOMPARE(qrContent(*text).kind, QrContent::Text);
            QVERIFY(qrContent(*text).url.isEmpty());
        }
        for (const char *text : {"ftp://example.com/", "intent://scan", "example.com", "https:example.com",
                                 "https://", "https://bank.example@evil.example/", "https://evil.example\\@bank.example/",
                                 "https://ex%61mple.com/", "https://example.com/a b", " https://example.com/",
                                 "https://example.com/\nhttps://other.example/", "https://exa\u202Emple.com/"}) {
            QVERIFY2(qrContent(QString::fromUtf8(text)).kind != QrContent::Link, text);
        }
    }

    void linksShowTheirWholeHost()
    {
        const QrContent link = qrContent(Link);
        QCOMPARE(link.kind, QrContent::Link);
        QCOMPARE(link.title, QStringLiteral("example.com"));
        QCOMPARE(link.detail, QStringLiteral("/menu?table=4"));
        const QString host = QStringLiteral("a-very-long-name.").repeated(8) + QStringLiteral("example");
        QCOMPARE(qrContent(QStringLiteral("HTTPS://") + host + QStringLiteral(":8443/")).title, host + QStringLiteral(":8443"));
        QVERIFY(qrContent(QStringLiteral("http://example.com")).detail.startsWith(QStringLiteral("Not secure")));
        // A name that only looks like another is shown in its ASCII form.
        QVERIFY(qrContent(QString::fromUtf8("https://\u0430pple.com/")).title.startsWith(QStringLiteral("xn--")));
    }

    void secretsAreNotShown()
    {
        const QString wifi = QStringLiteral("WIFI:T:WPA;S:Cafe\\;Guest;P:hunter2;;");
        const QrContent network = qrContent(wifi);
        QCOMPARE(network.kind, QrContent::Wifi);
        QCOMPARE(network.detail, QStringLiteral("Cafe;Guest"));
        QCOMPARE(network.copy, QStringLiteral("hunter2"));
        QCOMPARE(network.raw, wifi);
        const QrContent code = qrContent(QStringLiteral("otpauth://totp/me?secret=JBSWY3DP"));
        QCOMPARE(code.kind, QrContent::OneTimePassword);
        QVERIFY(!code.title.contains(QStringLiteral("JBSWY")) && code.detail.isEmpty());
    }

    void wifiCodes()
    {
        const WifiNetwork escaped = parseWifi(QStringLiteral("WIFI:S:a\\;b\\,c\\:d\\\"e\\\\f;T:WPA;P:p\\;\\\\\\\"w;H:true;;"));
        QCOMPARE(escaped.ssid, QStringLiteral("a;b,c:d\"e\\f"));
        QCOMPARE(escaped.password, QStringLiteral("p;\\\"w"));
        QCOMPARE(escaped.security, WifiNetwork::Wpa);
        QVERIFY(escaped.hidden);
        QCOMPARE(parseWifi(QStringLiteral("WIFI:T:SAE;S:\"quoted\";P:\\\"kept\\\";;")).ssid, QStringLiteral("quoted"));
        QCOMPARE(parseWifi(QStringLiteral("WIFI:T:SAE;S:x;P:\\\"kept\\\";;")).password, QStringLiteral("\"kept\""));
        QCOMPARE(parseWifi(QString::fromUtf8("WIFI:T:WPA;S:Café 東京;P:12345678;;")).ssid, QString::fromUtf8("Café 東京"));
        QCOMPARE(parseWifi(QStringLiteral("WIFI:T:WEP;S:x;P:abcde;;")).security, WifiNetwork::Wep);
        QCOMPARE(parseWifi(QStringLiteral("WIFI:T:WPA;S:x;E:PEAP;P:y;;")).security, WifiNetwork::Enterprise);
        const WifiNetwork open = parseWifi(QStringLiteral("WIFI:T:nopass;S:x;P:ignored;;"));
        QCOMPARE(open.security, WifiNetwork::Open);
        QVERIFY(open.password.isEmpty() && !open.hidden);
        QVERIFY(qrContent(QStringLiteral("WIFI:T:nopass;S:x;;")).copy.isEmpty());
        QVERIFY(qrContent(QStringLiteral("WIFI:T:WPA;S:x;;")).copy.isEmpty()); // no passphrase
        for (const char *broken : {"WIFI:", "WIFI:;;;", "WIFI:S", "WIFI:T:WPA;P", "WIFI:\\"}) {
            const QrContent content = qrContent(QLatin1String(broken));
            QCOMPARE(content.kind, QrContent::Wifi);
            QVERIFY2(content.copy.isEmpty() && content.wifi.ssid.isEmpty(), broken);
        }
    }

    void textIsPlainAndShort()
    {
        QCOMPARE(qrContent(QStringLiteral("a\nb\u202Ec\td")).title, QStringLiteral("a b c d"));
        const QrContent longText = qrContent(QStringLiteral("x").repeated(3000));
        QCOMPARE(longText.title.size(), 121);
        QCOMPARE(longText.copy.size(), 3000);
        QCOMPARE(qrContent(QStringLiteral("x").repeated(9000)).kind, QrContent::None);
        QCOMPARE(qrContent(QString()).kind, QrContent::None);
    }
};

QTEST_GUILESS_MAIN(QrTest)
#include "tst_qr.moc"
