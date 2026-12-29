import AppKit

struct SensorReading: Identifiable, Equatable {
    let id: Int
    let name: String
    let now: Double?
    let max: Double?
    let warn: Double
    let crit: Double
    let stale: Bool

    enum Level { case normal, warm, hot }
    var level: Level {
        guard let now, !stale else { return .normal }
        return now >= crit ? .hot : now >= warn ? .warm : .normal
    }
    /// 0 at room temperature, 1 at the critical point.
    var heat: Double {
        guard let now else { return 0 }
        return Swift.min(1, Swift.max(0, (now - 25) / (crit - 25)))
    }
}

struct ProcessRow: Identifiable, Equatable {
    let id: Int32
    let name: String
    let cpu: Double
    let memory: Double
}

/// What the Mac is running on right now.
enum PowerSource: Int32 {
    case battery, charging, charger, both
    var icon: String {
        switch self {
        case .battery: "battery.75percent"
        case .charging: "battery.100percent.bolt"
        case .charger: "powerplug.fill"
        case .both: "bolt.trianglebadge.exclamationmark"
        }
    }
    var short: String {
        switch self {
        case .battery: tr("On battery")
        case .charging: tr("Charging")
        case .charger: tr("Charger only")
        case .both: tr("Charger + battery")
        }
    }
    var explanation: String {
        switch self {
        case .battery: tr("The battery alone powers the Mac.")
        case .charging: tr("The charger powers the Mac and fills the battery.")
        case .charger: tr("The charger powers the Mac directly. The battery is idle, which spares it.")
        case .both: tr("The Mac needs more than the charger gives, so the battery helps out.")
        }
    }
}

struct PortReading: Identifiable, Equatable {
    struct Power: Equatable { var watts = 0.0, volts = 0.0, amps = 0.0 }
    let id: UInt64
    let name: String, place: String, link: String
    let magsafe: Bool, connected: Bool, wet: Bool, waiting: Bool, charging: Bool
    let toDevice: Power?, fromCharger: Power?
    let chargerWatts: Double?, chargerVolts: Double?
    let read: Double?, write: Double?     // bytes per second into and out of the Mac
    var devices: [DeviceReading] = []

    var used: Bool { connected || wet || waiting }
    /// Where on the Mac it is, or "" if macOS does not say.
    var spot: String {
        switch place {
        case "left": tr("left")
        case "left, near screen": tr("left, near screen")
        case "left, far from screen": tr("left, far from screen")
        case "right": tr("right")
        case "right, near screen": tr("right, near screen")
        case "right, far from screen": tr("right, far from screen")
        default:     // a Mac without a lid: words of macOS, such as "back-left"
            place.split(separator: "-").compactMap { ["left": tr("left"), "right": tr("right"), "front": tr("front"), "rear": tr("rear"), "back": tr("rear")][$0] }.joined(separator: ", ")
        }
    }
}

struct DeviceReading: Identifiable, Equatable {
    let id: UInt64
    let kind: DeviceKind
    let name: String, maker: String
    let depth: Int
    let link: Double?                     // bits per second
    let read: Double?, write: Double?     // bytes per second
    let screen: String?                   // "1920 × 1080, 75 Hz"

    var kindName: String {
        switch kind {
        case DEVICE_CHARGER: tr("Charger")
        case DEVICE_DISPLAY: tr("Display")
        case DEVICE_HUB: tr("Hub")
        case DEVICE_STORAGE: tr("Storage")
        case DEVICE_CAMERA: tr("Camera")
        case DEVICE_PHONE: tr("Phone or camera")
        case DEVICE_PRINTER: tr("Printer")
        case DEVICE_NETWORK: tr("Network adapter")
        case DEVICE_AUDIO: tr("Audio device")
        case DEVICE_KEYBOARD: tr("Keyboard")
        case DEVICE_MOUSE: tr("Mouse")
        case DEVICE_INPUT: tr("Input device")
        case DEVICE_ADAPTER: tr("Video adapter")
        case DEVICE_THUNDERBOLT: tr("Thunderbolt or USB4 device")
        default: tr("Unknown device")
        }
    }
    var icon: String {
        switch kind {
        case DEVICE_CHARGER: "powerplug.fill"
        case DEVICE_DISPLAY: "display"
        case DEVICE_HUB: "point.3.connected.trianglepath.dotted"
        case DEVICE_STORAGE: "externaldrive.fill"
        case DEVICE_CAMERA: "web.camera.fill"
        case DEVICE_PHONE: "iphone"
        case DEVICE_PRINTER: "printer.fill"
        case DEVICE_NETWORK: "network"
        case DEVICE_AUDIO: "headphones"
        case DEVICE_KEYBOARD: "keyboard.fill"
        case DEVICE_MOUSE: "computermouse.fill"
        case DEVICE_INPUT: "hand.tap.fill"
        case DEVICE_THUNDERBOLT: "bolt.horizontal.fill"
        default: "cable.connector"
        }
    }
}

