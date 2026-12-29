# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

- The Battery page lists connected Bluetooth devices with their charge: each AirPod and the case, and mice, keyboards or headphones that tell macOS theirs. It marks those that charge or run low. The terminal tool shows the same with `macvitals --accessories`. Checked with AirPods 4 on a MacBook Air M2.

## [2.1.3] - 2026-12-29

- Uses less memory: about 57 MB instead of 83 MB on a Retina display after visiting every page. macOS no longer keeps a picture of the window for the next restart, pages you have not opened for a minute are let go, and hidden pages go at once when macOS runs short of memory.
- The README now gives the memory use on a Retina display. The earlier figure, 45 to 65 MB, was measured on an external display and was too low.

## [2.1.2] - 2026-12-29

- Fixed: the temperature of the efficiency cores (CPU E) was always `n/a` on a MacBook Air M2. Found, fixed and checked on a real one by phungpx ([#1](https://github.com/greenearth2003/macvitals/pull/1)). M2 Pro, Max and Ultra use the same list of sensors and have not been checked.

## [2.1.1] - 2026-12-28

- Fixed: 2.1.0 showed the two USB-C ports on the left of a MacBook Air M4 in each other's place, so a device appeared on the wrong port. USB-C 1 is the one next to the screen again. Other MacBooks were affected if macOS numbers their ports the same way.

## [2.1.0] - 2026-12-28

- The Ports page draws the sides of your Mac with each port where it really is. Click a port to see it, hold ⌘ and click to see several at once. The drawing fits the Mac: MacBook Air, MacBook Pro and MacBook Neo each have their own, and other Macs get a plain panel.
- Each port says how fast it can go: Thunderbolt, USB 3 or USB 2.
- Switching pages is smooth now. Pages stay ready in the background, and everything on a page appears at once.
- CPU and GPU temperatures for the MacBook Neo (not checked on real hardware yet).
- USB ports on the left come before those on the right. (The change to the order of the two ports on the left was wrong, see 2.1.1.)
- Ports say "near screen" or "far from screen" instead of "rear" and "front".
- Clearer Vietnamese names for power in and power out.

## [2.0.0] - 2026-12-28

- New Ports page: what is plugged into each port, the power going in and out in watts, volts and amps, and how fast data is read and written. It finds the ports by itself: MagSafe, any number of USB-C ports, HDMI, and USB-A.
- `macvitals --ports` prints the same in the terminal.
- A guide on the first launch. It points at the real window and lets you try things. Skip it at any step, and find it again in the Help menu.
- macOS asks about notifications after the guide has explained the heat alerts, not before.
- The app takes 1.2 MB instead of 2 MB.
- Fixed: the app's own menu items keep up when you switch the language.

## [1.1.0] - 2026-12-28

- The app speaks Vietnamese. Switch with the VI/EN button at the top right, or in Settings, where it can also follow macOS.
- Temperatures in °C or °F, set in Settings.

## [1.0.0] - 2026-12-28

First release.

- App with overview, battery and process pages, a menu bar item, a floating window, and light and dark looks.
- Terminal tool with a live view, one-off output, a battery report and a list of raw sensors.
- Battery wear estimate with a best, likely and worst case.
- Where the power comes from: battery, charger, or both.
- Heat alerts with limits you can set for the CPU and the battery.

[2.1.3]: https://github.com/greenearth2003/macvitals/releases/tag/v2.1.3
[2.1.2]: https://github.com/greenearth2003/macvitals/releases/tag/v2.1.2
[2.1.1]: https://github.com/greenearth2003/macvitals/releases/tag/v2.1.1
[2.1.0]: https://github.com/greenearth2003/macvitals/releases/tag/v2.1.0
[2.0.0]: https://github.com/greenearth2003/macvitals/releases/tag/v2.0.0
[1.1.0]: https://github.com/greenearth2003/macvitals/releases/tag/v1.1.0
[1.0.0]: https://github.com/greenearth2003/macvitals/releases/tag/v1.0.0
