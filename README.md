# Dongle360

Use Xbox 360 wireless controllers on a Mac with the USB wireless receiver made for Windows.

It does one thing: it makes the dongle work. It's a native macOS driver, so there is no
background app, no kernel extension, and no need to turn off any Mac security.

> **Status:** early, but it works. Tested with a `045e:0719` receiver and two controllers on
> macOS 27 and Apple silicon: buttons, sticks, triggers and rumble, also in a real game.

## What it supports

- The Microsoft receiver (`045e:0719`). It should also work with `045e:0291` and the common
  unofficial one (`045e:02a9`), but nobody has tried those yet
- Up to 4 controllers (tested with 2)
- Buttons, sticks, triggers and rumble. Each controller lights up its own quarter of the ring
- macOS 27 on Apple silicon. It also builds for macOS 15 and later and for Intel Macs, but nobody
  has tried those yet

Headsets and chatpads aren't supported.

## Install

There is no ready-made download yet, because Apple has to approve a driver before it can run on
other people's Macs. Until then you need to build it with Xcode 26 or later and a **paid** Apple developer
account. Free accounts can't sign drivers.

```bash
make TEAM=ABCDE12345 BUNDLE_ID=com.example.dongle360
make install
```

Use your own team ID, and any bundle ID that is yours. Then:

1. Click **Turn On** in the app.
2. Allow it in **System Settings > General > Login Items & Extensions > Driver Extensions**.
3. Plug in the dongle and turn on a controller. If the dongle was already plugged in, unplug it
   first.

You can close the app. macOS starts the driver whenever the dongle is plugged in.

To remove it, click **Turn Off** and move the app to the Trash.

## How it works

macOS has built-in support for Xbox controllers, but it only lets other people's drivers use it
for the newer ones. So the driver takes each packet from the dongle, puts the buttons and sticks
in the order an Xbox Wireless Controller uses, and shows macOS that controller. Games need
nothing special: they see an Xbox controller, with rumble.

```
dongle ──▶ DongleReceiver ──▶ DongleSlot (one per controller) ──▶ DonglePad ──▶ games
           wakes it up        translates the packets              the gamepad
```

| File | What it does |
|---|---|
| [`Driver/Protocol.h`](Driver/Protocol.h) | The whole wireless protocol, and the translation for macOS |
| [`Driver/DongleReceiver.cpp`](Driver/DongleReceiver.cpp) | Sets up the dongle |
| [`Driver/DongleSlot.cpp`](Driver/DongleSlot.cpp) | Reads packets, sends rumble and lights |
| [`Driver/DonglePad.cpp`](Driver/DonglePad.cpp) | The gamepad that games see |
| [`App/Dongle360App.swift`](App/Dongle360App.swift) | Turns the driver on and off |

## Development

```bash
make test     # packet tests, no dongle or signing needed
make check    # compile everything without signing
```

The USB permission in `Driver/Driver.entitlements` is `*` because Apple's development profiles
accept nothing else. A build for distribution should use Microsoft's ID, `1118`.

To see what the driver is doing:

```bash
/usr/bin/log stream --predicate 'eventMessage CONTAINS "dongle360"'
```

## Credits

The wireless protocol was worked out by the people behind the Linux
[xpad](https://github.com/torvalds/linux/blob/master/drivers/input/joystick/xpad.c) driver. The
packets in the tests were captured by users of
[OpenJoystickDriver](https://gitlab.com/xte/openjoystickdriver/OpenJoystickDriver), a bigger app
that supports many more controllers.

Not affiliated with Microsoft or Apple. Xbox is a trademark of Microsoft.

[MIT license](LICENSE)