/// A connected device that tells macOS its charge.
struct AccessoryReading: Identifiable, Equatable {
    struct Charge: Identifiable, Equatable { let id: Int, percent: Int, charging: Bool, low: Bool }     // id: PART_*
    let id: String
    let kind: AccessoryKind
    let appleProduct: Int
    let name: String
    let charges: [Charge]

    var kindName: String {
        switch kind {
        case ACCESSORY_HEADPHONES: tr("Headphones")
        case ACCESSORY_SPEAKER: tr("Speaker")
        case ACCESSORY_KEYBOARD: tr("Keyboard")
        case ACCESSORY_MOUSE: tr("Mouse")
        case ACCESSORY_TRACKPAD: tr("Trackpad")
        case ACCESSORY_PHONE: tr("Phone")
        case ACCESSORY_WATCH: tr("Watch")
        case ACCESSORY_GAMEPAD: tr("Game controller")
        case ACCESSORY_STYLUS: tr("Stylus")
        default: tr("Unknown device")
        }
    }
    var icon: String {
        switch kind {
        case ACCESSORY_HEADPHONES: Self.available(buds.pair)
        case ACCESSORY_SPEAKER: "hifispeaker.fill"
        case ACCESSORY_KEYBOARD: "keyboard.fill"
        case ACCESSORY_MOUSE: "computermouse.fill"
        case ACCESSORY_TRACKPAD: "rectangle.and.hand.point.up.left.fill"
        case ACCESSORY_PHONE: "iphone"
        case ACCESSORY_WATCH: "applewatch"
        case ACCESSORY_GAMEPAD: "gamecontroller.fill"
        case ACCESSORY_STYLUS: "pencil.tip"
        default: "dot.radiowaves.left.and.right"
        }
    }

    /// The picture of one part, or nil for a device in one piece.
    func icon(of part: Int) -> String? {
        switch part {
        case Int(PART_LEFT.rawValue): Self.available(buds.left)
        case Int(PART_RIGHT.rawValue): Self.available(buds.right)
        case Int(PART_CASE.rawValue): Self.available(buds.box)
        default: nil
        }
    }
    /// Pictures that look like the real thing, best first: older systems lack the newer ones.
    private var buds: (pair: [String], left: [String], right: [String], box: [String]) {
        switch appleProduct {
        case 0x2002, 0x200F: (["airpods"], ["airpod.left"], ["airpod.right"], ["airpods.chargingcase.fill"])
        case 0x2013: (["airpods.gen3"], ["airpod.gen3.left"], ["airpod.gen3.right"], ["airpods.gen3.chargingcase.wireless.fill"])
        case 0x2019, 0x201B: (["airpods.gen4", "airpods.gen3"], ["airpods.gen4.left", "airpod.gen3.left"], ["airpods.gen4.right", "airpod.gen3.right"],
                              ["airpods.gen4.chargingcase.wireless.fill", "airpods.gen3.chargingcase.wireless.fill"])
        case 0x200E, 0x2014, 0x2024, 0x2027: (["airpodspro"], ["airpodpro.left"], ["airpodpro.right"], ["airpodspro.chargingcase.wireless.fill"])
        case 0x200A, 0x201F: (["airpodsmax"], [], [], [])
        default: ([charges.count > 1 ? "earbuds" : "headphones"], ["earbud.left", "earbuds"], ["earbud.right", "earbuds"], ["earbuds.case.fill"])
        }
    }
    private static func available(_ names: [String]) -> String {
        names.first { NSImage(systemSymbolName: $0, accessibilityDescription: nil) != nil } ?? "headphones"
    }
}

