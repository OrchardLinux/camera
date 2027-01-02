# Camera

The camera app of Omarchy A: the live picture of the device's cameras, full
screen, and a shutter that saves a full-size photo to Pictures. Under the
picture, a dark see-through strip holds the last photo (a tap opens it in
the image viewer), the shutter and the switch between the front and back
cameras; a round 1×/2× button above the shutter picks the telephoto where
the device has one. In Photo and Square modes a QR code in the picture shows a small chip
with its content: a tap opens an http or https link in the browser (its host
name is shown first) or copies anything else. A Wi-Fi code has Join, which
joins through NetworkManager, and Copy password. Nothing opens by itself, and
the content is never logged or saved.
Photo, Square and Video modes; a grid and a 3 s or 10 s
self-timer. Videos go to Videos, named `Video YYYY-MM-DD HH.MM.SS.mp4`,
recorded with ffmpeg. Camera uses the local PulseAudio socket (including
PipeWire's PulseAudio service) for mono audio at 48 kHz when available.
It falls back to ALSA on systems without that socket.
When no readable ALSA capture device is present,
Camera shows “Recording without audio” and saves a silent MP4. It checks
again at the start of each recording.

It works with any V4L2 camera Qt Multimedia can stream in NV12 or YUYV, an
Apple ISP's or a USB webcam's, and finds them by what each node reports, not
by the board: the picture is turned by the node's sensor rotation, a front
camera's preview is mirrored, and photos are upright and not mirrored, named
`Photo YYYY-MM-DD HH.MM.SS.jpg`. A device without a camera says so.

Qt 6 (Qt Quick, direct V4L2) and ffmpeg for video, no GTK and no
desktop-environment libraries. The command is `omacam`; the launcher entry
is Camera (`org.orchardlinux.camera`).

## Scripts

Scripts can pick a camera and take a photo over the session bus, exactly as
with John Beatty's app: the same bus name, object path and GLib actions
interface (`org.gtk.Actions`), with the actions `camera` (a camera's name:
`Rear`, `Front`, `Telephoto`, or its node, `/dev/video0`) and `photo`.

    gdbus call --session --dest org.omarchy.camera --object-path /org/omarchy/camera \
      --method org.gtk.Actions.Activate camera "[<'Front'>]" {}
    gdbus call --session --dest org.omarchy.camera --object-path /org/omarchy/camera \
      --method org.gtk.Actions.Activate photo [] {}

Camera's own name works too: `--dest org.orchardlinux.camera --object-path
/org/orchardlinux/camera`. Two cameras with the same name are told apart by
their node (`USB (video2)`); an unknown name answers with an error that lists
the cameras. `OMACAM_FPS=1 omacam` prints the frame rate shown, once a
second, on stderr.

Adapted from John Beatty's ([johnbeatty](https://github.com/johnbeatty)) camera app
([johnbeatty/camera](https://github.com/johnbeatty/camera), MIT): its
behaviour and its camera discovery.

**State:** in Omarchy A since 0.1.0, first tried on devices by ricktav
(iPhone 6s Plus, iPad Air). CI builds the package for aarch64 and armv7h,
runs the unit tests, starts it headless and, with the kernel's virtual
cameras, streams them, switches between them and takes photos.

- How it works and how to build it: [docs/development.md](docs/development.md)

MIT, see [LICENSE](LICENSE) (John Beatty's notice included).
