# Camera

The camera app of Omarchy A: the live picture of the device's cameras, full
screen, and a shutter that saves a full-size photo to Pictures. Under the
picture, a dark see-through strip holds the last photo (a tap opens it in
the image viewer), the shutter and the switch between the front and back
cameras; a round 1×/2× button above the shutter picks the telephoto where
the device has one. No text, no settings, no video.

It works with any V4L2 camera Qt Multimedia can stream in NV12 or YUYV, an
Apple ISP's or a USB webcam's, and finds them by what each node reports, not
by the board: the picture is turned by the node's sensor rotation, a front
camera's preview is mirrored, and photos are upright and not mirrored, named
`Photo YYYY-MM-DD HH.MM.SS.jpg`. A device without a camera says so.

Qt 6 (Qt Quick, Qt Multimedia with its FFmpeg backend), no GTK and no
desktop-environment libraries. The command is `omacam`; the launcher entry
is Camera (`org.orchardlinux.camera`).

Adapted from John Beatty's ([johnbeatty](https://github.com/johnbeatty)) camera app
([johnbeatty/camera](https://github.com/johnbeatty/camera), MIT): its
behaviour, its camera discovery and its icon.

**State:** the designed interface is in; CI builds the package for aarch64
and armv7h, runs the unit tests, starts it headless and, where the runner
has the kernel's virtual camera, streams it and takes a photo. Not yet tried
on a device.

- How it works and how to build it: [docs/development.md](docs/development.md)

MIT, see [LICENSE](LICENSE) (John Beatty's notice included).
