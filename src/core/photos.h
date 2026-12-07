// Photos: where they go, what they are called, and how a camera frame
// becomes an upright picture.
#pragma once

#include <QDateTime>
#include <QImage>
#include <QString>

namespace omacam {

// Pictures (the XDG pictures directory), or ~/Pictures.
QString picturesDirectory();

// DIRECTORY/"Photo YYYY-MM-DD HH.MM.SS.jpg", or "... 2.jpg" and so on when
// that name is taken.
QString stillPath(const QString &directory, const QDateTime &when = QDateTime::currentDateTime());

// The newest photo this app saved in DIRECTORY, or an empty string.
QString latestPhoto(const QString &directory);

// One NV12 (luma plane, then interleaved CbCr at half height) or YUYV frame,
// with rows STRIDE bytes apart (padding at the end of each row is skipped).
struct YuvFrame
{
    enum Format { NV12, YUYV } format = NV12;
    int width = 0, height = 0;
    const uchar *y = nullptr; // NV12 luma, or the YUYV plane
    int yStride = 0;
    const uchar *uv = nullptr; // NV12 chroma
    int uvStride = 0;
};

// The frame in RGB, turned ROTATION degrees clockwise (0, 90, 180, 270) in
// the same pass. BT.601 limited range, as libswscale's default, which John
// Beatty's app used. Never mirrored: photos are what the camera saw.
QImage toUprightImage(const YuvFrame &frame, int rotation);

} // namespace omacam
