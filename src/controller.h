// The camera behind the window: which camera streams, how its picture is
// turned, and photos. Qt Multimedia does the capture (its V4L2 camera, from
// the FFmpeg backend) and the VideoOutput draws the frames on the GPU; this
// adds what Qt does not know about a V4L2 node (front or back, sensor
// rotation), picks the modes, and makes full-size, upright photos.
#pragma once

#include "core/cameras.h"

#include <QCamera>
#include <QCameraDevice>
#include <QElapsedTimer>
#include <QMediaCaptureSession>
#include <QMediaDevices>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVideoFrame>
#include <QVideoSink>

#include <memory>

namespace omacam {

class Controller : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)          // the cameras have been looked for
    Q_PROPERTY(bool available READ available NOTIFY changed)  // there is one to show
    Q_PROPERTY(bool canSwitch READ canSwitch NOTIFY changed)  // a front and a back camera
    Q_PROPERTY(bool hasTele READ hasTele NOTIFY changed)      // the 1x/2x toggle applies
    Q_PROPERTY(bool tele READ tele NOTIFY changed)
    Q_PROPERTY(bool front READ front NOTIFY changed)
    Q_PROPERTY(int rotation READ rotation NOTIFY changed)
    Q_PROPERTY(bool mirrored READ mirrored NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QUrl lastPhoto READ lastPhoto NOTIFY lastPhotoChanged)
    Q_PROPERTY(bool demo READ demo CONSTANT)

public:
    explicit Controller(bool demo, QObject *parent = nullptr);
    ~Controller() override;

    bool ready() const { return m_ready; }
    bool available() const { return m_demo || m_current >= 0; }
    bool canSwitch() const;
    bool hasTele() const;
    bool tele() const;
    bool front() const;
    int rotation() const;
    bool mirrored() const;
    bool busy() const { return m_busy; }
    QUrl lastPhoto() const { return m_lastPhoto; }
    bool demo() const { return m_demo; }

    // The window's VideoOutput, which the capture session draws into.
    Q_INVOKABLE void attach(QObject *videoOutput);
    Q_INVOKABLE void switchCamera();
    Q_INVOKABLE void toggleLens();
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void openLastPhoto();
    // For scripts (the D-Bus "camera" action): show the camera NAME names
    // (its label, "Rear", or its node); false when there is none.
    bool chooseCamera(const QString &name);
    QStringList cameraNames() const { return cameraLabels(m_cameras); }
    void setLastPhoto(const QString &path);

Q_SIGNALS:
    void changed();
    void busyChanged();
    void lastPhotoChanged();
    void toast(const QString &text);
    void firstFrame();
    void photoSaved(const QString &path, QSize size);
    void photoFailed(const QString &reason);

private:
    void refresh();
    void select(int index);
    void onFrame(const QVideoFrame &frame);
    void finishStill(const QString &path, QSize size, const QString &error);
    void restorePreview();
    QCameraFormat qtFormat(const Mode &mode) const;

    bool m_demo = false;
    bool m_ready = false;
    bool m_demoFront = false, m_demoTele = false;
    QMediaDevices m_devices;
    QList<QCameraDevice> m_qtCameras; // parallel to m_cameras
    QList<CameraInfo> m_cameras;
    Lenses m_lenses;
    int m_current = -1;
    std::unique_ptr<QCamera> m_camera;
    QMediaCaptureSession m_session;
    QPointer<QObject> m_output;
    QPointer<QVideoSink> m_sink;
    bool m_seenFrame = false;
    // OMACAM_FPS=1: the frames shown each second, on stderr.
    bool m_logFps = false;
    int m_frames = 0;
    QElapsedTimer m_fpsSince;

    Mode m_preview;
    bool m_busy = false;
    bool m_stillPending = false;
    bool m_stillSwitched = false;
    Mode m_still;
    QElapsedTimer m_stillSince; // since the first frame in the photo's mode
    QTimer m_stillTimeout;
    QUrl m_lastPhoto;
};

} // namespace omacam
