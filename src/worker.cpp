#include "worker.h"

#include "core/photos.h"

#include <QCamera>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QMediaCaptureSession>
#include <QMetaObject>
#include <QThreadPool>
#include <QTransform>
#include <QVideoFrameFormat>

namespace omacam {

namespace {

// The first frames in a new mode are dark while auto exposure settles.
constexpr int StillSettleMs = 800;

bool toYuv(const QVideoFrame &frame, YuvFrame *yuv)
{
    const auto format = frame.surfaceFormat().pixelFormat();
    if (format != QVideoFrameFormat::Format_NV12 && format != QVideoFrameFormat::Format_YUYV)
        return false;
    yuv->format = format == QVideoFrameFormat::Format_NV12 ? YuvFrame::NV12 : YuvFrame::YUYV;
    yuv->width = frame.width();
    yuv->height = frame.height();
    yuv->y = frame.bits(0);
    yuv->yStride = frame.bytesPerLine(0);
    if (yuv->format == YuvFrame::NV12) {
        yuv->uv = frame.bits(1);
        yuv->uvStride = frame.bytesPerLine(1);
    }
    return true;
}

// FRAME as a picture turned ROTATION degrees, cropped/scaled to TARGET when valid.
QImage picture(QVideoFrame frame, int rotation, QSize target)
{
    if (!frame.map(QVideoFrame::ReadOnly))
        return {};
    YuvFrame yuv;
    QImage image;
    if (toYuv(frame, &yuv)) {
        image = target.isValid() ? toUprightImage(yuv, rotation, target) : toUprightImage(yuv, rotation, 1);
        frame.unmap();
    } else {
        // Not one of this app's V4L2 formats (another platform's camera).
        frame.unmap();
        image = frame.toImage();
        if (!image.isNull() && rotation)
            image = image.transformed(QTransform().rotate(rotation));
        if (!image.isNull() && target.isValid() && (image.width() > target.width() || image.height() > target.height()))
            image = image.scaled(target, Qt::KeepAspectRatioByExpanding, Qt::FastTransformation);
    }
    return image;
}

QString saveStill(const QVideoFrame &frame, int rotation, const QString &path, QSize *size)
{
    const QImage image = picture(frame, rotation, {});
    if (image.isNull())
        return QStringLiteral("cannot convert the frame");
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return QStringLiteral("cannot make %1").arg(QFileInfo(path).absolutePath());
    QImageWriter writer(path, "jpeg");
    writer.setQuality(92);
    if (!writer.write(image))
        return writer.errorString();
    *size = image.size();
    return {};
}

} // namespace

CameraWorker::CameraWorker(QObject *parent)
    : QObject(parent)
{
    connect(&m_sink, &QVideoSink::videoFrameChanged, this, &CameraWorker::onFrame);
}

CameraWorker::~CameraWorker() = default;

void CameraWorker::setOutput(QVideoSink *sink)
{
    QMutexLocker lock(&m_lock);
    m_output = sink;
}

void CameraWorker::setSoftware(bool on, int rotation, QSize targetSize)
{
    QMutexLocker lock(&m_lock);
    m_software = on;
    m_liveRotation = rotation;
    m_liveTarget = targetSize;
}

void CameraWorker::open(int token, const QCameraDevice &device, const QCameraFormat &preview)
{
    if (m_stillPending)
        finishStill(QStringLiteral("the camera changed"));
    // One camera streams at a time: an ISP serves one at once, so the old one
    // stops and closes before the next opens.
    close();
    m_token = token;
    m_seenFrame = false;
    m_preview = preview;
    if (device.isNull())
        return;
    m_session = std::make_unique<QMediaCaptureSession>();
    m_camera = std::make_unique<QCamera>(device);
    if (!preview.isNull())
        m_camera->setCameraFormat(preview);
    connect(m_camera.get(), &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &text) {
        Q_EMIT failed(m_token, text);
        if (m_stillPending)
            finishStill(text);
    });
    m_session->setCamera(m_camera.get());
    m_session->setVideoSink(&m_sink);
    m_camera->start();
}

