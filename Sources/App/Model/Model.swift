import IOKit
import SwiftUI

/// Menu bar text, apart from the model so the menu bar redraws only when the text changes.
@MainActor
final class MenuTitle: ObservableObject {
    @Published private(set) var text = ""
    @Published private(set) var hot = false
    func set(_ new: String) { if new != text { text = new } }
    func set(hot new: Bool) { if new != hot { hot = new } }
}

/// What one window shows. Each window has its own, so one that is hidden is not rebuilt because another is open.
@MainActor
final class Feed: ObservableObject {
    @Published private(set) var now = Snapshot()
    private(set) var history = History()      // changes together with `now`
    func show(_ snapshot: Snapshot, _ past: History) {
        history = past
        now = snapshot
    }
}

/// The pages of the main window. A page is built when the pointer reaches its tab, before the click, and then kept:
/// switching only fades it in. Hidden pages get no new data, so they take memory and nothing else, and after a minute not even that.
@MainActor
final class Pages: ObservableObject {
    enum Section: String, CaseIterable, Identifiable {
        case overview = "Overview", battery = "Battery", ports = "Ports", processes = "Processes"
        var id: Self { self }
        var title: String {
            switch self {
            case .overview: tr("Overview")
            case .battery: tr("Battery")
            case .ports: tr("Ports")
            case .processes: tr("Processes")
            }
        }
        var icon: String {
            switch self {
            case .overview: "gauge.with.dots.needle.50percent"
            case .battery: "battery.75percent"
            case .ports: "cable.connector"
            case .processes: "list.bullet.rectangle"
            }
        }
    }

    @Published private(set) var current = Section.overview
    @Published private(set) var built: Set<Section> = [.overview]
    /// The page under the pointer. It is measured too, so that it opens with fresh numbers.
    private(set) var next: Section?
    private let feeds = Dictionary(uniqueKeysWithValues: Section.allCases.map { ($0, Feed()) })
    fileprivate var changed: () -> Void = {}, released: () -> Void = {}
    private var tidying: DispatchWorkItem?

    func feed(_ page: Section) -> Feed { feeds[page]! }
    var measured: Set<Section> { Set([current, next].compactMap { $0 }) }

    func open(_ page: Section) {
        guard page != current else { return }
        guard built.contains(page) else {
            built.insert(page)
            return DispatchQueue.main.async { self.open(page) }      // built first, then faded in without a hitch
        }
        current = page
        next = nil
        changed()
        tidyLater()
    }
    func prepare(_ page: Section?) {
        let page = page == current ? nil : page
        guard page != next else { return }
        next = page
        if let page { built.insert(page) }
        changed()
        tidyLater()
    }
    /// Lets go of the hidden pages: they would slow down resizing, and a closed window needs none.
    func keepOnlyCurrent() {
        if built != [current] { built = [current] }
        if next != nil { next = nil; changed() }
        released()
    }
    /// Someone who goes back and forth gets every page at once. Someone who stays on one gets the memory of the others back.
    private func tidyLater() {
        tidying?.cancel()
        let work = DispatchWorkItem { [weak self] in self?.keepOnlyCurrent() }
        tidying = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 60, execute: work)
    }
}

@MainActor
final class Model: ObservableObject {
    @Published private(set) var battery: Battery?
    @Published private(set) var supported = true
    let pages = Pages()

    enum Viewer { case main, menu, floating, pill }     // pill: the floating window at its compact size
    private let menuFeed = Feed(), floatingFeed = Feed()
    func feed(_ viewer: Viewer) -> Feed {
        switch viewer {
        case .main: pages.feed(pages.current)
        case .menu: menuFeed
        case .floating, .pill: floatingFeed
        }
    }
    /// False once the main window is closed, so its contents can be let go.
    @Published var mainOpen = true { didSet { if !mainOpen { pages.keepOnlyCurrent() } } }
    private var viewers: Set<Viewer> = []
    private var latest = Snapshot(), latestHistory = History()

    let chip: String
    private(set) var macName = ""      // "MacBook Air (13-inch, M4, 2025)"
    let menuTitle = MenuTitle(), alerts = HeatAlerts()
    private var titleChanged = Date.distantPast
    private let sampler = Sampler()
    private var icons: [Int32: NSImage?] = [:]
    private let shortage = DispatchSource.makeMemoryPressureSource(eventMask: [.warning, .critical], queue: .main)
    /// Replaces process names in screenshots, so they never show what is running on this Mac.
    static let demo = CommandLine.arguments.contains("--snapshot")

    init() {
        var brand = [CChar](repeating: 0, count: 64), size = 64
        sysctlbyname("machdep.cpu.brand_string", &brand, &size, nil, 0)
        chip = String(cString: brand)
        let product = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/product")
        if let data = IORegistryEntryCreateCFProperty(product, "product-name" as CFString, nil, 0)?.takeRetainedValue() as? Data { macName = String(decoding: data.prefix { $0 != 0 }, as: UTF8.self) }
        IOObjectRelease(product)
        pages.changed = { [weak self] in self?.pagesChanged() }
        pages.released = { [weak self] in if let self, pages.current != .processes { icons = [:] } }
        shortage.setEventHandler { [pages] in MainActor.assumeIsolated { pages.keepOnlyCurrent() } }
        shortage.activate()
        updateDemand()
        sampler.start(supported: { [weak self] in self?.supported = $0 }) { [weak self] snapshot, sampled, battery in
            self?.receive(snapshot, sampled, battery)
        }
    }

