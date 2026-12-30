# Porting notes: xow (Linux) → macOS

## Key insight

xow is a **userspace** driver built on **libusb**. libusb is cross-platform,
so everything that talks to the dongle compiles on macOS unchanged. The
Linux-specific code is how the gamepad is exposed to the OS (the `uinput`
kernel interface) and the `signalfd`-based shutdown. Plus one macOS-specific
runtime rewrite that the protocol port forced out (see **USB threading**
below): xow reads the two bulk endpoints with synchronous libusb transfers on
two threads, which deadlocks on macOS. That's the ~15% we rewrote; the
protocol-heavy ~85% is reused as-is.

## USB threading (the macOS-specific rewrite)

xow runs two reader threads, each blocked in a **synchronous** libusb bulk
transfer, plus synchronous writes from those same threads. On Linux this is
fine. On macOS it **deadlocks within ~1 second**: libusb's darwin backend
lets only one thread service events at a time, so two threads each waiting in
a synchronous transfer wedge each other — one polls forever holding the event
lock, the other waits forever to acquire it. (`sample`(1) shows both stuck in
`sync_transfer_wait_for_completion`; one in `usbi_wait_for_events` → `poll`,
the other in `libusb_wait_for_event` → `pthread_cond_wait`.)

The fix, confirmed on hardware: **all libusb access happens on one thread.**

```
Dongle::usbThreadMain (single thread):
  addReader(EP5) / addReader(EP4)        async IN transfers, self-resubmitting
  loop:
    usbDevice->pumpEvents()              one event pump → reader callbacks
    drain inbound queue → handleBulkData (may issue writes — same thread, OK)
    drain task queue                     pairing posted from other threads
```

Reads are asynchronous (`libusb_fill_bulk_transfer` + `libusb_submit_transfer`);
their callbacks only enqueue bytes. Writes and control transfers stay
synchronous but only ever run on this one thread, so libusb is never touched
by two threads at once and the deadlock is structurally impossible. The MT76 /
GIP / controller code is unchanged.

## File-by-file

