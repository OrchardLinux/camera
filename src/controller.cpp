#include "controller.h"

#include "core/photos.h"

#include <QCameraFormat>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTransform>
#include <QVideoFrameFormat>

#include <cstdio>

namespace omacam {

namespace {

// The first frames are dark while the firmware's auto exposure settles.
constexpr int StillSettleMs = 800;
constexpr int StillTimeoutMs = 8000;

void log(const QString &text)
{
    fprintf(stderr, "omacam: %s\n", qPrintable(text));
    fflush(stderr);
}

PixelFormat fromQt(QVideoFrameFormat::PixelFormat f)
{
    switch (f) {
    case QVideoFrameFormat::Format_NV12: return PixelFormat::NV12;
    case QVideoFrameFormat::Format_YUYV: return PixelFormat::YUYV;
    default: return PixelFormat::Other;
    }
}

const char *name(PixelFormat f)
{
    return f == PixelFormat::NV12 ? "NV12" : f == PixelFormat::YUYV ? "YUYV" : "other";
}

CameraInfo infoFor(const QCameraDevice &device)
{
    CameraInfo info;
    info.id = QString::fromLocal8Bit(device.id());
    info.card = device.description();
    for (const QCameraFormat &f : device.videoFormats()) {
        const Mode m{fromQt(f.pixelFormat()), f.resolution()};
        if (!info.modes.contains(m))
            info.modes.append(m);
    }
    return info;
}

// Saves the frame as an upright JPEG (in a pool thread). Returns the error.
QString saveStill(QVideoFrame frame, int rotation, const QString &path, QSize *size)
{
    QImage image;
    if (!frame.map(QVideoFrame::ReadOnly))
        return QStringLiteral("cannot read the frame");
    const auto format = frame.surfaceFormat().pixelFormat();
    if (format == QVideoFrameFormat::Format_NV12 || format == QVideoFrameFormat::Format_YUYV) {
        YuvFrame yuv;
        yuv.format = format == QVideoFrameFormat::Format_NV12 ? YuvFrame::NV12 : YuvFrame::YUYV;
        yuv.width = frame.width();
        yuv.height = frame.height();
        yuv.y = frame.bits(0);
        yuv.yStride = frame.bytesPerLine(0);
        if (yuv.format == YuvFrame::NV12) {
            yuv.uv = frame.bits(1);
            yuv.uvStride = frame.bytesPerLine(1);
        }
        image = toUprightImage(yuv, rotation);
        frame.unmap();
    } else {
        // Not from a V4L2 camera of this app's formats (another platform's).
        frame.unmap();
        image = frame.toImage();
        if (rotation && !image.isNull())
            image = image.transformed(QTransform().rotate(rotation));
    }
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

Controller::Controller(bool demo, QObject *parent)
    : QObject(parent)
    , m_demo(demo)
{
    m_stillTimeout.setSingleShot(true);
    m_stillTimeout.setInterval(StillTimeoutMs);
    connect(&m_stillTimeout, &QTimer::timeout, this, [this] {
        if (m_stillPending)
            finishStill({}, {}, QStringLiteral("no frame from the camera"));
    });
    m_logFps = qEnvironmentVariableIntValue("OMACAM_FPS") == 1;
    connect(&m_devices, &QMediaDevices::videoInputsChanged, this, &Controller::refresh);
    const QString latest = latestPhoto(picturesDirectory());
    if (!latest.isEmpty())
        m_lastPhoto = QUrl::fromLocalFile(latest);
    if (!m_demo)
        refresh();
    m_ready = true;
}

Controller::~Controller()
{
    m_session.setCamera(nullptr);
    m_camera.reset();
}

bool Controller::canSwitch() const
{
    return m_demo || (m_lenses.front >= 0 && m_lenses.back >= 0);
}

bool Controller::hasTele() const
{
    return m_demo || m_lenses.tele >= 0;
}

bool Controller::tele() const
{
    return m_demo ? m_demoTele : (m_current >= 0 && m_current == m_lenses.tele);
}

bool Controller::front() const
{
    return m_demo ? m_demoFront : (m_current >= 0 && m_current == m_lenses.front);
}

int Controller::rotation() const
{
    return m_current >= 0 ? m_cameras[m_current].rotation() : 0;
}

bool Controller::mirrored() const
{
    return m_current >= 0 && m_cameras[m_current].mirrored();
}

void Controller::refresh()
{
    const QList<QCameraDevice> devices = QMediaDevices::videoInputs();
    QList<CameraInfo> candidates;
    for (const QCameraDevice &d : devices)
        candidates.append(infoFor(d));
    const QList<CameraInfo> usable = usableCameras(candidates);
    QList<QCameraDevice> qt;
    for (const CameraInfo &c : usable) {
        for (const QCameraDevice &d : devices) {
            if (QString::fromLocal8Bit(d.id()) == c.id) {
                qt.append(d);
                break;
            }
        }
    }
    const QString currentId = m_current >= 0 ? m_cameras[m_current].id : QString();
    m_cameras = usable;
    m_qtCameras = qt;
    m_lenses = pickLenses(m_cameras);
    QStringList names;
    for (const CameraInfo &c : std::as_const(m_cameras))
        names.append(QStringLiteral("%1=%2 (turn %3, %4)").arg(shortLabel(c.card), c.id).arg(c.rotation())
                         .arg(c.front() ? QStringLiteral("front") : QStringLiteral("back")));
    log(QStringLiteral("cameras: %1").arg(names.isEmpty() ? QStringLiteral("none") : names.join(QLatin1String(", "))));
    // A node that could not be opened (no permission, busy) is no camera to
    // Qt: say why, as John Beatty's app did.
    for (const QString &problem : unopenableNodes())
        log(problem);

    int next = -1;
    for (int i = 0; i < m_cameras.size(); ++i) {
        if (m_cameras[i].id == currentId)
            next = i;
    }
    if (next >= 0 && m_camera) {
        // The camera that streams is still there: keep it streaming.
        m_current = next;
        Q_EMIT changed();
        return;
    }
    if (next < 0)
        next = m_lenses.back >= 0 ? m_lenses.back : m_lenses.front;
    m_current = -2; // (re)start whatever select() is given
    select(next);
}

QCameraFormat Controller::qtFormat(const Mode &mode) const
{
    QCameraFormat best;
    if (m_current < 0)
        return best;
    for (const QCameraFormat &f : m_qtCameras[m_current].videoFormats()) {
        if (fromQt(f.pixelFormat()) == mode.format && f.resolution() == mode.size
            && (best.isNull() || f.maxFrameRate() > best.maxFrameRate()))
            best = f;
    }
    return best;
}

void Controller::select(int index)
{
    if (index == m_current)
        return;
    if (m_stillPending)
        finishStill({}, {}, QStringLiteral("the camera changed"));
    // One camera streams at a time: an ISP serves one at once, so the old one
    // stops and closes before the next opens.
    m_session.setCamera(nullptr);
    m_camera.reset();
    m_current = index >= 0 && index < m_cameras.size() ? index : -1;
    if (m_current >= 0) {
        const CameraInfo &info = m_cameras[m_current];
        m_preview = *previewMode(info.modes);
        m_camera = std::make_unique<QCamera>(m_qtCameras[m_current]);
        const QCameraFormat format = qtFormat(m_preview);
        if (!format.isNull())
            m_camera->setCameraFormat(format);
        connect(m_camera.get(), &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &text) {
            log(QStringLiteral("camera error: %1").arg(text));
            Q_EMIT toast(text.isEmpty() ? QStringLiteral("The camera stopped") : text);
            if (m_stillPending)
                finishStill({}, {}, text);
        });
        m_session.setCamera(m_camera.get());
        log(QStringLiteral("%1 (%2): %3x%4 %5").arg(info.card, info.id).arg(m_preview.size.width())
                .arg(m_preview.size.height()).arg(QLatin1String(name(m_preview.format))));
        m_camera->start();
    }
    Q_EMIT changed();
}

void Controller::attach(QObject *videoOutput)
{
    if (m_sink)
        disconnect(m_sink, nullptr, this, nullptr);
    m_output = videoOutput;
    m_session.setVideoOutput(videoOutput);
    m_sink = videoOutput ? videoOutput->property("videoSink").value<QVideoSink *>() : nullptr;
    if (m_sink)
        connect(m_sink, &QVideoSink::videoFrameChanged, this, &Controller::onFrame);
}

void Controller::switchCamera()
{
    if (m_demo) {
        m_demoFront = !m_demoFront;
        Q_EMIT changed();
        return;
    }
    if (!canSwitch() || m_busy)
        return;
    select(front() ? m_lenses.back : m_lenses.front);
}

bool Controller::chooseCamera(const QString &name)
{
    const int index = findCamera(m_cameras, name);
    if (index < 0)
        return false;
    if (!m_busy)
        select(index);
    return true;
}

void Controller::toggleLens()
{
    if (m_demo) {
        m_demoTele = !m_demoTele;
        Q_EMIT changed();
        return;
    }
    if (!hasTele() || m_busy || front())
        return;
    select(tele() ? m_lenses.back : m_lenses.tele);
}

void Controller::takePhoto()
{
    if (m_busy || m_current < 0 || !m_camera)
        return;
    const auto still = stillMode(m_cameras[m_current].modes, m_preview.format);
    if (!still)
        return;
    m_busy = true;
    Q_EMIT busyChanged();
    m_still = *still;
    m_stillPending = true;
    m_stillSwitched = !(m_still == m_preview);
    m_stillSince.invalidate();
    if (m_stillSwitched) {
        const QCameraFormat format = qtFormat(m_still);
        if (format.isNull()) {
            m_still = m_preview;
            m_stillSwitched = false;
        } else {
            m_camera->setCameraFormat(format);
        }
    }
    m_stillTimeout.start();
}

void Controller::onFrame(const QVideoFrame &frame)
{
    if (!frame.isValid())
        return;
    if (!m_seenFrame) {
        m_seenFrame = true;
        log(QStringLiteral("first frame: %1x%2").arg(frame.width()).arg(frame.height()));
        Q_EMIT firstFrame();
    }
    if (m_logFps) {
        if (!m_fpsSince.isValid())
            m_fpsSince.start();
        ++m_frames;
        if (m_fpsSince.elapsed() >= 1000) {
            log(QStringLiteral("%1: %2 fps").arg(m_current >= 0 ? cameraNames().value(m_current) : QString())
                    .arg(m_frames * 1000.0 / m_fpsSince.elapsed(), 0, 'f', 1));
            m_frames = 0;
            m_fpsSince.restart();
        }
    }
    if (!m_stillPending || frame.size() != m_still.size)
        return;
    if (m_stillSwitched) {
        if (!m_stillSince.isValid())
            m_stillSince.start();
        if (m_stillSince.elapsed() < StillSettleMs)
            return;
    }
    m_stillPending = false;
    m_stillTimeout.stop();
    restorePreview();
    const int turn = m_cameras[m_current].rotation();
    const QString path = stillPath(picturesDirectory());
    QPointer<Controller> self(this);
    QThreadPool::globalInstance()->start([self, frame, turn, path] {
        QSize size;
        const QString error = saveStill(frame, turn, path, &size);
        QMetaObject::invokeMethod(
            qApp, [self, path, size, error] {
                if (self)
                    self->finishStill(path, size, error);
            },
            Qt::QueuedConnection);
    });
}

void Controller::restorePreview()
{
    if (!m_stillSwitched)
        return;
    m_stillSwitched = false;
    // Never from inside Qt's frame delivery: changing the format there stops
    // the stream and frees the buffers Qt's V4L2 camera is about to queue
    // again once the frame has been handed out (a use after free). From the
    // event loop instead, after that delivery has returned.
    QPointer<QCamera> camera(m_camera.get());
    const QCameraFormat format = qtFormat(m_preview);
    QMetaObject::invokeMethod(
        this, [camera, format] {
            if (camera && !format.isNull())
                camera->setCameraFormat(format);
        },
        Qt::QueuedConnection);
}

void Controller::finishStill(const QString &path, QSize size, const QString &error)
{
    if (m_stillPending) {
        m_stillPending = false;
        m_stillTimeout.stop();
        restorePreview();
    }
    if (error.isEmpty() && !path.isEmpty()) {
        log(QStringLiteral("saved %1 (%2x%3)").arg(path).arg(size.width()).arg(size.height()));
        setLastPhoto(path);
        Q_EMIT photoSaved(path, size);
    } else {
        log(QStringLiteral("photo failed: %1").arg(error));
        Q_EMIT toast(QStringLiteral("Couldn't take the photo"));
        Q_EMIT photoFailed(error);
    }
    m_busy = false;
    Q_EMIT busyChanged();
}

void Controller::setLastPhoto(const QString &path)
{
    m_lastPhoto = QUrl::fromLocalFile(path);
    Q_EMIT lastPhotoChanged();
}

void Controller::openLastPhoto()
{
    if (!m_lastPhoto.isLocalFile() || !QFileInfo::exists(m_lastPhoto.toLocalFile()))
        return;
    // Only where an image viewer is the default for JPEG.
    const QString xdgMime = QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
    const QString xdgOpen = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
    if (xdgMime.isEmpty() || xdgOpen.isEmpty())
        return;
    QProcess query;
    query.start(xdgMime, {QStringLiteral("query"), QStringLiteral("default"), QStringLiteral("image/jpeg")});
    if (!query.waitForFinished(2000) || query.readAllStandardOutput().trimmed().isEmpty()) {
        query.kill();
        return;
    }
    QProcess::startDetached(xdgOpen, {m_lastPhoto.toLocalFile()});
}

} // namespace omacam
