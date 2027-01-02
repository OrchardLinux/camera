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
codec (memory-to-memory) nodes.

The camera runs on its own thread (`src/worker.cpp`): opening, starting,
switching and stopping a V4L2 camera are ioctls an ISP can take seconds over
(its firmware powers sensors up and down), and none of them may freeze the
window. A camera that sends no frame within 6 s shows "The camera didn't
start"; quitting never waits more than 3 s for a camera.

**The picture's turn** (`src/core/orientation.cpp`) is the sensor's and the
output's together. V4L2's sensor rotation turns the frames upright for the
device held upright in the panel's own orientation; the shell turns the
whole output when the device turns (a wl_output transform), and the window
with it, so the picture needs that turn as well: QtWayland reports the
transform as the screen's orientation, read back against the panel's own
shape (its DRM connector's mode, else the framebuffer's). The front camera
is mirrored after the turn, across the picture as seen. Photos are turned
the same way, so a photo taken in landscape is landscape. A built-in camera
whose driver does not report the sensor rotation (the A9's and A7's ISP; the
A10's does) and streams landscape frames on a portrait panel is taken to read
out landscape, as phone and tablet cameras do (Apple's AVFoundation delivers
landscape-right buffers from every iPhone and iPad camera, front and back):
V4L2's 270.

**Drawing.** With a GPU the VideoOutput draws the frames (NV12 to RGB in a
shader); frames go to it straight from the camera thread and it keeps only
the newest. Where Qt Quick draws on the CPU (its software renderer, on boards
without a GPU driver) a VideoOutput draws nothing: the frames are then turned
into an RGB picture already turned (and, where the window is smaller than the
frame, every n-th pixel) on a pool thread, one at a time, and a frame that
arrives while the last is still being made is dropped (`FrameItem`). Qt's V4L2
camera copies each frame once out of the driver's buffer: the Apple ISP only
offers mmap'd buffers, which Qt does not hand out in place (it would with
user-pointer buffers), so there is no zero-copy path through Qt here.

- The live picture: NV12 before YUYV; the mode whose shape is nearest the
  window's and the largest of those up to 1920x1080's pixel count (turned, a
  1080x1920 phone panel pixel for pixel; on a 4:3 tablet a 4:3 mode, which
  shows the whole sensor as the photos do, where a 16:9 one would be cropped
  at its long sides to fill the window). On a board with 2 GB of memory or
  less, or drawing on the CPU, up to 1280x720's pixel count instead.
  `OMACAM_PREVIEW=WxH` sets it.
- A photo switches the camera to its largest mode, waits 0.8 s for auto
  exposure to settle, takes the next frame, switches back, and converts the
  frame to an upright RGB picture in one pass on a worker thread (BT.601, as
  John Beatty's app did through libswscale), saved as a JPEG (quality 92).
- QR codes (`src/core/qr.cpp`, zxing-cpp), in Photo and Square modes: at most
  four times a second one low-priority thread takes the frame's copy the
  picture was given (no further copy), samples the luma of the part on screen
  into a grey picture no longer than 960 pixels on a side (NV12's Y plane, or
  every other byte of YUYV) and searches it for a QR code. No frame is queued.
  `OMACAM_FPS=1` also logs how many searches ran each second. It stops in Video mode, during a photo, while the
  window is not on screen and before sleep. The content is untrusted: shown as
  plain text, never logged; only http and https can be opened (`xdg-open`,
  no shell), with international host names in their ASCII form. Wi-Fi
  passwords and one-time password secrets are not shown. Copy marks the
  clipboard as sensitive. Join (`src/wifijoin.cpp`) hands the passphrase to
  NetworkManager over D-Bus on its own thread; it never changes a saved
  profile, and removes the one it added when the join fails or Camera closes before it
  has connected.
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
- The camera stops before the system sleeps (`src/sleepguard.cpp`): an open
  camera keeps its ISP powered, and Apple's ISP driver refuses to suspend
  under it. Camera holds a logind delay lock; when a sleep starts it closes
  the camera (a recording is finished and kept, a photo in progress is called
  off), then lets the lock go, and opens the camera again once the system is
  back. Without a system bus or logind the camera runs as before.
- SIGINT and SIGTERM quit through the event loop, so the camera is stopped
  and closed as on a normal quit. Nodes Qt could not list because they can't
  be opened (permissions) are logged with the reason.
- Colours come from the Omarchy theme's `colors.toml`, read as Omaweb and
  Omactivity read it (`src/theme.cpp`).

# Building and testing

Needs Qt 6.5 or newer (`qt6-base`, `qt6-declarative`, `qt6-shadertools`),
zxing-cpp 3 and CMake; recording video runs `ffmpeg`.

    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
    ctest --test-dir build --output-on-failure

The unit tests need no camera and no display: camera discovery from fake V4L2
answers (the iPhone 7 Plus's three cameras and a codec node, webcams), the
turn and mirror, the cameras' names for scripts, the live and photo modes, photo names, finding the last
photo, the conversion of padded NV12 and YUYV frames for every turn, and QR codes in
NV12 and YUYV frames with what their content may be used for.

`OMACAM_DEMO=1 omacam` shows the controls over a stand-in picture, without a
camera; with `OMACAM_TEST_QR=TEXT` also the chip for a QR code with TEXT. For CI: `OMACAM_SCREENSHOT=FILE` (with `OMACAM_SCREENSHOT_DELAY`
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
measure the CPU path at 1920x1080 and 1280x720 (`measure.txt`), then, in a
private session bus, switch between two virtual cameras with `gdbus` while
the window must keep answering within a second, and take the photo a script
asks for (and refuse an unknown camera).

## Not yet tested

On a device: the turn in every orientation on each camera (first reports
came from the iPhone 6s Plus and iPad Air), the front camera's mirror,
switching cameras on the A9, the photo's switch to the largest mode and back
(and how long it takes on an A10), and the frame rate on the CPU path.
