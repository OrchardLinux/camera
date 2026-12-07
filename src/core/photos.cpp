#include "photos.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace omacam {

QString picturesDirectory()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (!dir.isEmpty() && dir != QDir::homePath())
        return dir;
    return QDir::homePath() + QLatin1String("/Pictures");
}

QString stillPath(const QString &directory, const QDateTime &when)
{
    const QString base = QDir(directory).filePath(when.toString(QStringLiteral("'Photo 'yyyy-MM-dd HH.mm.ss")));
    QString path = base + QLatin1String(".jpg");
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = QStringLiteral("%1 %2.jpg").arg(base).arg(n);
    return path;
}

QString latestPhoto(const QString &directory)
{
    const QFileInfoList files = QDir(directory).entryInfoList({QStringLiteral("Photo *.jpg")}, QDir::Files,
                                                             QDir::Time);
    return files.isEmpty() ? QString() : files.first().absoluteFilePath();
}

namespace {
inline quint32 rgb(int y, int u, int v)
{
    const int c = 298 * (y - 16), d = u - 128, e = v - 128;
    auto clamp = [](int x) { return x < 0 ? 0 : (x > 255 ? 255 : x); };
    const int r = clamp((c + 409 * e + 128) >> 8);
    const int g = clamp((c - 100 * d - 208 * e + 128) >> 8);
    const int b = clamp((c + 516 * d + 128) >> 8);
    return 0xff000000u | quint32(r) << 16 | quint32(g) << 8 | quint32(b);
}
} // namespace

QImage toUprightImage(const YuvFrame &f, int rotation, int step)
{
    step = qMax(1, step);
    const int w = f.width / step, h = f.height / step;
    if (w <= 0 || h <= 0 || !f.y || (f.format == YuvFrame::NV12 && !f.uv))
        return {};
    rotation = ((rotation % 360) + 360) % 360;
    const bool turned = rotation == 90 || rotation == 270;
    QImage image(turned ? h : w, turned ? w : h, QImage::Format_RGB32);
    if (image.isNull())
        return {};
    // Where output pixel (x, y), before the turn, lands: base + x * stepX +
    // y * stepY, in pixels of the destination (whose rows are exactly its
    // width apart).
    const qsizetype dw = image.width();
    qsizetype base = 0, stepX = 1, stepY = dw;
    switch (rotation) {
    case 90: base = h - 1; stepX = dw; stepY = -1; break;
    case 180: base = qsizetype(h - 1) * w + (w - 1); stepX = -1; stepY = -qsizetype(w); break;
    case 270: base = qsizetype(w - 1) * h; stepX = -qsizetype(h); stepY = 1; break;
    default: break;
    }
    Q_ASSERT(image.bytesPerLine() == dw * 4);
    quint32 *out = reinterpret_cast<quint32 *>(image.bits());
    for (int y = 0; y < h; ++y) {
        const int sy = y * step;
        quint32 *row = out + base + y * stepY;
        const uchar *luma = f.y + qsizetype(sy) * f.yStride;
        if (f.format == YuvFrame::NV12) {
            const uchar *chroma = f.uv + qsizetype(sy / 2) * f.uvStride;
            for (int x = 0; x < w; ++x) {
                const int sx = x * step, c = sx & ~1;
                row[x * stepX] = rgb(luma[sx], chroma[c], chroma[c + 1]);
            }
        } else {
            for (int x = 0; x < w; ++x) {
                const int sx = x * step;
                const uchar *pair = luma + (sx & ~1) * 2;
                row[x * stepX] = rgb(luma[sx * 2], pair[1], pair[3]);
            }
        }
    }
    return image;
}

} // namespace omacam