| xow file | Here | Action | Why |
|----------|------|--------|-----|
| `dongle/usb.{h,cpp}` | `src/dongle/usb.{h,cpp}` | **adapted** | libusb core kept; sync `bulkRead` from N threads replaced by async readers + a single-thread event pump (see **USB threading**). |
| `dongle/mt76.h` | `src/dongle/mt76.h` | **verbatim** | Chip/register/protocol defs. |
| `dongle/mt76.cpp` | `src/dongle/mt76.cpp` | **+ env override** | Firmware bring-up unchanged; added `XOW_FIRMWARE` path override. |
| `dongle/dongle.{h,cpp}` | `src/dongle/dongle.{h,cpp}` | **adapted** | Same 802.11/GIP routing & `handleBulkData`; two reader threads replaced by one USB thread + inbound/task queues. |
| `controller/gip.{h,cpp}` | `src/controller/gip.{h,cpp}` | **verbatim** | GIP handshake + input parsing; pure logic. |
| `utils/{bytes,buffer,log}.*` | `src/utils/…` | **verbatim** | Portable helpers. |
| `controller/controller.{h,cpp}` | `src/controller/controller.{h,cpp}` | **adapted** | Drop `uinput`/`ff_effect`; emit a neutral `GamepadState` to an `OutputDevice`. Constructor signature kept so `dongle.cpp` is untouched. |
| `controller/input.{h,cpp}` | — | **dropped** | Linux `uinput`. Replaced by `src/output*.cpp`. |
| `utils/reader.{h,cpp}` | — | **dropped** | Only used by `input.cpp` and the old `signalfd` loop. |
| `xow.cpp` | `src/main.cpp` | **rewritten** | `signalfd` → `sigwait`; same INT/TERM/USR1 semantics. |
| Makefile / install/* | `CMakeLists.txt`, `scripts/get-firmware.sh` | **replaced** | macOS build + firmware extraction. Uses `bsdtar`, which ships with macOS and reads CAB archives, so no Homebrew is involved. |
| — | `src/output.h` | **new** | OS-neutral output interface + `GamepadState`. |
| — | `src/output_console.cpp` | **new** | Stage 1 backend (terminal). |
| — | `src/output_driverkit.cpp` | **new** | Stage 2 backend (DriverKit variant). |
| — | `src/output_iohid.cpp` | **new** | Stage 2 backend via the `IOHIDUserDevice` SPI. |
| — | `src/output_corehid.cpp` + `src/corehid_shim.swift` | **new** | Stage 2 backend via CoreHID — the one that works. |
| — | `driverkit/**` | **new** | DriverKit virtual-gamepad extension scaffold. |

## The output abstraction

```
GIP input ─▶ Controller::inputReceived ─▶ GamepadState ─▶ OutputDevice::update
                                                              ├─ ConsoleOutput   (Stage 1)
                                                              └─ DriverKitOutput (Stage 2)
```

`OutputDevice` (in `src/output.h`) is the seam. The CMake option
`-DXOW_BACKEND=console|iohid|corehid|driverkit` selects which backend `.cpp`
provides the `makeOutputDevice()` factory, so the protocol core never changes.

## Verified on real hardware

Tested on **macOS 26.5.1 (arm64)** with the **Xbox Wireless Adapter `045e:02fe`**
("XBOX ACC") and an **Xbox One controller model 1537** (`045e:02d1`):

1. **libusb hotplug** — `getDevice` detects the dongle via `libusb_hotplug_*`. ✔
2. **Claiming the interface** — `libusb_set_configuration` + `claim_interface`
   succeed **without `sudo`**: macOS binds only the generic `IOUSBHostDevice`
   (no function driver), so libusb can claim interface 0 as a normal user. ✔
3. **Firmware + radio bring-up** — firmware uploads, MT76 inits, MAC reads back
   as `62:45:b5:…`. ✔
4. **Pairing + input** — controller pairs (button or `SIGUSR1`); A/B/X/Y,
   bumpers, Start/Select, D-pad, both analog triggers and both sticks (full
   −32768…32767 range) all report correctly and **stream continuously** with
   the single-thread USB model. ✔
5. **Endpoints** — `MT_EP_READ=5`, `MT_EP_READ_PACKET=4`, `MT_EP_WRITE=4` (from
   xow) hold unchanged. ✔

Notes / still open:

- **Stick Y sign** — kept as reported (+Y = up). Linux xow inverted it for the
  `uinput` convention; if a Stage 2 backend / game shows inverted Y, flip it
  there.
- **Stage 2 (real gamepad)** — working via the CoreHID backend (see below).
  The DriverKit variant remains scaffold-only and is not needed.

## Continuing the work

- Optional `output_cgevent.cpp`: keyboard/mouse fallback needing no Apple
  entitlements — useful for anyone without a paid membership.

## Stage 2: publishing a virtual gamepad

Three routes exist on macOS; only one is both supported and app-level:

| Route | API | Verdict |
|-------|-----|---------|
| `IOHIDUserDevice` | C SPI in IOKit | Works, but undocumented. A dispatch queue **must** be set before `IOHIDUserDeviceActivate()` — otherwise it calls `os_crash` and aborts the process. |
| **CoreHID `HIDVirtualDevice`** | Swift, macOS 15+ | **Used here.** Supported, failable init tells you when creation is refused. |
| DriverKit dext | system extension | What Karabiner does. Needs its own Apple entitlement request; unnecessary for a virtual gamepad. |

CoreHID is Swift-only, so `src/corehid_shim.swift` wraps it behind a small C ABI
(`@_cdecl`) that the C++ core calls. Input reports are funnelled through an
`AsyncStream` rather than spawning a Task per report — they arrive at ~125 Hz
and their order matters. CMake enables the Swift language only for this backend
(`enable_language(Swift)` inside the backend branch), so the other backends keep
building with generators that have no Swift support.

### Two traps worth remembering

**A global `VERSION` macro breaks the SDK.** The build used to define
`VERSION="..."` on the command line. C++ never noticed, but Swift compiles the
whole IOKit Clang module, and `SCSICmds_INQUIRY_Definitions.h` declares
`UInt8 VERSION;` — which the preprocessor happily turned into
`UInt8 "f27db00";`. Macros injected build-wide must be namespaced; they are now
`GAMEPADBRIDGE_VERSION` / `GAMEPADBRIDGE_FIRMWARE`.

**Virtual HID creation fails silently.** When any prerequisite is missing, both
APIs simply return nil/NULL: no error code, no entitlement complaint, nothing in
the unified log beyond `[com.apple.iohid:userdevice] Destroy: <IOHIDUserDeviceRef
ref:0/0 id:0x0>`. The culprit in practice was TCC, attributed to the *terminal
app* that launched the binary rather than to the binary itself. See the Stage 2
checklist in the README.

### The virtual-device filter (why games may still see nothing)

Publishing the HID device is only half of Stage 2. macOS routes controllers two
ways, and they disagree about virtual devices:

- **Raw HID** — `IOHIDManager`. SDL, emulators, browsers and most engines use
  this. Our device works here: `hidutil list` shows it as a Virtual-transport
  game pad bound to `AppleUserHIDEventDriver`, and an `IOHIDManager` client
  matches and opens it.
- **`GameController.framework`** — System Settings › Game Controllers and
  Apple-native ports. It ignores our device. That is intentional: Apple states
  the framework has "existing checks […] to ignore virtual HID devices,
  specifically to prevent issues arising from looping game controller input
  back into the OS" (developer forums thread 812774). It also only surfaces
  controllers it recognises by vendor/product ID at all.

Two consequences shaped the code:

1. The vendor/product pair matters. `045e:02d1` — what the dongle reports — is
   the *wired* Xbox One pad, which speaks GIP rather than HID, so macOS has no
   profile for it. `GAMEPADBRIDGE_IDS` switches between presets; the default is
   `xbox-bt` (`045e:0b13`), the Bluetooth firmware macOS does support.
2. `HIDVirtualDevice.Properties` accepts a `transport`, so
   `GAMEPADBRIDGE_TRANSPORT` can claim `usb`/`bluetooth` instead of the default
   `Virtual`. Whether that defeats the filter is exactly what the switch is for.

`GAMEPADBRIDGE_SELFTEST=1` publishes and wiggles the pad with no dongle, no
pairing and no USB, so these combinations can be tried in seconds.
`tools/gc-probe.m` asks `GameController.framework` what it sees, which is the
only reliable way to tell the two paths apart.

### Measuring a button map instead of guessing one

macOS decodes a controller it recognises with its own layout, so the bit
positions in `src/xbox_bt_profile.h` had to be discovered empirically. Two
things made that harder than it looks, and both produced confident wrong
answers before being spotted:

- **A press with no event is data too.** Of the twelve buttons the descriptor
  declared then, macOS used ten; bits 10 and 11 produced nothing. Reading a sweep by
  position therefore shifts every later step. Two separate readings of the same
  data looked like a left/right stick-click swap, when the real error was
  assuming Guide occupied bit 8 and pushing the stick clicks one place along.
- **A human pressing buttons in order is not a reliable instrument.** The order
  is what the measurement depends on, and it is the easiest thing to get wrong.

`GAMEPADBRIDGE_SELFTEST=1` exists for this: it publishes the pad with no
dongle, no pairing and no USB, drives one input at a time and announces each
before driving it. `tools/gc-probe.m` timestamps every event it receives, in
the same format as the driver's log, so the two logs correlate directly rather
than by counting lines.


### Three readers, one report

The button layout was measured against `GameController.framework` and was
right there. It was still wrong in PlateUp! running under CrossOver: Y
arrived as X and Menu as RB, so the game could not be paused.

Three kinds of reader see the report. All of them use fixed bit positions, and
they choose them in different ways:

| Reader | Used by | Reads the buttons |
|---|---|---|
| `GameController.framework` | System Settings, Apple-native ports | depends on the descriptor |
| SDL (`SDL_hidapi_xboxone.c`) | Wine/CrossOver, Steam Input | depends on the report's **length**: 16 bytes consecutive, more than that with gaps |
| Unity Input System (`XboxGamepadMacOS.cs`) | native Unity games | always with gaps, once the product name matches `Xbox.*Wireless Controller` |

"Consecutive" is A, B, X, Y, LB, RB, View, Menu, LS, RS on bits 0 to 9. "With
gaps" is what a real Series X|S controller sends: X on 3, Y on 4, LB on 6, RB on
7, View on 10, Menu on 11, LS on 13, RS on 14. Sticks, triggers and the hat are
in the same place either way.

| Version | Descriptor | Report | Result |
|---|---|---|---|
| 1.0.0–1.0.6 | 12 buttons + Share | 17 bytes, consecutive | GameController right, SDL wrong (PlateUp!) |
| never released | 12 buttons, gapped usages | 17 bytes, gaps | SDL right, GameController wrong |
| 1.0.7–1.2.2 | 12 buttons, no Share | 16 bytes, consecutive | both right, Unity wrong (Party Club: Y arrives as X) |
| since | the real pad's, 15 buttons + Share | 17 bytes, gaps | right in GameController (gc-probe) and Unity (Party Club); right in SDL by its source |

The second attempt led to the conclusion that GameController always reads
consecutively. That was too broad: it does so with that descriptor. Published
byte for byte as the real controller has it, the same framework reads the gaps.
What exactly it looks at is not known, so the descriptor stays a plain copy.

`test/xbox_bt/main.cpp` models the readers, and is held to the record: it has
to reproduce the observed failures — PlateUp's Y-as-X and Menu-as-RB, and
gc-probe's scrambled list from the second attempt — or the model is wrong.

### The paddles of an Elite Series 2

The pad all controllers are published as (`045e:0b13`) has no paddles, so an
Elite Series 2 is published as one over classic Bluetooth, `045e:0b05`, with a
39-byte report. Every other controller stays as it was.

A current Elite is `045e:0b22` with 20 bytes, and that does not work on macOS
27.3: GameController reports no paddles for it (measured), because

- it takes only the product IDs `0b02` and `0b05` for an Elite where it decides
  about paddles, although it knows `0b22` elsewhere, and
- `XboxOneHIDServicePlugin`, which reads the raw reports, looks for the paddles
  in reports of 39 bytes (byte 17, profile in 19) or 55 (33, profile in 35).

Both were read from the system's own code. With `0b05` and 39 bytes the
self-test shows all four paddles in `gc-probe`, and every other input as before.
SDL reads 39 bytes the same way, by its source; that was not measured.

On the radio side the paddles sit in a different place per firmware, and from
5.11 on they come in packets of their own, after a request
(`GipDevice::requestExtraInput`). `test/elite/main.cpp` covers all of them, but
with packets built from the sources of SDL, xpad and xone: **none of it has
been checked against a real Elite yet.** The original Elite (1698) has another
format and is not supported.
