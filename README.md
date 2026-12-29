<img alt="" width="96" src="docs/images/icon.png">

# MacVitals

Temperature, CPU, GPU, memory, network, disk, power and USB-C ports for Apple silicon Macs, plus an estimate of how fast the battery is wearing out. A native app and a terminal tool, both **without an administrator password**, so they also run on a Mac managed by your company.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/overview-dark.png">
  <img alt="Overview: temperature of each part, load, power, memory, network and disk" src="docs/images/overview-light.png">
</picture>

## Highlights

- **Light on your Mac.** 0.3% of one CPU core in the menu bar, about 1.5% with the full window open, roughly 45 to 75 MB of memory and an app of just over 1 MB.
- **Uses only what it shows.** Each view measures just the numbers on screen. Close the window or shrink it, and MacVitals does less work by itself. [How that works](#light-on-your-mac)
- **Sees what is plugged in.** A drawing of your own MacBook with every port in its real place. Click one to see which device it holds, how many watts go in or out, and how fast it reads and writes.
- **Knows how your battery ages.** Capacity left, what wore it out, and a forecast for the coming years with a best and a worst case.
- **Shows the charge of your Bluetooth devices.** AirPods with each earbud and the case, and any mouse, keyboard or headphones that tell macOS their charge.
- **Shows where the power comes from.** Battery, charger with the battery idle, or both at once.
- **Warns you about heat.** You set the limits for the CPU and the battery, and the alert names the busiest process.
- **Stays out of the way.** A menu bar item, and a floating window that shrinks to a small pill.
- **No administrator password, no network connections.** Your readings stay on your Mac.
- **Shows you around.** A short interactive guide on the first launch, which you can skip.
- **English and Vietnamese, °C and °F, light and dark.**

## Light on your Mac

A monitor should not be what keeps your Mac busy. MacVitals changes how much it measures, and how often, with what you are looking at:

| On screen | What it measures | How often | CPU, share of one core |
|---|---|---|---|
| Menu bar only | CPU temperature and load | 5 seconds | **0.3%** |
| Floating window, compact | CPU temperature and load, memory, throttling | 2 seconds | **0.5%** |
| Floating window, full | the above, plus GPU, network, power and battery | 2 seconds | **0.7%** |
| Overview or Battery page | everything except ports and the list of processes; Bluetooth devices only on the Battery page | 2 seconds | **about 1.5%** |
| Ports page | the above, plus the ports | 2 seconds | **about 1.5%** |
| Processes page | everything except ports | 2 seconds | 3–12%, depending on how busy the Mac is |

Heat alerts add one reading, the battery temperature. With the menu bar set to show only the icon, MacVitals wakes every 10 seconds for those alerts and measures nothing else.

- **Hidden means idle.** A window that is closed, minimized or fully covered is neither measured for nor redrawn.
- **Gives memory back.** Pages you have not opened for a minute are let go, and at once when macOS runs short of memory. Memory is counted as in Activity Monitor; it peaks for a moment when a page is first drawn.
- **The costly part runs on demand.** Processes are listed only while a list of them is on screen, or once when an alert needs a name.
- **Smooth without the cost.** Core Animation moves the charts, rings and digits outside the app. Animations stop with Reduce Motion or Low Power Mode.
- **Kind to the battery.** Loose timers let macOS wake the processor once for several apps.

Measured on a MacBook Air M4 with the default 2 second interval, including the helper that lists processes. You can also choose 1 or 5 seconds in Settings.

## Install

You need Apple silicon (any M-series chip, or a MacBook Neo) and macOS 14 or later. Nothing here asks for an administrator password. Pick one way.

### Quick: ready-made

Paste this into Terminal. It downloads the latest release, checks it, installs it and opens the app.

```sh
cd "$(mktemp -d)" &&
curl -fsSL --remote-name-all https://github.com/greenearth2003/macvitals/releases/latest/download/{MacVitals-arm64.zip,macvitals-cli-arm64.tar.gz,SHA256SUMS} &&
shasum -a 256 -c SHA256SUMS &&
mkdir -p ~/Applications ~/.local/bin &&
ditto -xk MacVitals-arm64.zip ~/Applications &&
tar -xzf macvitals-cli-arm64.tar.gz -C ~/.local/bin macvitals &&
open ~/Applications/MacVitals.app
```

The release is not notarized by Apple. If you download the zip with a browser instead, macOS will block the app; use the commands above or build it yourself.

### From source

This needs Apple's Command Line Tools (`xcode-select --install`), not Xcode.

```sh
git clone https://github.com/greenearth2003/macvitals.git
make -C macvitals install
open ~/Applications/MacVitals.app
```

### Let an AI agent do it

Paste this into your AI agent:

```
Install MacVitals on this Mac by following https://github.com/greenearth2003/macvitals/blob/main/INSTALL.md
```

### After installing

The app is in `~/Applications`, the terminal tool in `~/.local/bin`. If your shell cannot find `macvitals`, run this and open a new terminal:

```sh
echo 'export PATH="$HOME/.local/bin:$PATH"' >> ~/.zprofile
```

To update, repeat the install. To remove it, quit MacVitals and run `rm -r ~/Applications/MacVitals.app ~/.local/bin/macvitals`.

## The app

- **Overview**: how hot each part is and how close to its limit, load per core, clock speeds, throttling, memory, network, disk and system power. Efficient cores are green and fast ones blue; any core turns yellow above 50% load, orange above 80% and red above 95%.
- **Where the power comes from**: battery, charger alone with the battery idle, charger while charging, or charger and battery together when the Mac needs more than the charger gives.
- **Heat alerts**: a notification when the CPU stays above 90 °C or the battery above 45 °C for 10 seconds, naming the process that uses the most CPU. Set your own limits, or turn it off, in Settings. The menu bar icon becomes a flame for as long as it is too hot. macOS asks for permission once; if you miss the question, click the crossed-out bell at the top right of the window.
- **Battery**: capacity left, what it was lost to, and where it is heading. Connected Bluetooth devices are listed here with their charge, and marked while they charge or run low.
- **Ports**: MagSafe, USB-C 1, USB-C 2 and so on, and HDMI if your Mac has it. The drawing at the top shows the sides of your Mac with each port in its place; there is one for the MacBook Air, the MacBook Pro and the MacBook Neo, and other Macs get a plain panel. Ports in use are chosen by themselves. Click a port to see only that one, hold ⌘ and click to see several. Each gets a card that names what is plugged in (drive, display, hub, phone, keyboard and so on) with its maker, link speed or resolution, and shows the power through the port and the data read and written.
- **Processes**: the busiest ones, by CPU or memory, with a filter.
- **Guide**: opens by itself the first time, and asks you to click things in the real window. Skip it with Esc; the Help menu brings it back.
- **Floating window**: the key numbers above your other apps, on every Space and over full-screen apps. Double-click to switch between the full and the compact size, drag it anywhere, press ⇧⌘F in MacVitals to show or hide it.
- **Light and dark**: follows macOS, or switch with the sun and moon button at the top right.
- **English and Vietnamese**, **°C and °F**: the VI/EN button at the top right changes the language, Settings has both.
- **Menu bar**: temperature and CPU at a glance. It stays when you close the window. Settings can change what it shows and open MacVitals at login.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/ports-dark.png">
  <img alt="Ports page: the sides of a MacBook Air with its ports, and the power and data rates of the charger, display and hub" src="docs/images/ports-light.png">
</picture>

<p>
  <img width="252" alt="Floating window" src="docs/images/floating-dark.png">
  <img width="252" alt="Compact floating window" src="docs/images/floating-compact-light.png">
</p>

## The terminal tool

It is in English and uses °C.

```sh
macvitals             # live view: q quit, c/m sort by CPU/memory, +/- interval, p pause
macvitals --once      # print once and exit
macvitals --battery   # battery report
macvitals --ports     # what is plugged in, power and data rate of each port
macvitals --accessories  # charge of AirPods and other connected devices
macvitals --sensors   # every raw temperature sensor
```

## How the battery estimate works

It is an estimate, not a measurement, and it shows a range for that reason.

1. **Capacity left** comes from the battery's own gauge. Its nominal value, its raw value and the figure macOS shows rarely agree. The nominal value is the likely case; the highest and the lowest of the three start the best and the worst case.
2. **Cycle wear** uses [Apple's figure](https://support.apple.com/en-us/102888): batteries are designed to keep up to 80% of their capacity at 1000 full cycles. If that rate exceeds everything your battery has lost so far, only the worst case uses it.
3. **Age and heat** get the rest of the loss so far. It is carried forward as time to the power 0.5, 0.75 or 1, the range seen in published ageing tests.
4. **Temperature** scales that part with an Arrhenius law at 55 kJ/mol. Published values for lithium-ion cells run from about 21 to 86 kJ/mol ([Werner et al. 2021](https://doi.org/10.3390/batteries7020028), Table 6), so treat the temperature slider as a direction rather than a promise.

The date the battery entered service matters a lot. MacVitals guesses it from when your user account was created; correct it on the Battery page or with `macvitals --battery --since 2024-09`. A reading is saved every 30 minutes while either tool runs, and after 60 days the measured trend is shown as well. The readings start over by themselves when the battery is replaced.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/battery-dark.png">
  <img alt="Battery page: capacity left, projection with a range, and what heat does to it" src="docs/images/battery-light.png">
</picture>

## Good to know

- **Sensors are undocumented.** Temperatures come from the SMC with a table of keys per chip. Only the M4, and the CPU temperatures of a MacBook Air M2, have been checked against a real machine. The table is based on the one in the [Stats](https://github.com/exelban/stats) project ([notice](THIRD_PARTY_NOTICES.md)). On chips with three kinds of cores, the clock speed of the middle kind is not shown. If yours look wrong, open an issue with the output of `macvitals --sensors`.
- **Ports are undocumented too.** The page was checked on a MacBook Air M4 with a MagSafe charger, a USB hub and a display. Data rates count USB traffic and followed a USB 2.0 test load on the right port; a fast drive, Thunderbolt devices and other Macs have not been tested. HDMI is recognised from how other Macs describe it, and shows the display but no power or data rate. The headphone jack and the SD card slot are drawn but not measured. The picture for a display travels separately and is not counted.
- **Bluetooth devices are read from macOS**, through a function that is not documented, and need no Bluetooth permission. Checked with AirPods 4 on a MacBook Air M2; other devices have not been tested. A device that does not tell macOS its charge is not listed. The case of AirPods is shown only while macOS knows its charge.
- **CPU power in watts is missing** because macOS gives it only to administrators. System power is shown instead.
- **Privacy.** MacVitals makes no network connections. Battery readings stay in `~/Library/Application Support/macvitals`.

## Tiếng Việt

<img alt="Giao diện tiếng Việt" src="docs/images/overview-vi.png">

MacVitals theo dõi nhiệt độ (°C hoặc °F), CPU, GPU, RAM, mạng, ổ đĩa, điện năng, các cổng USB-C và ước tính tốc độ chai pin cho máy Mac dùng chip Apple. Không cần mật khẩu quản trị, nên chạy được cả trên máy do công ty quản lý.

### Điểm nổi bật

- **Rất nhẹ máy.** Chỉ tốn khoảng 0,3% một nhân CPU khi nằm trên thanh menu, 1,5% khi mở cửa sổ chính, khoảng 45 đến 75 MB RAM, app chỉ nặng hơn 1 MB.
- **Hiện gì đo nấy.** Mỗi chế độ chỉ đo những số đang hiển thị. Đóng hoặc thu nhỏ cửa sổ là app tự giảm việc, không chiếm tài nguyên vô ích.
- **Tự trả lại RAM.** Trang nào một phút không mở tới thì app trả lại bộ nhớ của trang đó, và trả ngay khi macOS báo thiếu RAM.
- **Biết đang cắm gì.** Hình vẽ đúng dòng MacBook của bạn, cổng nào nằm đúng chỗ cổng đó. Bấm vào cổng để xem đang cắm thiết bị gì, nguồn vào hay nguồn ra bao nhiêu watt, đọc và ghi nhanh cỡ nào.
- **Biết pin chai ra sao.** Dung lượng còn lại, chai vì đâu, và dự báo cho các năm tới.
- **Biết pin của thiết bị Bluetooth.** AirPods hiện riêng từng tai và hộp sạc, cùng chuột, bàn phím, tai nghe nào có báo pin cho macOS.
- **Biết máy đang lấy điện từ đâu.** Từ pin, thẳng từ bộ sạc để pin nghỉ, hay từ cả hai.
- **Cảnh báo khi nóng.** Bạn tự đặt ngưỡng cho CPU và pin, thông báo kèm tên ứng dụng đang chạy nặng nhất.
- **Gọn gàng.** Nằm trên thanh menu, hoặc trong cửa sổ nổi thu nhỏ được.
- **Có hướng dẫn lần đầu mở app.** Bấm thử ngay trên cửa sổ thật, bỏ qua lúc nào cũng được, xem lại trong menu Trợ giúp.
- **Không cần mật khẩu quản trị, không kết nối mạng.** Số liệu chỉ nằm trên máy bạn.

| Đang hiển thị | App đo những gì | Bao lâu một lần | CPU (một nhân) |
|---|---|---|---|
| Chỉ thanh menu | Nhiệt độ và mức dùng CPU | 5 giây | **0,3%** |
| Cửa sổ nổi thu gọn | Thêm RAM và tình trạng giảm tốc | 2 giây | **0,5%** |
| Cửa sổ nổi đầy đủ | Thêm GPU, mạng, điện năng và pin | 2 giây | **0,7%** |
| Trang Tổng quan hoặc Pin | Tất cả, trừ các cổng và danh sách ứng dụng | 2 giây | **khoảng 1,5%** |
| Trang Cổng kết nối | Như trên, thêm các cổng | 2 giây | **khoảng 1,5%** |
| Trang Ứng dụng | Tất cả, trừ các cổng | 2 giây | 3–12%, tùy máy đang bận cỡ nào |

### Cài đặt và sử dụng

**Đổi sang tiếng Việt:** bấm nút **VI** ở góc trên bên phải cửa sổ. Trong Cài đặt có thể chọn ngôn ngữ, đơn vị °C hoặc °F và ngưỡng cảnh báo nhiệt.

**Cài nhanh:** mở Terminal, dán khối lệnh ở mục [Quick: ready-made](#quick-ready-made). Lệnh sẽ tải bản mới nhất, kiểm tra, cài đặt rồi mở ứng dụng. Không nên tải file zip bằng trình duyệt, vì macOS sẽ chặn ứng dụng chưa được Apple công chứng.

**Nhờ AI Agent cài:** dán câu lệnh ở mục [Let an AI agent do it](#let-an-ai-agent-do-it) vào AI Agent bạn đang dùng.

Ứng dụng nằm trong `~/Applications`, công cụ dòng lệnh là `~/.local/bin/macvitals`. Nếu máy báo không tìm thấy lệnh `macvitals`, chạy lệnh `echo` ở mục [After installing](#after-installing) rồi mở cửa sổ Terminal mới.

Ứng dụng báo khi CPU trên 90 °C hoặc pin trên 45 °C; có thể đổi hai ngưỡng này trong Cài đặt.

Con số về pin là ước tính theo số chu kỳ sạc, tuổi pin và nhiệt độ, không phải phép đo. Hãy sửa lại ngày bắt đầu dùng pin ở trang Pin để kết quả sát hơn.

## Contributing

[CONTRIBUTING.md](CONTRIBUTING.md) explains the code and how to build and test it. Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

[MIT](LICENSE). Third-party notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
