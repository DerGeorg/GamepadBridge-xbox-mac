<div align="center">

<img src="packaging/icon/icon_1024.png" width="128" alt="GamepadBridge">

# GamepadBridge

**Use your Xbox One and Xbox 360 wireless controllers on a Mac.**<br>
The ones macOS refuses to talk to.

[![Website](https://img.shields.io/badge/gamepadbridge.dergeorg.at-3DBF6E?style=for-the-badge)](https://gamepadbridge.dergeorg.at)
&nbsp;
[![Download](https://img.shields.io/badge/Download-GamepadBridge.dmg-111?style=for-the-badge)](https://gitlab.dergeorg.at/mac/gamepadbridge/-/releases)
&nbsp;
[![macOS](https://img.shields.io/badge/macOS-15%2B-111?style=for-the-badge&logo=apple&logoColor=white)](#requirements)
&nbsp;
[![License](https://img.shields.io/badge/GPL--2.0--or--later-777?style=for-the-badge)](LICENSE)

Signed &amp; notarized · Updates itself · No Homebrew required

</div>

> Development happens on
> [gitlab.dergeorg.at](https://gitlab.dergeorg.at/mac/gamepadbridge), and the
> GitHub repository is a mirror of it. Problems, questions and ideas belong in
> the [GitHub issues](https://github.com/DerGeorg/GamepadBridge-xbox-mac/issues):
> the GitLab instance takes no sign-ups from outside. Releases appear in both
> places.

---

If you own an Xbox One controller and the little USB **Xbox Wireless
Adapter** — or an Xbox 360 controller and the **Xbox 360 Wireless Receiver
for Windows** — macOS is a dead end. It supports Bluetooth controllers only,
and recognises neither receiver — no driver, no device, nothing. The
controller that works on every other machine you own is simply unusable.

GamepadBridge fixes that. Plug in the adapter or the receiver, pair the
controller, and it shows up as a proper game controller: in System Settings,
in games, in anything that reads a gamepad. Both receivers work at the same
time.

<div align="center">

<a href="https://gamepadbridge.dergeorg.at/#trailer"><img src="docs/trailer.jpg" width="640" alt="GamepadBridge trailer: plugged in to playing in 40 seconds"></a><br>
<sub>▶ The 40-second trailer, with sound — plugged in to playing</sub>

</div>

<div align="center">

<img src="docs/menu.png" width="287" alt="The GamepadBridge menu open in the macOS menu bar: two Xbox One controllers with their battery level and two Xbox 360 controllers, pairing for each receiver, the version, Open at Login and Quit">

</div>

## Install

```sh
brew tap dergeorg/tap https://gitlab.dergeorg.at/mac/homebrew-tap.git
brew trust --cask dergeorg/tap/gamepadbridge
brew install --cask gamepadbridge
```

Or [download the disk image](https://gitlab.dergeorg.at/mac/gamepadbridge/-/releases)
and drag it to Applications. There is a walkthrough with pictures at
**[gamepadbridge.dergeorg.at](https://gamepadbridge.dergeorg.at)**.

The `brew trust` step is not boilerplate — a cask is executable Ruby, so
Homebrew refuses to load one from a third-party tap until you say you trust
it. [Read it first](https://gitlab.dergeorg.at/mac/homebrew-tap/-/blob/main/Casks/gamepadbridge.rb);
it is 50 lines.

## What you get

|  |  |
|---|---|
| 🎮 **A real controller** | Face buttons, bumpers, both analog triggers, both sticks, the d-pad, both stick clicks and the Xbox button — recognised as an Xbox pad, not a generic joystick |
| 👥 **Several at once** | Every controller is its own pad — Xbox One on the adapter, up to four Xbox 360 on the receiver, all together — and macOS remembers each one across restarts |
| 📳 **Rumble** | Vibration reaches the controller — from macOS itself and from games under CrossOver |
| 🖥️ **Lives in the menu bar** | Each controller with its battery level, pairing, quit. Opens at login — switch that off in the same menu. No window, no Dock icon |
| 🔄 **Updates itself** | Signed updates through Sparkle, or `brew upgrade` if you installed that way |
| 🔒 **Signed and notarized** | Opens without a Gatekeeper detour. No `xattr` incantations |
| 📦 **Self-contained** | No Homebrew, no dependencies. Fetches the adapter's firmware the first time an adapter is plugged in; the Xbox 360 receiver needs none |
| 🧩 **Guided setup** | macOS needs two permissions and names one of them confusingly; the app walks you through both |

## Requirements

- **macOS 15** or newer (Apple silicon or Intel)
One receiver or both:

- **Xbox Wireless Adapter** — VID `0x045e`, PID `0x02e6` (original), `0x02fe`
  (slim) or `0x091e` (Surface) — with an Xbox One controller: model 1537,
  1697, 1698 (Elite), 1708 or 1797 (Elite 2)
- **Xbox 360 Wireless Receiver for Windows** — VID `0x045e`, PID `0x0719`
  (also `0x0291`, `0x02a9`) — with Xbox 360 wireless controllers

A Bluetooth-capable controller paired over Bluetooth does not need any of
this — macOS handles those itself. This is for the two USB receivers.

Xbox 360 controllers pair with the receiver's own button, then the one on
top of the controller; there is no way to start that from the Mac. The menu
explains it.

## Permissions

On first launch GamepadBridge asks for two permissions. It needs both to
publish the virtual gamepad, and without them the controller connects while
nothing receives its input.

- **Input Monitoring**
- **Accessibility** — macOS announces this one under a name that appears
  nowhere in the settings list. In German it says *"Gerätesteuerung und
  Datenzugriff"*. It means Accessibility.

Both are granted to whichever app *starts* the driver, so launch
GamepadBridge.app itself rather than its binary from a terminal. The app
opens the right panes for you, and its window stays on screen and ticks each
permission off as you grant it.

## How it works

```
Xbox One controller ──802.11──▶ Wireless Adapter ──USB──┐
                                                          ├──▶ GamepadBridge
Xbox 360 controller ──────────▶ Xbox 360 Receiver ──USB──┘         │
                                                                 CoreHID
                                                                    ▼
                                                virtual HID gamepad ──▶ your game
```

The adapter does not speak Bluetooth or HID — it runs a private 802.11 link
with Microsoft's GIP protocol on top, which is why macOS ignores it. That
protocol was reverse-engineered by **Medusalix** in
[xow](https://github.com/medusalix/xow) for Linux. GamepadBridge ports that
stack to macOS and publishes the result as a virtual HID device that the
system treats like any other controller.

The Xbox 360 receiver is plainer: USB, one interface per controller slot,
packets as Linux's xpad driver documents them. Its controllers are published
as the same kind of pad, so a game sees one kind of controller whichever
receiver it came through.

Two things about macOS made that harder than a port should be, and both fail
silently: `GameController.framework` deliberately ignores virtual devices, and
it decodes controllers it recognises with its own layout rather than the one
they publish. [PORTING.md](docs/PORTING.md) has the details.

## Known limits

- **Steam works, with one exception on the Mac.** Mac games that support
  controllers read these too, also when you start them from Steam. Steam
  running under CrossOver works as well, rumble included. The exception is
  what Steam for Mac does with a controller itself: its Big Picture menus do
  not react, and button remapping cannot work either. Steam lists the
  controller, but takes it for a wired one, which speaks a different protocol,
  because macOS marks it as connected "Virtual". The same goes for other apps
  built on SDL 3.4. For Xbox 360 controllers there is a way round: let Steam
  for Mac drive the receiver itself, and they work in Steam, though nowhere
  else.
- **Steam for Mac takes the Xbox 360 receiver for itself** when it gets
  there first — it has a driver of its own. GamepadBridge opens at login by
  default, so usually it is the one that gets there first. When Steam does,
  the menu says so, the controllers work only inside Steam, and GamepadBridge
  takes the receiver over as soon as Steam is quit.
- **Behind one USB dock, the Xbox 360 receiver passed input but no
  commands** — no ring light, no rumble. Plugged into the Mac directly, it
  works. If your ring keeps spinning, try a port on the Mac itself.
- **Tested with four controllers at once**: two Xbox One, two Xbox 360.

## Building it yourself

See [docs/DEVELOPING.md](docs/DEVELOPING.md).

One caveat worth knowing before you try: the virtual gamepad needs Apple's
restricted `com.apple.developer.hid.virtual.device` entitlement, which comes
from a provisioning profile issued to a paid developer account. A build
signed with your own free account will compile and run, and then fail to
create the device without saying why. The released build is signed with that
entitlement, which is why installing it is the easy path.

## License and firmware

Code is **GPL-2.0-or-later**, derived from xow © Medusalix — see
[LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).

The adapter's **firmware is Microsoft's**, is not redistributable, and is not
part of this repository or the app. GamepadBridge downloads it from
Microsoft's own servers on first launch and verifies it against a known
checksum. It is covered by the Microsoft Terms of Use.

## Credits

Built entirely on the reverse-engineering work of **Medusalix** in
[xow](https://github.com/medusalix/xow) and
[xone](https://github.com/medusalix/xone). Without it none of this would
exist — the hard part was already done.
