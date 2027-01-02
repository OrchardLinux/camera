// QR codes in the live picture: the small grey picture that is searched, the
// search, and what a code's content may be used for.
//
// A code is untrusted: it is never logged or written to disk, only http and
// https addresses can be opened, and everything else can only be copied.
#pragma once

#include "photos.h"

#include <QByteArray>
#include <QSize>
#include <QString>
#include <QUrl>

#include <optional>

namespace omacam {

// The part of FRAME with the shape ASPECT (width / height, in the frame's own
// orientation; 0 for all of it), centred, as grey pixels: every n-th pixel and
// row, so that neither side is longer than MAXSIDE.
struct GreyImage
{
    QByteArray data; // tightly packed
    QSize size;
};
GreyImage reducedGrey(const YuvFrame &frame, double aspect = 0, int maxSide = 960);

// The content of a QR code in IMAGE. No other barcodes are looked for.
std::optional<QString> decodeQr(const GreyImage &image);

// A network from "WIFI:T:WPA;S:name;P:password;H:true;;".
struct WifiNetwork
{
    enum Security { Open, Wpa, Sae, Wep, Enterprise, Unknown };
    QString ssid, password; // the escapes undone
    Security security = Open;
    bool hidden = false;
};
WifiNetwork parseWifi(const QString &text);

struct QrContent
{
    enum Kind { None, Link, Text, Wifi, OneTimePassword } kind = None;
    QString raw;    // the whole code: tells one from another
    QString copy;   // what Copy puts on the clipboard; empty: no Copy
    QString title;  // a link's whole host name, else what is shown of the content
    QString detail; // a link's address after the host
    QUrl url;       // Link only
    WifiNetwork wifi; // Wifi only
};
QrContent qrContent(const QString &text);

} // namespace omacam
