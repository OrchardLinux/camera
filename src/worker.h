// The camera, on its own thread. Opening, starting, switching and stopping a
// V4L2 camera are ioctls that can take seconds on an ISP (its firmware powers
// the sensor up and down), so none of them runs on the window's thread: the
// Controller asks for them here, queued, and hears back by signals.
//
// Frames go straight from this thread to the window's VideoOutput (which
// takes them from any thread and keeps only the newest), or, where Qt Quick
// draws on the CPU and a VideoOutput draws nothing, are turned into a small
// picture on a pool thread, one at a time: a frame that arrives while the
// last is still being made is dropped, never queued.
#pragma once

#include <QCameraDevice>
#include <QCameraFormat>
#include <QElapsedTimer>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QVideoFrame>
#include <QVideoSink>

#include <atomic>
#include <memory>

class QCamera;
class QMediaCaptureSession;

namespace omacam {

class CameraWorker : public QObject
{
    Q_OBJECT
public:
    explicit CameraWorker(QObject *parent = nullptr);
    ~CameraWorker() override;

    // From any thread. The VideoOutput's sink, or the software path: then
    // each frame is drawn turned ROTATION degrees, every STEP-th pixel.
    void setOutput(QVideoSink *sink);
    void setSoftware(bool on, int rotation, QSize targetSize = {});
    void setLogFps(bool on) { m_logFps = on; }

    // On the worker's thread (queued).
    void open(int token, const QCameraDevice &device, const QCameraFormat &preview);
    void close();
    void takeStill(int token, const QCameraFormat &still, QSize stillSize, int rotation, const QString &path);

Q_SIGNALS:
    void firstFrame(int token, QSize size);
    void failed(int token, const QString &text);
    void stillDone(int token, const QString &path, QSize size, const QString &error);
    void liveImage(const QImage &image);
    void fps(double perSecond);

private:
    void onFrame(const QVideoFrame &frame);
    void finishStill(const QString &error);
    void restorePreview();

    std::unique_ptr<QMediaCaptureSession> m_session;
    std::unique_ptr<QCamera> m_camera;
    QVideoSink m_sink; // Qt's frames, on this thread
    int m_token = 0;
    bool m_seenFrame = false;
    QCameraFormat m_preview;

    QMutex m_lock; // guards the three below
    QPointer<QVideoSink> m_output;
    bool m_software = false;
    int m_liveRotation = 0;
    QSize m_liveTarget;
    std::atomic<bool> m_converting{false};

    bool m_stillPending = false, m_stillSwitched = false;
    int m_stillToken = 0, m_stillRotation = 0;
    QSize m_stillSize;
    QString m_stillPath;
    QElapsedTimer m_stillSince;

    bool m_logFps = false;
    int m_frames = 0;
    QElapsedTimer m_fpsSince;
};

} // namespace omacam
