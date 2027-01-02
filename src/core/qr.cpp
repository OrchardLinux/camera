#include "qr.h"

#include <ZXing/ReadBarcode.h>

#include <cmath>

namespace omacam {

namespace {

// More than the largest QR code holds.
constexpr qsizetype MaxContent = 8192;
constexpr qsizetype MaxLink = 2048;
constexpr qsizetype MaxShown = 120;

// TEXT on one line, without control or direction characters, and cut short.
QString shown(const QString &text)
{
    QString out;
    for (const QChar c : text.left(MaxShown * 4)) {
        const auto category = c.category();
        out += category == QChar::Other_Control || category == QChar::Other_Format
                || category == QChar::Separator_Line || category == QChar::Separator_Paragraph
            ? QLatin1Char(' ')
            : c;
    }
    out = out.simplified();
    if (out.size() > MaxShown) {
        qsizetype end = MaxShown;
        if (out[end - 1].isHighSurrogate())
            --end;
        out = out.left(end) + QChar(0x2026);
    }
    return out;
}

// A web address that is safe to hand to the browser, and whose host can be
// shown as it is: no user name before the host, nothing that browsers and
// QUrl could read differently, and international names in their ASCII form.
std::optional<QUrl> webAddress(const QString &text)
{
    if (text.size() > MaxLink
        || !(text.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
             || text.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)))
        return std::nullopt;
    for (const QChar c : text) {
        if (c.isSpace() || c == QLatin1Char('\\') || c.category() == QChar::Other_Control
            || c.category() == QChar::Other_Format)
            return std::nullopt;
    }
    const qsizetype start = text.indexOf(QLatin1String("//")) + 2;
    qsizetype end = start;
    while (end < text.size() && !QStringLiteral("/?#").contains(text[end]))
        ++end;
    const QStringView authority = QStringView(text).mid(start, end - start);
    if (authority.contains(QLatin1Char('@')) || authority.contains(QLatin1Char('%')))
        return std::nullopt;
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty())
        return std::nullopt;
    return url;
}

// A value in double quotes means the text between them.
QString unquoted(const QString &value, bool quoted)
{
    return quoted ? value.mid(1, value.size() - 2) : value;
}

} // namespace

WifiNetwork parseWifi(const QString &text)
{
    WifiNetwork out;
    QString type, field;
    bool enterprise = false, firstEscaped = false, lastEscaped = false;
    const auto take = [&] {
        const qsizetype colon = field.indexOf(QLatin1Char(':'));
        const QString key = field.left(qMax<qsizetype>(colon, 0)).toUpper();
        const QString value = field.mid(colon + 1);
        const bool quoted = value.size() >= 2 && value.startsWith(QLatin1Char('"'))
            && value.endsWith(QLatin1Char('"')) && !firstEscaped && !lastEscaped;
        if (key == QLatin1String("S"))
            out.ssid = unquoted(value, quoted);
        else if (key == QLatin1String("P"))
            out.password = unquoted(value, quoted);
        else if (key == QLatin1String("T"))
            type = value.toUpper();
        else if (key == QLatin1String("H"))
            out.hidden = value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
        else if (key == QLatin1String("E") || key == QLatin1String("PH2"))
            enterprise = true;
        field.clear();
        firstEscaped = lastEscaped = false;
    };
    for (qsizetype i = 5; i < text.size(); ++i) {
        if (text[i] == QLatin1Char('\\') && i + 1 < text.size()) {
            // The first and last character of a value: an escaped quote is
            // part of it, not a pair of quotes around it.
            if (field.size() == field.indexOf(QLatin1Char(':')) + 1)
                firstEscaped = true;
            field += text[++i];
            lastEscaped = true;
        } else if (text[i] == QLatin1Char(';')) {
            take();
        } else {
            field += text[i];
            lastEscaped = false;
        }
    }
    take();
    if (enterprise || type.contains(QLatin1String("EAP")))
        out.security = WifiNetwork::Enterprise;
    else if (type == QLatin1String("WPA") || type == QLatin1String("WPA2"))
        out.security = WifiNetwork::Wpa;
    else if (type == QLatin1String("SAE") || type == QLatin1String("WPA3"))
        out.security = WifiNetwork::Sae;
    else if (type == QLatin1String("WEP"))
        out.security = WifiNetwork::Wep;
    else if (type == QLatin1String("NOPASS") || (type.isEmpty() && out.password.isEmpty()))
        out.security = WifiNetwork::Open;
    else
        out.security = WifiNetwork::Unknown;
    if (out.security == WifiNetwork::Open)
        out.password.clear();
    return out;
}

