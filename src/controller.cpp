#include "controller.h"

#include "core/orientation.h"
#include "core/photos.h"
#include "frameitem.h"
#include "worker.h"

#include <QCameraFormat>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QThreadPool>
#include <QVideoFrameFormat>
#include <QVideoSink>

#include <cstdio>

namespace omacam {

namespace {

// A camera that has sent no frame by then has not started.
constexpr int StartTimeoutMs = 6000;
// The worker gives up on a photo after 8 s without its frame; this is the
// window's own limit, should the worker not answer at all.
constexpr int PhotoTimeoutMs = 15000;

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

std::optional<QSize> sizeFromEnv(const char *name)
{
    const QStringList parts = qEnvironmentVariable(name).split(QLatin1Char('x'));
    if (parts.size() != 2)
        return std::nullopt;
    const QSize s(parts[0].toInt(), parts[1].toInt());
    return s.isEmpty() ? std::nullopt : std::optional<QSize>(s);
}

} // namespace

Controller::Controller(bool demo, QObject *parent)
    : QObject(parent)
    , m_demo(demo)
{
    m_worker = new CameraWorker;
    m_worker->setLogFps(qEnvironmentVariableIntValue("OMACAM_FPS") == 1);
    m_worker->moveToThread(&m_thread);
    // The camera stops on its own thread as that thread ends.
    CameraWorker *worker = m_worker;
    connect(&m_thread, &QThread::finished, worker, [worker] { worker->close(); }, Qt::DirectConnection);
    connect(m_worker, &CameraWorker::firstFrame, this, &Controller::onFirstFrame);
    connect(m_worker, &CameraWorker::failed, this, &Controller::onFailed);
    connect(m_worker, &CameraWorker::stillDone, this, &Controller::onStillDone);
    connect(m_worker, &CameraWorker::fps, this, [this](double perSecond) {
        log(QStringLiteral("%1: %2 fps").arg(m_current >= 0 ? cameraNames().value(m_current) : QString())
                .arg(perSecond, 0, 'f', 1));
    });
    connect(m_worker, &CameraWorker::liveImage, this, [this](const QImage &image) {
        if (auto *item = qobject_cast<FrameItem *>(m_frameItem.data()))
            item->setImage(image);
    });
    m_thread.setObjectName(QStringLiteral("camera"));
    m_thread.start();

    m_startTimeout.setSingleShot(true);
    m_startTimeout.setInterval(StartTimeoutMs);
    connect(&m_startTimeout, &QTimer::timeout, this, [this] {
        if (m_started || m_current < 0)
            return;
        log(QStringLiteral("%1 sent no frame in %2 s").arg(m_cameras[m_current].id).arg(StartTimeoutMs / 1000));
        Q_EMIT toast(QStringLiteral("The camera didn't start"));
    });
    m_photoTimeout.setSingleShot(true);
    m_photoTimeout.setInterval(PhotoTimeoutMs);
    connect(&m_photoTimeout, &QTimer::timeout, this, [this] {
        if (!m_busy)
            return;
        log(QStringLiteral("photo failed: no answer from the camera"));
        Q_EMIT toast(QStringLiteral("Couldn't take the photo"));
        Q_EMIT photoFailed(QStringLiteral("no answer from the camera"));
        endPhoto();
    });

    m_panelPortrait = panelPortrait().value_or(true);
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        m_screen = screen;
        if (!panelPortrait()) {
            // No DRM or framebuffer to ask: the screen's physical size is
            // the panel's own, where the compositor says it.
            const QSizeF mm = screen->physicalSize();
            if (!mm.isEmpty() && mm.width() != mm.height())
                m_panelPortrait = mm.height() > mm.width();
        }
        connect(screen, &QScreen::orientationChanged, this, &Controller::updateRotation);
    }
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
    // Stop the camera on its thread (as the thread ends); never wait long
    // for it. A camera stuck in the kernel is left to the process's exit.
    m_thread.quit();
    if (!m_thread.wait(3000)) {
        log(QStringLiteral("the camera did not stop in 3 s"));
        return;
    }
    QThreadPool::globalInstance()->waitForDone(3000);
    delete m_worker;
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
    // On the CPU path the pictures come turned already.
    return m_software ? 0 : m_rotation;
}

