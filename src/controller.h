// The camera behind the window: which camera streams, how its picture is
// turned on the screen, and photos. The capture itself runs on its own
// thread (CameraWorker): nothing here waits for a camera.
#pragma once

#include "core/cameras.h"

#include <QCameraDevice>
#include <QMediaDevices>
#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QUrl>

class QScreen;
class QVideoSink;

namespace omacam {

class CameraWorker;
class FrameItem;

class Controller : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)          // the cameras have been looked for
    Q_PROPERTY(bool available READ available NOTIFY changed)  // there is one to show
    Q_PROPERTY(bool canSwitch READ canSwitch NOTIFY changed)  // a front and a back camera
    Q_PROPERTY(bool hasTele READ hasTele NOTIFY changed)      // the 1x/2x toggle applies
    Q_PROPERTY(bool tele READ tele NOTIFY changed)
    Q_PROPERTY(bool front READ front NOTIFY changed)
    Q_PROPERTY(int rotation READ rotation NOTIFY changed)     // the picture's clockwise turn in the window
    Q_PROPERTY(bool mirrored READ mirrored NOTIFY changed)
    Q_PROPERTY(bool software READ software NOTIFY changed)    // Qt Quick draws on the CPU: FrameItem shows the picture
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
    bool software() const { return m_software; }
    bool busy() const { return m_busy; }
    QUrl lastPhoto() const { return m_lastPhoto; }
    bool demo() const { return m_demo; }

    // The window's VideoOutput (the GPU path) and FrameItem (the CPU path).
    // The camera starts once they are there.
    Q_INVOKABLE void attach(QObject *videoOutput, QObject *frameItem);
    Q_INVOKABLE void switchCamera();
    Q_INVOKABLE void toggleLens();
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void openLastPhoto();
    void setLastPhoto(const QString &path);
    // For scripts (the D-Bus "camera" action): show the camera NAME names
    // (its label, "Rear", or its node); false when there is none.
    bool chooseCamera(const QString &name);
    QStringList cameraNames() const { return cameraLabels(m_cameras); }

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
    void updateRotation();
    void onFirstFrame(int token, QSize size);
    void onFailed(int token, const QString &text);
    void onStillDone(int token, const QString &path, QSize size, const QString &error);
    void endPhoto();
    QCameraFormat qtFormat(int camera, const Mode &mode) const;
    QSize previewTargetSize() const;

    bool m_demo = false;
    bool m_ready = false;
    bool m_attached = false;
    bool m_demoFront = false, m_demoTele = false;
    QMediaDevices m_devices;
    QList<QCameraDevice> m_qtCameras; // parallel to m_cameras
    QList<CameraInfo> m_cameras;
    Lenses m_lenses;
    int m_current = -1;
    Mode m_preview;
    QSize m_frameSize; // the live frames' size, once they come

    QThread m_thread;
    CameraWorker *m_worker = nullptr; // lives on m_thread
    int m_token = 0;                  // the camera opened last
    bool m_started = false;           // its first frame came
    QTimer m_startTimeout;

    bool m_software = false;
    QPointer<QObject> m_frameItem;
    QSize m_windowPixels;
    bool m_panelPortrait = true;
    QPointer<QScreen> m_screen;
    int m_rotation = 0;

    bool m_busy = false;
    int m_photoToken = 0;
    QTimer m_photoTimeout;
    QUrl m_lastPhoto;
};

} // namespace omacam