    private static var interval: Double {
        let saved = UserDefaults.standard.double(forKey: "interval")
        return demo ? 2 : saved >= 1 ? saved : 2
    }

    private func receive(_ snapshot: Snapshot, _ sampled: Int, _ battery: Battery?) {
        if let battery { self.battery = battery }
        guard snapshot.tick > latest.tick else { return }
        let before = latest
        latest = snapshot
        // Pages open with what was last known instead of nothing.
        latest.ports = snapshot.ports ?? before.ports
        latest.accessories = snapshot.accessories ?? before.accessories
        if sampled & S_PROCS == 0 { latest.processes = before.processes }
        if Self.demo {
            let names = ["Xcode", "Safari", "WindowServer", "Music", "kernel_task", "Mail", "Photos", "Finder", "Spotlight", "Terminal", "Notes", "Maps"]
            latest.processes = snapshot.processes.prefix(names.count).enumerated().map {
                ProcessRow(id: Int32(400 + $0.offset * 37), name: names[$0.offset], cpu: $0.element.cpu, memory: $0.element.memory)
            }
        }
        if Self.demo {      // nor what is plugged in
            for i in (latest.ports ?? []).indices {
                latest.ports![i].devices = latest.ports![i].devices.map { DeviceReading(id: $0.id, kind: $0.kind, name: "", maker: "", depth: $0.depth, link: $0.link, read: $0.read, write: $0.write, screen: $0.screen) }
            }
        }
        if Self.demo { latest.accessories = latest.accessories?.map { AccessoryReading(id: $0.id, kind: $0.kind, appleProduct: $0.appleProduct, name: "", charges: $0.charges) } }
        latestHistory.append(latest, sampled: sampled)
        // Redrawing the menu bar costs more than measuring, so it keeps to a slow pulse.
        if Date().timeIntervalSince(titleChanged) >= 4.5 { updateMenuTitle() }
        if !Self.demo {
            alerts.check(latest, busiest: sampler.busiest)
            menuTitle.set(hot: alerts.hot)
        }
        for viewer in viewers { feed(viewer).show(latest, latestHistory) }
        if viewers.contains(.main), let next = pages.next { pages.feed(next).show(latest, latestHistory) }
    }

    private func pagesChanged() {
        updateDemand()
        if latest.ready { for page in pages.measured { pages.feed(page).show(latest, latestHistory) } }
    }

    var hasBattery: Bool { !latest.ready || latest.batteryPercent != nil }

    func updateMenuTitle() {
        guard latest.ready else { return }
        titleChanged = Date()
        let temp = Format.temp(latest.sensor(T_PCPU)?.now ?? latest.sensor(T_SOC)?.now), cpu = Format.percent(latest.cpu)
        switch UserDefaults.standard.string(forKey: "menuBar") {
        case "temp": menuTitle.set(temp)
        case "cpu": menuTitle.set(cpu)
        case "icon": menuTitle.set("")
        default: menuTitle.set("\(temp) \(cpu)")
        }
    }

    func setViewers(_ new: Set<Viewer>) {
        guard new != viewers else { return }
        let appeared = new.subtracting(viewers)
        viewers = new
        updateDemand()
        if latest.ready { for viewer in appeared { feed(viewer).show(latest, latestHistory) } }
    }

    /// Asks the sampler for what is on screen and nothing else.
    func updateDemand() {
        var demand = Sampler.Demand(what: 0, seconds: Self.interval)
        for viewer in viewers {
            let shown: Int = switch viewer {
            case .main where Self.demo: S_ALL     // no gaps in the charts of the screenshots
            case .main: S_ALL & ~(pages.measured.contains(.processes) ? 0 : S_PROCS) & ~(pages.measured.contains(.ports) ? 0 : S_PORTS) & ~(pages.measured.contains(.battery) ? 0 : S_ACCESSORIES)
            case .menu: S_CPU | S_MEM | S_GPU | S_TEMP_CPU | S_THERMAL | S_BATTERY | S_PROCS
            case .floating: S_CPU | S_MEM | S_GPU | S_TEMP_CPU | S_THERMAL | S_BATTERY | S_NET | S_POWER
            case .pill: S_CPU | S_MEM | S_TEMP_CPU | S_THERMAL
            }
            demand.what |= shown
        }
        // The menu bar alone does not need a fast pulse.
        if viewers.isEmpty { demand.seconds = max(demand.seconds, 5) }
        switch UserDefaults.standard.string(forKey: "menuBar") {
        case "temp": demand.what |= S_TEMP_CPU
        case "cpu": demand.what |= S_CPU
        case "icon": if viewers.isEmpty { demand.seconds = HeatAlerts.enabled ? 10 : 60 }     // only alerts and the battery log are left
        default: demand.what |= S_CPU | S_TEMP_CPU
        }
        if HeatAlerts.enabled { demand.what |= S_TEMP_CPU | S_TEMP_BATT }
        sampler.setDemand(demand)
    }

    func setSince(_ date: Date) {
        sampler.setSince(date) { [weak self] in self?.battery = $0 }
    }

    func icon(for pid: Int32) -> NSImage? {
        if Self.demo { return nil }
        if let known = icons[pid] { return known }
        if icons.count > 500 { icons.removeAll() }
        let icon = NSRunningApplication(processIdentifier: pid)?.icon
        icons[pid] = .some(icon)
        return icon
    }
}
