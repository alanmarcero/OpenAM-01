# SWTD PHONE REMOTE

The BR41NROD phone remote as a building block: a small web server in the plugin, a phone on the same Wi-Fi scans the
QR code (button **PHONE** in the plugin) and gets big knobs, faders, pads and the presets. Nothing to install on the phone.

- Off until switched on (no firewall question when the plugin loads); on/off and the link are remembered.
- Every call needs the secret key from the QR code; "New link" makes old codes stop working.
- Several instances in one project each get their own port (and their own QR code).
- Values from the phone are applied on the message thread, as host automation gestures.

Files: `SwtdRemote.h`, `SwtdRemote.cpp` (the only source file to add), `SwtdRemotePage.inc`, `qrcodegen/` (MIT).
Edit `RemotePage.html`, then run `python3 make_page_inc.py`.
