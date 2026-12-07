# How it works

Qt Multimedia does the capture: `QCamera` on its FFmpeg backend's V4L2
camera, in a `QMediaCaptureSession` that draws into the window's
`VideoOutput`, which converts NV12 or YUYV to RGB on the GPU. Qt opens Apple
ISP nodes as they are: it lists their NV12 and YUYV modes (the driver answers
`VIDIOC_ENUM_FRAMESIZES` and `VIDIOC_ENUM_FRAMEINTERVALS`), takes the row
padding from `bytesperline` (the ISP aligns rows to 64 bytes), and falls back
from user-pointer buffers, which the ISP does not offer, to mmap'd ones.

What Qt does not know about a node, the app reads itself (`src/core/cameras.cpp`):
`V4L2_CID_CAMERA_ORIENTATION` (front or back) and
`V4L2_CID_CAMERA_SENSOR_ROTATION` (the picture's turn), and it leaves out
codec (memory-to-memory) nodes. The VideoOutput turns the picture by the
rotation and mirrors a front camera's.

- The live picture is the mode nearest 1920x1080 (NV12 before YUYV): turned,
  a 1080x1920 phone panel pixel for pixel.
- A photo switches the camera to its largest mode, waits 0.8 s for auto
  exposure to settle, takes the next frame, switches back, and converts the
  frame to an upright RGB picture in one pass on a worker thread (BT.601, as
  John Beatty's app did through libswscale), saved as a JPEG (quality 92).
- One camera streams at a time: a switch stops and closes the old node before
  the next opens, as an ISP that serves one camera at a time needs.
- The 1×/2× button picks a back camera whose name says Telephoto. With no
  front camera, a second camera (a second webcam) takes the switch button.
- A second start shows the running window instead (a local socket in
  `$XDG_RUNTIME_DIR`).
- Scripts reach it on the session bus (`src/actions.cpp`): the GLib actions
  interface `org.gtk.Actions` (List, Describe, DescribeAll, Activate) with the
  actions `camera` (s) and `photo`, at John Beatty's app's name and path
  (`org.omarchy.camera`, `/org/omarchy/camera`) and at Camera's own
  (`org.orchardlinux.camera`, `/org/orchardlinux/camera`). Without a session
  bus it runs all the same.
- SIGINT and SIGTERM quit through the event loop, so the camera is stopped
  and closed as on a normal quit. Nodes Qt could not list because they can't
  be opened (permissions) are logged with the reason.
- Colours come from the Omarchy theme's `colors.toml`, read as Omaweb and
  Omactivity read it (`src/theme.cpp`).

# Building and testing

Needs Qt 6.5 or newer (`qt6-base`, `qt6-declarative`, `qt6-multimedia` with
`qt6-multimedia-ffmpeg`) and CMake.

    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build --output-on-failure

The unit tests need no camera and no display: camera discovery from fake V4L2
answers (the iPhone 7 Plus's three cameras and a codec node, webcams), the
turn and mirror, the cameras' names for scripts, the live and photo modes, photo names, finding the last
photo, and the conversion of padded NV12 and YUYV frames for every turn.

`OMACAM_DEMO=1 omacam` shows the controls over a stand-in picture, without a
camera. For CI: `OMACAM_SCREENSHOT=FILE` (with `OMACAM_SCREENSHOT_DELAY`
seconds) saves the window and quits; `OMACAM_TEST_PHOTO=FILE` puts a photo in
the thumbnail; `OMACAM_TEST_SHOOT=1` takes a photo two seconds after the first
frame and says where it went (`=dbus`: the photo a script asks for over
D-Bus, then quits). `OMACAM_FPS=1` logs the frame rate once a second.

## CI and the package

`pkgbuild/packages-recipe` is the recipe of OrchardLinux/packages'
`packages/omacam`. CI (`.github/workflows/build.yml`) builds it from each
commit with that repository's builder for aarch64 and armv7h, which runs the
unit tests, then installs the aarch64 package in a fresh container and
starts it (`ci/smoke-test`): any QML error fails; pictures of the no-camera
screen and of the controls on a phone and an iPad are kept as the run's
artifact. Where the runner's kernel has `vivid`, the container also gets that
virtual camera: Camera must stream it and save a photo at its largest mode,
then, in a private session bus, take the camera and the photo a script asks
for with `gdbus` (and refuse an unknown camera).

## Not yet tested

On a device: the ISP's picture and its turn on each camera, the front
camera's mirror, the photo's switch to the largest mode and back (and how
long it takes on an A10), touch on the controls, and the frame rate.
