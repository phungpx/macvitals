import CoreGraphics
import Foundation

/// Owns the C core. Everything that touches its global state runs on `queue`.
final class Sampler: @unchecked Sendable {
    let queue = DispatchQueue(label: "macvitals.sampler", qos: .utility)
    private var timer: DispatchSourceTimer?
    private var tick = 0
    private var last = 0.0, measured = [Double](repeating: 0, count: 16)     // when, by the bit of each S_ value

    /// What to measure, and how often. Smaller views need less, so they cost less.
    struct Demand: Equatable { var what = S_CPU | S_TEMP_CPU, seconds = 5.0 }
    private var demand = Demand()                                   // only used on `queue`
    private var deliver: ((Snapshot, Int, Battery?) -> Void)?

    func start(supported: @escaping (Bool) -> Void, deliver: @escaping (Snapshot, Int, Battery?) -> Void) {
        queue.async { [self] in
            let ok = vitals_open()
            DispatchQueue.main.async { supported(ok) }
            guard ok else { return }
            self.deliver = deliver
            let t = DispatchSource.makeTimerSource(queue: queue)
            t.setEventHandler { [self] in sample() }
            timer = t
            schedule(in: 0.5)
            t.resume()
        }
    }

    private func schedule(in delay: Double) {
        // Loose timing lets macOS wake the processor once for several apps.
        timer?.schedule(deadline: .now() + delay, repeating: demand.seconds, leeway: .milliseconds(Int(demand.seconds * 100)))
    }

    private func sample() {
        vitals_sample(Int32(demand.what))
        last = ProcessInfo.processInfo.systemUptime
        for bit in 0..<16 where demand.what & (1 << bit) != 0 { measured[bit] = last }
        tick += 1
        let snapshot = read(), what = demand.what, deliver = deliver
        DispatchQueue.main.async { deliver?(snapshot, what, nil) }
        // Reading battery health launches system_profiler now and then, so the numbers above go out first.
        if wear_log() || tick == 1 {
            let battery = Self.battery()
            DispatchQueue.main.async { deliver?(snapshot, what, battery) }
        }
    }

    func setDemand(_ new: Demand) {
        queue.async { [self] in
            guard new != demand else { return }
            // What was measured a moment ago can wait for the next round, so moving the pointer over the tabs costs nothing.
            let now = ProcessInfo.processInfo.systemUptime
            let missing = (0..<16).filter { now - measured[$0] > new.seconds }.reduce(0) { $0 | 1 << $1 } & new.what & ~demand.what
            let added = missing & ~S_PROCS
            demand = new
            guard timer != nil else { return }
            // Rates and loads need two readings: take the first now and the second shortly after.
            if added != 0 { vitals_sample(Int32(added)) }
            schedule(in: added != 0 ? 0.4 : missing != 0 ? 0 : max(0, last + new.seconds - now))
        }
    }

    /// Name of the process using the most CPU, looked up once.
    func busiest(done: @escaping (String?) -> Void) {
        queue.async {
            vitals_sample(Int32(S_PROCS))
            var top = -1
            withUnsafeBytes(of: &procs) { raw in
                let list = raw.bindMemory(to: Proc.self)
                top = (0..<Int(nprocs)).max { list[$0].cpu < list[$1].cpu } ?? -1
            }
            let name = top < 0 ? nil : String(cString: vitals_proc_name(Int32(top)))
            DispatchQueue.main.async { done(name) }
        }
    }

    func setSince(_ date: Date, done: @escaping (Battery?) -> Void) {
        let c = Calendar(identifier: .gregorian).dateComponents([.year, .month, .day], from: date)
        queue.async {
            _ = wear_set_since(Int32(c.year ?? 0), Int32(c.month ?? 0), Int32(c.day ?? 1))
            let battery = Self.battery()
            DispatchQueue.main.async { done(battery) }
        }
    }

    private static func battery() -> Battery? {
        let wear = wear_read()
        return wear.present ? Battery(wear: wear, since: Date(timeIntervalSince1970: Double(wear_since(nil)))) : nil
    }