struct Snapshot {
    var tick = 0
    var cores: [Double] = []
    var slowCores = 0
    var coreNames: [String] = []
    var slowName = "Efficiency", fastName = "Performance"
    var cpu = 0.0
    var load = [0.0, 0.0, 0.0]
    var slowGHz: Double?, fastGHz: Double?
    var gpu: Double?, gpuWatts: Double?, systemWatts: Double?
    var memTotal = 1.0, memApp = 0.0, memWired = 0.0, memCompressed = 0.0, swap = 0.0
    var memPressure = 1
    var netIn = 0.0, netOut = 0.0, diskRead = 0.0, diskWrite = 0.0
    var diskFree = 0.0, diskTotal = 1.0
    var batteryPercent: Int?, batteryMinutes: Int?
    var charging = false
    var source: PowerSource?       // nil on a Mac without a battery
    var batteryWatts = 0.0, adapterWatts: Double?
    var thermal = -1
    var sensors: [SensorReading] = []
    var processes: [ProcessRow] = []
    var ports: [PortReading]?      // nil until they are measured
    var accessories: [AccessoryReading]?     // nil until they are measured
    var boot = Date()

    var memUsed: Double { memApp + memWired + memCompressed }
    var memFraction: Double { memUsed / memTotal }
    func sensor(_ index: Int) -> SensorReading? { sensors.first { $0.id == index } }
    var ready: Bool { tick > 0 }
}

struct History {
    static let capacity = 90
    var cpu: [Double] = [], gpu: [Double] = [], cpuTemp: [Double] = [], batteryTemp: [Double] = [], power: [Double] = []
    var netIn: [Double] = [], netOut: [Double] = [], diskRead: [Double] = [], diskWrite: [Double] = []

    struct PortTraces { var input: [Double] = [], output: [Double] = [], read: [Double] = [], write: [Double] = [] }
    var ports: [UInt64: PortTraces] = [:]

    /// `sampled` says what was measured; the rest gets a gap (NaN) instead of an invented value.
    mutating func append(_ s: Snapshot, sampled: Int) {
        func push(_ list: inout [Double], _ value: Double?, _ need: Int) {
            list.append(sampled & need == 0 ? .nan : value ?? list.last { $0.isFinite } ?? 0)
            // One more than is visible, so the oldest point leaves the chart instead of vanishing.
            if list.count > Self.capacity + 1 { list.removeFirst() }
        }
        push(&cpu, s.cpu, S_CPU)
        push(&gpu, s.gpu, S_GPU)
        push(&cpuTemp, s.sensor(T_PCPU)?.now ?? s.sensor(T_SOC)?.now, S_TEMP_CPU | S_TEMPS)
        push(&batteryTemp, s.sensor(T_BATT)?.now, S_TEMPS | S_TEMP_BATT)
        push(&power, s.systemWatts, S_POWER)
        push(&netIn, s.netIn, S_NET)
        push(&netOut, s.netOut, S_NET)
        push(&diskRead, s.diskRead, S_DISK)
        push(&diskWrite, s.diskWrite, S_DISK)
        for id in Set(ports.keys).union((s.ports ?? []).map(\.id)) {
            let port = s.ports?.first { $0.id == id }
            push(&ports[id, default: PortTraces()].input, port?.fromCharger?.watts ?? 0, S_PORTS)
            push(&ports[id, default: PortTraces()].output, port?.toDevice?.watts ?? 0, S_PORTS)
            push(&ports[id, default: PortTraces()].read, port?.read ?? 0, S_PORTS)
            push(&ports[id, default: PortTraces()].write, port?.write ?? 0, S_PORTS)
        }
    }
}

/// Swift face of the C wear model. The model functions are pure, so they are safe on any thread.
struct Battery {
    enum Scenario: Int32, CaseIterable { case best, likely, worst }
    var wear: BatteryWear
    var since: Date

    var health: Double { value(.likely) }
    var macOSHealth: Double? { wear.health_macos > 0 ? wear.health_macos : nil }
    var averageTemp: Double? { wear.temp_avg > 0 ? wear.temp_avg : nil }
    var trend: Double? { wear.trend == -1 ? nil : wear.trend }

    func value(_ s: Scenario) -> Double { withUnsafePointer(to: wear) { wear_health($0, s.rawValue) } }
    func fromCycles(_ s: Scenario) -> Double { withUnsafePointer(to: wear) { wear_from_cycles($0, s.rawValue) } }
    func project(_ s: Scenario, years: Double, temp: Double?) -> Double {
        withUnsafePointer(to: wear) { wear_project($0, s.rawValue, years, temp ?? -1) }
    }
    func years(_ s: Scenario, to health: Double, temp: Double?) -> Double {
        withUnsafePointer(to: wear) { wear_years_to($0, s.rawValue, health, temp ?? -1) }
    }
}