void CameraWorker::close()
{
    if (m_session) {
        m_session->setCamera(nullptr);
        m_session->setVideoSink(nullptr);
    }
    m_camera.reset();
    m_session.reset();
    QMutexLocker lock(&m_lock);
    if (m_output)
        m_output->setVideoFrame({});
}

void CameraWorker::takeStill(int token, const QCameraFormat &still, QSize stillSize, int rotation, const QString &path)
{
    if (!m_camera || m_stillPending) {
        Q_EMIT stillDone(token, {}, {}, QStringLiteral("no camera"));
        return;
    }
    m_stillPending = true;
    m_stillToken = token;
    m_stillRotation = rotation;
    m_stillPath = path;
    m_stillSize = stillSize;
    m_stillSince.invalidate();
    m_stillSwitched = !still.isNull() && !(still == m_preview);
    if (m_stillSwitched)
        m_camera->setCameraFormat(still);
    else
        m_stillSize = m_preview.isNull() ? QSize() : m_preview.resolution();
}

void CameraWorker::onFrame(const QVideoFrame &frame)
{
    if (!frame.isValid())
        return;
    if (!m_seenFrame) {
        m_seenFrame = true;
        Q_EMIT firstFrame(m_token, frame.size());
    }
    if (m_logFps) {
        if (!m_fpsSince.isValid())
            m_fpsSince.start();
        ++m_frames;
        if (m_fpsSince.elapsed() >= 1000) {
            Q_EMIT fps(m_frames * 1000.0 / m_fpsSince.elapsed());
            m_frames = 0;
            m_fpsSince.restart();
        }
    }

    // The live picture: the newest frame only.
    {
        QMutexLocker lock(&m_lock);
        if (m_software) {
            if (!m_converting.exchange(true)) {
                const int rotation = m_liveRotation;
                const QSize target = m_liveTarget;
                // The worker outlives the pool's work (Controller waits for it).
                CameraWorker *self = this;
                QThreadPool::globalInstance()->start([self, frame, rotation, target] {
                    const QImage image = picture(frame, rotation, target);
                    Q_EMIT self->liveImage(image);
                    self->m_converting = false;
                });
            }
        } else if (m_output) {
            m_output->setVideoFrame(frame);
        }
    }

    if (!m_stillPending || (m_stillSize.isValid() && frame.size() != m_stillSize))
        return;
    if (m_stillSwitched) {
        if (!m_stillSince.isValid())
            m_stillSince.start();
        if (m_stillSince.elapsed() < StillSettleMs)
            return;
    }
    m_stillPending = false;
    restorePreview();
    const int token = m_stillToken, rotation = m_stillRotation;
    const QString path = m_stillPath;
    CameraWorker *self = this;
    QThreadPool::globalInstance()->start([self, frame, rotation, path, token] {
        QSize size;
        const QString error = saveStill(frame, rotation, path, &size);
        Q_EMIT self->stillDone(token, error.isEmpty() ? path : QString(), size, error);
    });
}

void CameraWorker::restorePreview()
{
    if (!m_stillSwitched)
        return;
    m_stillSwitched = false;
    // Never from inside Qt's frame delivery: changing the format there stops
    // the stream and frees the buffers Qt's V4L2 camera is about to queue
    // again once the frame has been handed out. From the event loop instead.
    QPointer<QCamera> camera(m_camera.get());
    const QCameraFormat format = m_preview;
    QMetaObject::invokeMethod(
        this, [camera, format] {
            if (camera && !format.isNull())
                camera->setCameraFormat(format);
        },
        Qt::QueuedConnection);
}

void CameraWorker::finishStill(const QString &error)
{
    m_stillPending = false;
    restorePreview();
    Q_EMIT stillDone(m_stillToken, {}, {}, error);
}

} // namespace omacam