    private func read() -> Snapshot {
        func some(_ v: Double) -> Double? { v < 0 ? nil : v }
        let v = vitals
        var s = Snapshot()
        s.tick = tick
        s.cores = (0..<v.cores).map { vitals_core($0) }
        s.slowCores = Int(v.ecores)
        s.coreNames = (0..<v.cores).map { String(cString: vitals_core_name($0)) }
        (s.slowName, s.fastName) = (String(cString: vitals_slow_name()), String(cString: vitals_fast_name()))
        s.cpu = v.cpu
        s.load = [v.load.0, v.load.1, v.load.2]
        (s.slowGHz, s.fastGHz) = (some(v.ghz_e), some(v.ghz_p))
        (s.gpu, s.gpuWatts, s.systemWatts) = (some(v.gpu), some(v.gpu_w), some(v.sys_w))
        (s.memTotal, s.memApp, s.memWired, s.memCompressed) = (max(v.mem_total, 1), v.mem_app, v.mem_wired, v.mem_comp)
        (s.swap, s.memPressure) = (v.swap_used, Int(v.mem_pressure))
        (s.netIn, s.netOut, s.diskRead, s.diskWrite) = (v.net_in, v.net_out, v.disk_r, v.disk_w)
        (s.diskFree, s.diskTotal) = (v.fs_free, max(v.fs_total, 1))
        s.batteryPercent = v.batt_pct < 0 ? nil : Int(v.batt_pct)
        s.batteryMinutes = v.batt_min > 0 ? Int(v.batt_min) : nil
        (s.charging, s.thermal) = (v.batt_charging, Int(v.thermal))
        s.source = v.batt_pct < 0 ? nil : PowerSource(rawValue: v.power)
        (s.batteryWatts, s.adapterWatts) = (v.batt_w, some(v.adapter_w))
        s.boot = Date(timeIntervalSince1970: Double(v.boot))
        s.sensors = withUnsafeBytes(of: &sensors) { raw in
            raw.bindMemory(to: Sensor.self).enumerated().map { i, c in
                SensorReading(id: i, name: String(cString: c.name), now: some(c.now), max: some(c.max), warn: c.warn, crit: c.crit, stale: c.stale)
            }
        }
        if demand.what & S_PORTS != 0 || tick == 1 { s.ports = Self.readPorts() }     // everything was measured once at launch
        if demand.what & S_ACCESSORIES != 0 || tick == 1 { s.accessories = Self.readAccessories() }
        if demand.what & S_PROCS != 0 { s.processes = withUnsafeBytes(of: &procs) { raw in
            let list = raw.bindMemory(to: Proc.self)
            return (0..<Int(nprocs)).map {
                ProcessRow(id: list[$0].pid, name: String(cString: vitals_proc_name(Int32($0))), cpu: Double(list[$0].cpu), memory: Double(list[$0].rss_kb) * 1024)
            }
        } }
        return s
    }

    /// C arrays arrive as tuples.
    private static func text<T>(_ chars: T) -> String { withUnsafeBytes(of: chars) { String(decoding: $0.prefix { $0 != 0 }, as: UTF8.self) } }

    private static func readAccessories() -> [AccessoryReading] {
        withUnsafeBytes(of: &accessories) { raw in
            raw.bindMemory(to: Accessory.self).prefix(Int(naccessories)).map { a in
                let charges = withUnsafeBytes(of: a.charge) { Array($0.bindMemory(to: AccessoryCharge.self)) }
                return AccessoryReading(id: text(a.id), kind: a.kind, appleProduct: Int(a.apple_product), name: text(a.name), charges: charges.enumerated().filter { $0.element.percent >= 0 }.map {
                    .init(id: $0.offset, percent: Int($0.element.percent), charging: $0.element.charging, low: $0.element.low)
                })
            }
        }
    }

    private static func readPorts() -> [PortReading] {
        func some(_ v: Double) -> Double? { v < 0 ? nil : v }
        var found = withUnsafeBytes(of: &ports) { raw in
            raw.bindMemory(to: Port.self).prefix(Int(nports)).map { p in
                PortReading(id: p.id, name: text(p.name), place: text(p.place), link: text(p.link),
                            magsafe: p.magsafe, connected: p.connected, wet: p.wet, waiting: p.waiting, charging: p.charging,
                            toDevice: p.connected && p.out_w >= 0 ? .init(watts: p.out_w, volts: p.out_v, amps: p.out_a) : nil,
                            fromCharger: p.charging && p.in_w >= 0 ? .init(watts: p.in_w, volts: p.in_v, amps: p.in_a) : nil,
                            chargerWatts: some(p.in_max_w), chargerVolts: some(p.in_max_v), read: some(p.in), write: some(p.out))
            }
        }
        withUnsafeBytes(of: &port_devices) { raw in
            for d in raw.bindMemory(to: PortDevice.self).prefix(Int(nport_devices)) where found.indices.contains(Int(d.port)) {
                found[Int(d.port)].devices.append(DeviceReading(id: d.id, kind: d.kind, name: text(d.name), maker: text(d.maker), depth: Int(d.depth), link: some(d.link),
                                                                read: some(d.in), write: some(d.out), screen: d.kind == DEVICE_DISPLAY ? screen(model: d.product, serial: d.serial) : nil))
            }
        }
        return found
    }

    /// The pixels of the panel, whatever size the user has scaled the picture to.
    private static func screen(model: Int64, serial: Int64) -> String? {
        var ids = [CGDirectDisplayID](repeating: 0, count: 16), count: UInt32 = 0
        CGGetOnlineDisplayList(16, &ids, &count)
        let same = ids.prefix(Int(count)).filter { Int64(CGDisplayModelNumber($0)) == model }
        guard let id = same.first(where: { Int64(CGDisplaySerialNumber($0)) == serial }) ?? same.first, let mode = CGDisplayCopyDisplayMode(id) else { return nil }
        let modes = CGDisplayCopyAllDisplayModes(id, nil) as? [CGDisplayMode] ?? []
        let native: CGDisplayMode = modes.filter { $0.ioFlags & UInt32(kDisplayModeNativeFlag) != 0 }.max(by: { $0.pixelWidth < $1.pixelWidth }) ?? mode
        let size = "\(native.pixelWidth) × \(native.pixelHeight)"
        return mode.refreshRate > 0 ? size + fmt(", %.0f Hz", mode.refreshRate) : size
    }
}