bool Controller::mirrored() const
{
    return m_current >= 0 && m_cameras[m_current].mirrored();
}

QSize Controller::previewTargetSize() const
{
    if (const auto s = sizeFromEnv("OMACAM_PREVIEW"))
        return *s;
    return previewTarget(memoryKiB(), m_software);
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
        names.append(QStringLiteral("%1=%2 (sensor rotation %3, %4)").arg(shortLabel(c.card), c.id)
                         .arg(c.sensorRotation ? QString::number(*c.sensorRotation) : QStringLiteral("none"))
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
    if (next >= 0) {
        // The camera that streams is still there: keep it streaming.
        m_current = next;
        Q_EMIT changed();
        return;
    }
    next = m_lenses.back >= 0 ? m_lenses.back : m_lenses.front;
    m_current = -2; // (re)start whatever select() is given
    select(next);
}

QCameraFormat Controller::qtFormat(int camera, const Mode &mode) const
{
    QCameraFormat best;
    if (camera < 0 || camera >= m_qtCameras.size())
        return best;
    for (const QCameraFormat &f : m_qtCameras[camera].videoFormats()) {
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
    if (m_busy) {
        Q_EMIT photoFailed(QStringLiteral("the camera changed"));
        endPhoto();
    }
    m_current = index >= 0 && index < m_cameras.size() ? index : -1;
    m_started = false;
    m_frameSize = {};
    const int token = ++m_token;
    if (!m_attached) {
        Q_EMIT changed(); // attach() opens it
        return;
    }
    QCameraDevice device;
    QCameraFormat format;
    if (m_current >= 0) {
        const CameraInfo &info = m_cameras[m_current];
        m_preview = *previewMode(info.modes, previewTargetSize());
        device = m_qtCameras[m_current];
        format = qtFormat(m_current, m_preview);
        log(QStringLiteral("%1 (%2): %3x%4 %5").arg(info.card, info.id).arg(m_preview.size.width())
                .arg(m_preview.size.height()).arg(QLatin1String(name(m_preview.format))));
        m_startTimeout.start();
    } else {
        m_startTimeout.stop();
    }
    updateRotation();
    CameraWorker *worker = m_worker;
    QMetaObject::invokeMethod(worker, [worker, token, device, format] { worker->open(token, device, format); },
                              Qt::QueuedConnection);
    Q_EMIT changed();
}

void Controller::updateRotation()
{
    int turn = 0;
    if (m_current >= 0) {
        const QSize frame = m_frameSize.isValid() ? m_frameSize : m_preview.size;
        const int device = deviceRotation(m_cameras[m_current], frame, m_panelPortrait);
        const int output = m_screen ? outputTransform(m_screen->orientation(), m_panelPortrait) : 0;
        turn = windowRotation(device, output);
    }
    const bool moved = turn != m_rotation;
    m_rotation = turn;
    if (m_software) {
        // Every STEP-th pixel, as long as the turned picture still covers the window.
        int step = 1;
        const QSize frame = m_frameSize.isValid() ? m_frameSize : m_preview.size;
        if (frame.isValid() && m_windowPixels.isValid()) {
            const bool turned = turn % 180 == 90;
            const QSize shown = turned ? frame.transposed() : frame;
            step = qMax(1, qMin(shown.width() / qMax(1, m_windowPixels.width()),
                                shown.height() / qMax(1, m_windowPixels.height())));
        }
        m_worker->setSoftware(true, turn, step);
    }
    if (moved)
        Q_EMIT changed();
}

void Controller::attach(QObject *videoOutput, QObject *frameItem)
{
    m_frameItem = frameItem;
    QQuickWindow *window = nullptr;
    if (auto *item = qobject_cast<QQuickItem *>(videoOutput))
        window = item->window();
    m_software = window && window->rendererInterface()
        && window->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
    if (window) {
        auto measure = [this, window] {
            m_windowPixels = window->size() * window->devicePixelRatio();
            updateRotation();
        };
        connect(window, &QWindow::widthChanged, this, measure);
        connect(window, &QWindow::heightChanged, this, measure);
        m_windowPixels = window->size() * window->devicePixelRatio();
    }
    log(QStringLiteral("drawing on the %1, %2 MB of memory").arg(m_software ? QStringLiteral("CPU") : QStringLiteral("GPU"))
            .arg(memoryKiB() / 1024));
    if (m_software)
        m_worker->setSoftware(true, m_rotation, 1);
    else
        m_worker->setOutput(videoOutput ? videoOutput->property("videoSink").value<QVideoSink *>() : nullptr);
    m_attached = true;
    if (!m_demo) {
        const int index = m_current;
        m_current = -2;
        select(index);
    }
}

void Controller::onFirstFrame(int token, QSize size)
{
    if (token != m_token)
        return;
    m_started = true;
    m_startTimeout.stop();
    log(QStringLiteral("first frame: %1x%2").arg(size.width()).arg(size.height()));
    m_frameSize = size;
    updateRotation();
    Q_EMIT firstFrame();
}

void Controller::onFailed(int token, const QString &text)
{
    if (token != m_token)
        return;
    log(QStringLiteral("camera error: %1").arg(text));
    Q_EMIT toast(text.isEmpty() ? QStringLiteral("The camera stopped") : text);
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
    if (m_busy || m_current < 0 || !m_started)
        return;
    const auto still = stillMode(m_cameras[m_current].modes, m_preview.format);
    if (!still)
        return;
    m_busy = true;
    m_photoToken = m_token;
    Q_EMIT busyChanged();
    m_photoTimeout.start();
    // Upright as the picture on the screen is: the sensor's turn and the
    // output's, so a photo taken in landscape is landscape.
    const int turn = m_rotation;
    const QCameraFormat format = qtFormat(m_current, *still);
    const QSize size = format.isNull() ? QSize() : still->size;
    const QString path = stillPath(picturesDirectory());
    const int token = m_token;
    CameraWorker *worker = m_worker;
    QMetaObject::invokeMethod(
        worker, [worker, token, format, size, turn, path] { worker->takeStill(token, format, size, turn, path); },
        Qt::QueuedConnection);
}

void Controller::onStillDone(int token, const QString &path, QSize size, const QString &error)
{
    if (!m_busy || token != m_photoToken)
        return;
    if (error.isEmpty() && !path.isEmpty()) {
        log(QStringLiteral("saved %1 (%2x%3)").arg(path).arg(size.width()).arg(size.height()));
        setLastPhoto(path);
        Q_EMIT photoSaved(path, size);
    } else {
        log(QStringLiteral("photo failed: %1").arg(error));
        Q_EMIT toast(QStringLiteral("Couldn't take the photo"));
        Q_EMIT photoFailed(error);
    }
    endPhoto();
}

void Controller::endPhoto()
{
    m_photoTimeout.stop();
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
    // Only where an image viewer is the default for JPEG; asked without
    // waiting for the answer.
    const QString xdgMime = QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
    const QString xdgOpen = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
    if (xdgMime.isEmpty() || xdgOpen.isEmpty())
        return;
    auto *query = new QProcess(this);
    const QString file = m_lastPhoto.toLocalFile();
    connect(query, &QProcess::finished, this, [query, xdgOpen, file] {
        if (!query->readAllStandardOutput().trimmed().isEmpty())
            QProcess::startDetached(xdgOpen, {file});
        query->deleteLater();
    });
    connect(query, &QProcess::errorOccurred, query, &QObject::deleteLater);
    QTimer::singleShot(3000, query, [query] { query->kill(); });
    query->start(xdgMime, {QStringLiteral("query"), QStringLiteral("default"), QStringLiteral("image/jpeg")});
}

} // namespace omacam