GreyImage reducedGrey(const YuvFrame &frame, double aspect, int maxSide)
{
    GreyImage out;
    if (!frame.y || frame.width <= 0 || frame.height <= 0 || maxSide <= 0)
        return out;
    int width = frame.width, height = frame.height;
    if (aspect > 0) {
        if (width > height * aspect)
            width = qMax(1, int(std::lround(height * aspect)));
        else
            height = qMax(1, int(std::lround(width / aspect)));
    }
    const int left = (frame.width - width) / 2, top = (frame.height - height) / 2;
    const int step = qMax(1, (qMax(width, height) + maxSide - 1) / maxSide);
    // YUYV has a luma byte in every other place.
    const int pixel = frame.format == YuvFrame::YUYV ? 2 : 1;
    out.size = QSize(qMax(1, width / step), qMax(1, height / step));
    out.data = QByteArray(qsizetype(out.size.width()) * out.size.height(), Qt::Uninitialized);
    auto *to = reinterpret_cast<uchar *>(out.data.data());
    for (int y = 0; y < out.size.height(); ++y) {
        const uchar *from = frame.y + qsizetype(top + y * step) * frame.yStride + qsizetype(left) * pixel;
        for (int x = 0; x < out.size.width(); ++x)
            *to++ = from[qsizetype(x) * step * pixel];
    }
    return out;
}

std::optional<QString> decodeQr(const GreyImage &image)
{
    if (image.size.isEmpty() || image.data.size() < qsizetype(image.size.width()) * image.size.height())
        return std::nullopt;
    const ZXing::ImageView view(reinterpret_cast<const uint8_t *>(image.data.constData()), image.size.width(),
                                image.size.height(), ZXing::ImageFormat::Lum);
    const auto options = ZXing::ReaderOptions()
                             .setFormats(ZXing::BarcodeFormat::QRCodeModel2)
                             .setTextMode(ZXing::TextMode::Plain)
                             .setMaxNumberOfSymbols(1);
    const auto code = ZXing::ReadBarcode(view, options);
    if (!code.isValid())
        return std::nullopt;
    const std::string text = code.text();
    if (text.empty() || qsizetype(text.size()) > MaxContent)
        return std::nullopt;
    return QString::fromUtf8(text.data(), qsizetype(text.size()));
}

QrContent qrContent(const QString &text)
{
    QrContent out;
    if (text.isEmpty() || text.size() > MaxContent)
        return out;
    out.raw = out.copy = text;
    if (const auto url = webAddress(text)) {
        out.kind = QrContent::Link;
        out.url = *url;
        out.title = url->host(QUrl::FullyEncoded);
        if (url->port() >= 0)
            out.title += QLatin1Char(':') + QString::number(url->port());
        out.detail = shown(url->toString(QUrl::RemoveScheme | QUrl::RemoveAuthority | QUrl::FullyEncoded));
        if (out.detail == QLatin1String("/"))
            out.detail.clear();
        if (url->scheme() == QLatin1String("http"))
            out.detail = out.detail.isEmpty() ? QStringLiteral("Not secure (http)")
                                              : QStringLiteral("Not secure (http) ") + out.detail;
    } else if (text.startsWith(QLatin1String("WIFI:"), Qt::CaseInsensitive)) {
        // Never the password on the screen.
        out.kind = QrContent::Wifi;
        out.wifi = parseWifi(text);
        out.copy = out.wifi.password;
        out.title = QStringLiteral("Wi-Fi network");
        out.detail = shown(out.wifi.ssid);
    } else if (text.startsWith(QLatin1String("otpauth"), Qt::CaseInsensitive)) {
        out.kind = QrContent::OneTimePassword;
        out.title = QStringLiteral("Two-factor setup code");
    } else {
        out.kind = QrContent::Text;
        out.title = shown(text);
        if (out.title.isEmpty())
            out.title = QStringLiteral("QR code");
    }
    return out;
}

} // namespace omacam
