import SwiftUI

struct BatteryView: View {
    @EnvironmentObject private var model: Model
    @EnvironmentObject private var feed: Feed
    @State private var temp: Double?      // what-if temperature; nil means the measured average

    var body: some View {
        if let b = model.battery {
            VStack(spacing: 14) {
                HStack(spacing: 14) {
                    health(b)
                    facts(b).frame(width: 330)
                }
                .frame(height: 246)
                AccessoriesCard(devices: feed.now.accessories ?? [])
                if b.wear.reliable {
                    projection(b).frame(height: 318).guide(.forecast)
                    HStack(spacing: 14) { table(b); advice(b) }.frame(height: 178)
                } else {
                    Card(tr("Estimate")) {
                        ContentUnavailableView(tr("Too early to tell"), systemImage: "hourglass",
                                               description: Text(tr("An estimate needs a battery older than six months with some wear on it. If the date above is wrong, correct it.")))
                    }
                    .frame(height: 260)
                }
            }
        } else {
            VStack(spacing: 14) {
                AccessoriesCard(devices: feed.now.accessories ?? [])
                ContentUnavailableView(feed.now.ready && feed.now.batteryPercent == nil ? tr("No battery in this Mac") : tr("Reading the battery…"), systemImage: "battery.0percent")
                    .frame(maxWidth: .infinity, minHeight: 420)
            }
        }
    }

    // MARK: today

    private func health(_ b: Battery) -> some View {
        Card(title: tr("Capacity left"), trailing: { Text(tr("%d of %d mAh", b.wear.nominal, b.wear.design)).monospacedDigit() }) {
            HStack(alignment: .firstTextBaseline, spacing: 10) {
                Ticker(Format.percent(b.health), size: 46)
                Text(tr("of its capacity when new")).font(.system(size: 13)).foregroundStyle(Color.ink2)
            }
            CapacityBar(health: b.health, cycles: b.fromCycles(.likely))
            HStack(spacing: 16) {
                key(.blue1, tr("Left"), b.health)
                key(.aqua3, tr("Lost to charge cycles"), b.fromCycles(.likely))
                key(.orange2, tr("Lost to age and heat"), 1 - b.health - b.fromCycles(.likely))
            }
            .font(.system(size: 12))
            Spacer(minLength: 0)
            Text(tr("macOS shows %@; the raw gauge reads %@. The three rarely agree, so the estimate uses all of them.", b.macOSHealth.map(Format.percent) ?? tr("no figure"), Format.percent(Double(b.wear.raw) / Double(b.wear.design))))
                .font(.system(size: 11)).foregroundStyle(Color.ink2).fixedSize(horizontal: false, vertical: true)
        }
    }
    private func key(_ c: Color, _ name: String, _ v: Double) -> some View {
        HStack(spacing: 6) {
            Circle().fill(c).frame(width: 8, height: 8)
            Text(name).foregroundStyle(Color.ink2)
            Text(fmt("%.1f%%", v * 100)).fontWeight(.semibold).monospacedDigit().foregroundStyle(Color.ink)
        }
        .lineLimit(1)
    }

    private func facts(_ b: Battery) -> some View {
        Card(tr("This battery")) {
            VStack(spacing: 9) {
                fact(tr("Charge cycles"), tr("%d of %d", b.wear.cycles, b.wear.rated_cycles))
                fact(tr("Temperature now"), Format.temp1(feed.now.sensor(T_BATT)?.now))
                fact(tr("Average temperature"), Format.temp1(b.averageTemp))
                fact(tr("Age"), tr("%.1f years", b.wear.age))
                if let source = feed.now.source { fact(tr("Running on"), source == .battery ? tr("Battery") : source == .both ? tr("Charger + battery") : source == .charging ? tr("Charger, charging") : tr("Charger, battery idle")).help(source.explanation) }
                HStack {
                    Text(tr("In use since")).foregroundStyle(Color.ink2)
                    Spacer()
                    SincePicker(date: b.since) { model.setSince($0) }
                }
                if b.wear.age_guessed {
                    Label(tr("Guessed from when this Mac was set up. Correct it if you know better."), systemImage: "info.circle")
                        .font(.system(size: 11)).foregroundStyle(Color.ink2).fixedSize(horizontal: false, vertical: true).frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .font(.system(size: 13))
        }
    }
    private func fact(_ name: String, _ value: String) -> some View {
        HStack {
            Text(name).foregroundStyle(Color.ink2)
            Spacer()
            Live(value).fontWeight(.semibold).foregroundStyle(Color.ink)
        }
    }

    // MARK: projection

    private func date(_ years: Double) -> Date { Date().addingTimeInterval(years * 365.25 * 86400) }
    private func when(_ years: Double) -> String {
        years <= 0 ? tr("already") : years >= 10 ? tr("after %@", date(10).formatted(.dateTime.year())) : Format.month(date(years))
    }

    private func eighty(_ years: Double) -> String {
        years <= 0 ? tr("Already at or below 80%.") : years >= 10 ? tr("80% is more than 10 years away.") : tr("80%% is likely around %@.", when(years))
    }

    private func projection(_ b: Battery) -> some View {
        let loss = { (s: Battery.Scenario) in (b.value(s) - b.project(s, years: 1, temp: temp)) * 100 }
        return Card(title: tr("Where it is heading"), trailing: { Text(tr("estimate, not a measurement")) }) {
            VStack(alignment: .leading, spacing: 3) {
                Live(tr("About %.0f%% lost over the next year", loss(.likely)))
                    .font(.system(size: 22, weight: .semibold, design: .rounded)).foregroundStyle(Color.ink)
                Live(tr("Anywhere from %.0f to %.0f%%.", loss(.best), loss(.worst)) + " " + eighty(b.years(.likely, to: 0.8, temp: temp)))
                    .font(.system(size: 13)).foregroundStyle(Color.ink2)
            }
            chart(b)
            slider(b)
        }
    }

    private func chart(_ b: Battery) -> some View {
        Projection(battery: b, temp: temp) { tooltip(b, $0) }
            .accessibilityElement().accessibilityLabel(tr("Projected battery capacity"))
            .accessibilityValue((0...3).map { "\($0 == 0 ? tr("now") : tr("in %d years", $0)): \(Format.percent(b.project(.likely, years: Double($0), temp: temp)))" }.joined(separator: ", "))
    }

    private func tooltip(_ b: Battery, _ y: Double) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(Format.month(date(y))).foregroundStyle(Color.ink2)
            Text(tr("Likely %@", Format.percent(b.project(.likely, years: y, temp: temp)))).fontWeight(.semibold)
            Text(tr("%@ to %@", Format.percent(b.project(.worst, years: y, temp: temp)), Format.percent(b.project(.best, years: y, temp: temp)))).foregroundStyle(Color.ink2)
        }
        .font(.system(size: 11)).monospacedDigit().foregroundStyle(Color.ink)
        .padding(8).background(.regularMaterial, in: .rect(cornerRadius: 7))
        .overlay(RoundedRectangle(cornerRadius: 7).strokeBorder(Color.hairline))
    }

    @ViewBuilder private func slider(_ b: Battery) -> some View {
        if let average = b.averageTemp {
            HStack(spacing: 12) {
                Text(tr("If the battery averaged")).font(.system(size: 13)).foregroundStyle(Color.ink2)
                Slider(value: Binding(get: { temp ?? average }, set: { new in
                    let step = (new * 2).rounded() / 2     // half degrees, so a drag does not redraw the chart for nothing
                    if step != temp { temp = step }
                }), in: 20...45) { Text(tr("Average battery temperature")) }
                    .labelsHidden().frame(maxWidth: 320).tint(.blue1)
                Text(Format.temp0(temp ?? average)).font(.system(size: 15, weight: .semibold, design: .rounded)).monospacedDigit().foregroundStyle(Color.ink).frame(width: 52, alignment: .leading)
                Button(tr("Use measured average")) { withAnimation(.value) { temp = nil } }
                    .controlSize(.small).opacity(temp == nil ? 0 : 1).disabled(temp == nil).animation(.easeOut(duration: 0.15), value: temp == nil)
                Spacer()
                if 1 - b.health - b.fromCycles(.likely) < 0.001 {
                    Text(tr("Charge cycles explain all of the loss so far, so temperature changes nothing here.")).font(.system(size: 11)).foregroundStyle(Color.ink2)
                }
            }
        }
    }

    // MARK: details

    private func table(_ b: Battery) -> some View {
        Card(tr("Capacity by year")) {
            Grid(alignment: .trailing, horizontalSpacing: 16, verticalSpacing: 7) {
                GridRow {
                    Text("").gridColumnAlignment(.leading)
                    ForEach([tr("Best"), tr("Likely"), tr("Worst")], id: \.self) { Text($0).foregroundStyle(Color.ink2).frame(maxWidth: .infinity, alignment: .trailing) }
                }
                ForEach(1..<4) { y in
                    GridRow {
                        Text(Format.month(date(Double(y)))).foregroundStyle(Color.ink2)
                        ForEach(Battery.Scenario.allCases, id: \.self) { s in Live(Format.percent(b.project(s, years: Double(y), temp: temp))).fontWeight(s == .likely ? .semibold : .regular) }
                    }
                }
                Divider().gridCellUnsizedAxes(.horizontal)
                GridRow {
                    Text(tr("Reaches 80%")).foregroundStyle(Color.ink2)
                    ForEach(Battery.Scenario.allCases, id: \.self) { s in Text(when(b.years(s, to: 0.8, temp: temp))).fontWeight(s == .likely ? .semibold : .regular) }
                }
            }
            .font(.system(size: 12)).foregroundStyle(Color.ink)
        }
    }

    private func advice(_ b: Battery) -> some View {
        let cycle = b.fromCycles(.likely) * 100, total = (1 - b.health) * 100
        return Card(tr("What this means")) {
            VStack(alignment: .leading, spacing: 10) {
                let t = b.averageTemp ?? 0, cooler = t - 5
                let cost = { (temp: Double?) in (b.health - b.project(.likely, years: 1, temp: temp)) * 100 }
                if t > 28, cost(nil) - cost(cooler) >= 0.1 {
                    line("thermometer.medium", tr("Heat is the lever. At %@ instead of %@, the next year would cost about %.1f%% rather than %.1f%%.", Format.temp0(cooler), Format.temp0(t), cost(cooler), cost(nil)))
                }
                line("arrow.triangle.2.circlepath", tr("%d cycles explain about %.1f of the %.1f points lost.", b.wear.cycles, cycle, total) + (cycle < total / 2 ? " " + tr("Age and heat did the rest.") : ""))
                if let trend = b.trend {
                    line("chart.line.downtrend.xyaxis", trend > 0 ? tr("Measured over %.0f days: %.1f%% lost per year.", b.wear.log_days, trend * 100) : tr("Measured over %.0f days: no measurable loss.", b.wear.log_days))
                } else {
                    line("chart.line.downtrend.xyaxis", tr("A measured trend appears after 60 days of readings. So far: %.0f.", b.wear.log_days))
                }
            }
        }
    }
    private func line(_ icon: String, _ text: String) -> some View {
        Label { Text(text).foregroundStyle(Color.ink).fixedSize(horizontal: false, vertical: true) } icon: { Image(systemName: icon).foregroundStyle(Color.ink2).frame(width: 18) }
            .font(.system(size: 12))
    }
}

/// The charge of AirPods, mice, keyboards and so on. Takes no room while none is connected.
private struct AccessoriesCard: View {
    let devices: [AccessoryReading]

    var body: some View {
        if !devices.isEmpty {
            Card(tr("Bluetooth devices")) {
                VStack(spacing: 10) { ForEach(devices) { row($0) } }
            }
            .fixedSize(horizontal: false, vertical: true)
        }
    }

    private func row(_ d: AccessoryReading) -> some View {
        HStack(spacing: 10) {
            Image(systemName: d.icon).font(.system(size: 13, weight: .medium)).foregroundStyle(Color.ink)
                .frame(width: 32, height: 32).background(Color.track, in: .rect(cornerRadius: 8, style: .continuous))
            VStack(alignment: .leading, spacing: 1) {
                Text(d.name.isEmpty ? d.kindName : d.name).font(.system(size: 13, weight: .semibold)).foregroundStyle(Color.ink)
                if !d.name.isEmpty { Text(d.kindName).font(.system(size: 11)).foregroundStyle(Color.ink2) }
            }
            .lineLimit(1).truncationMode(.tail)
            Spacer(minLength: 12)
            HStack(spacing: 20) { ForEach(d.charges) { charge($0, icon: d.icon(of: $0.id)) } }
        }
        .frame(height: 32)
        .accessibilityElement(children: .combine)
    }

    private func charge(_ c: AccessoryReading.Charge, icon: String?) -> some View {
        HStack(spacing: 8) {
            if let icon { Image(systemName: icon).font(.system(size: 22)).foregroundStyle(Color.ink).frame(width: 34, height: 32).accessibilityHidden(true) }
            gauge(c)
        }
    }
    private func gauge(_ c: AccessoryReading.Charge) -> some View {
        VStack(spacing: 5) {
            HStack(spacing: 4) {
                Text(part(c.id)).foregroundStyle(Color.ink2)
                Spacer(minLength: 4)
                if c.charging { Image(systemName: "bolt.fill").foregroundStyle(Color.good).accessibilityLabel(tr("Charging")) }
                if c.low { Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(Color.critical).accessibilityLabel(tr("Low battery")) }
                Live(Format.percent(Double(c.percent) / 100)).fontWeight(.semibold).foregroundStyle(Color.ink)
            }
            .font(.system(size: 12)).lineLimit(1)
            Meter(value: Double(c.percent) / 100, color: c.low ? .critical : c.charging ? .good : .blue1)
        }
        .frame(width: 130)
    }
    private func part(_ id: Int) -> String {
        switch id {
        case Int(PART_LEFT.rawValue): tr("Left earbud")
        case Int(PART_RIGHT.rawValue): tr("Right earbud")
        case Int(PART_CASE.rawValue): tr("Case")
        default: tr("Battery")
        }
    }
}

/// Shows the date in words; a click opens a calendar, with menus to jump by month and year.
private struct SincePicker: View {
    let date: Date
    let save: (Date) -> Void
    @State private var open = false
    private let calendar: Calendar = {
        var c = Calendar(identifier: .gregorian)
        c.locale = Language.locale      // month names
        return c
    }()
    private var range: ClosedRange<Date> {
        let first = DateComponents(calendar: calendar, year: 2020).date!      // the first Apple silicon Macs
        return first...max(Date(), first)
    }

    var body: some View {
        Button { open = true } label: {
            HStack(spacing: 6) {
                Text(Format.day(date)).fontWeight(.semibold).monospacedDigit().foregroundStyle(Color.ink)
                Image(systemName: "calendar").font(.system(size: 11)).foregroundStyle(Color.blue1)
            }
            .contentShape(.rect)
        }
        .buttonStyle(.plain).help(tr("Change the date")).accessibilityLabel(tr("In use since %@. Change", Format.day(date)))
        .popover(isPresented: $open, arrowEdge: .bottom) {
            VStack(spacing: 12) {
                Text(tr("When did you start using this battery?")).font(.system(size: 13, weight: .semibold))
                HStack {
                    Picker(tr("Month"), selection: part(.month)) { ForEach(1...12, id: \.self) { Text(calendar.monthSymbols[$0 - 1]).tag($0) } }
                    Picker(tr("Year"), selection: part(.year)) { ForEach(2020...calendar.component(.year, from: range.upperBound), id: \.self) { Text(String($0)).tag($0) } }
                }
                .labelsHidden()
                DatePicker(tr("Day"), selection: Binding(get: { date }, set: save), in: range, displayedComponents: .date).labelsHidden().datePickerStyle(.graphical)
            }
            .padding(16)
        }
    }

    private func part(_ unit: Calendar.Component) -> Binding<Int> {
        Binding(get: { calendar.component(unit, from: date) }) { value in
            var c = calendar.dateComponents([.year, .month, .day], from: date)
            if unit == .month { c.month = value } else { c.year = value }
            let days = calendar.range(of: .day, in: .month, for: calendar.date(from: DateComponents(year: c.year, month: c.month)) ?? date)?.count ?? 28
            c.day = min(c.day ?? 1, days)
            if let new = calendar.date(from: c) { save(min(max(new, range.lowerBound), range.upperBound)) }
        }
    }
}

/// Capacity over the next years: the likely line inside the band from worst to best.
/// Drawn by hand: Swift Charts took most of a core while the temperature slider moved.
private struct Projection<Tip: View>: View {
    let battery: Battery, temp: Double?
    @ViewBuilder let tip: (Double) -> Tip
    @State private var hover: Double?      // years from now
    private let years = 4.0, floor = 0.5, inset = EdgeInsets(top: 7, leading: 38, bottom: 20, trailing: 0)

    var body: some View {
        GeometryReader { geo in
            let plot = CGRect(x: inset.leading, y: inset.top, width: geo.size.width - inset.leading, height: geo.size.height - inset.top - inset.bottom)
            ZStack(alignment: .topLeading) {
                Canvas { context, _ in draw(in: context, plot) }
                if let hover { crosshair(hover, plot) }
            }
            .contentShape(.rect)
            .onContinuousHover { phase in
                guard case .active(let p) = phase, plot.contains(p) else { hover = nil; return }
                hover = (p.x - plot.minX) / plot.width * years
            }
        }
    }

    private func point(_ year: Double, _ health: Double, _ plot: CGRect) -> CGPoint {
        CGPoint(x: plot.minX + year / years * plot.width, y: plot.maxY - (max(health, floor) - floor) / (1 - floor) * plot.height)
    }
    private func line(_ scenario: Battery.Scenario, _ plot: CGRect) -> [CGPoint] {
        stride(from: 0, through: years, by: 0.125).map { point($0, battery.project(scenario, years: $0, temp: temp), plot) }
    }

    private func draw(in context: GraphicsContext, _ plot: CGRect) {
        func rule(_ a: CGPoint, _ b: CGPoint, _ color: Color, dash: [CGFloat] = []) {
            context.stroke(Path { $0.move(to: a); $0.addLine(to: b) }, with: .color(color), style: StrokeStyle(lineWidth: 1, dash: dash))
        }
        func label(_ text: String, _ at: CGPoint, _ anchor: UnitPoint) {
            context.draw(Text(verbatim: text).font(.system(size: 10)).foregroundStyle(Color.ink2), at: at, anchor: anchor)
        }
        for percent in stride(from: 50, through: 100, by: 10) {
            let y = point(0, Double(percent) / 100, plot).y
            rule(CGPoint(x: plot.minX, y: y), CGPoint(x: plot.maxX, y: y), .hairline)
            label("\(percent)%", CGPoint(x: plot.minX - 6, y: y), .trailing)
        }
        let calendar = Calendar(identifier: .gregorian), thisYear = calendar.component(.year, from: Date())
        for year in thisYear + 1...thisYear + Int(years) {
            guard let start = DateComponents(calendar: calendar, year: year).date else { continue }
            let x = point(start.timeIntervalSinceNow / (365.25 * 86400), 1, plot).x
            rule(CGPoint(x: x, y: plot.minY), CGPoint(x: x, y: plot.maxY), .hairline)
            if x < plot.maxX - 30 { label(String(year), CGPoint(x: x + 3, y: plot.maxY + 5), .topLeading) }
        }
        let target = point(0, 0.8, plot).y
        context.fill(Path { $0.addLines(line(.best, plot) + line(.worst, plot).reversed()); $0.closeSubpath() }, with: .color(.blue1.opacity(0.16)))
        rule(CGPoint(x: plot.minX, y: target), CGPoint(x: plot.maxX, y: target), .ink2, dash: [4, 4])
        label(tr("80%%: Apple's design target at %d cycles", battery.wear.rated_cycles), CGPoint(x: plot.minX + 6, y: target + 4), .topLeading)
        context.stroke(Path { $0.addLines(line(.likely, plot)) }, with: .color(.blue1), style: StrokeStyle(lineWidth: 2, lineCap: .round, lineJoin: .round))
    }

    @ViewBuilder private func crosshair(_ year: Double, _ plot: CGRect) -> some View {
        let p = point(year, battery.project(.likely, years: year, temp: temp), plot), left = year > years / 2
        Rectangle().fill(Color.ink2.opacity(0.5)).frame(width: 1, height: plot.height).offset(x: p.x, y: plot.minY)
        Circle().fill(Color.blue1).frame(width: 9, height: 9).offset(x: p.x - 4, y: p.y - 4.5)
        tip(year).fixedSize().frame(width: 160, alignment: left ? .trailing : .leading).offset(x: left ? p.x - 170 : p.x + 10, y: plot.minY + 8)
    }
}

/// The battery as it left the factory: what is left, and what each cause took.
private struct CapacityBar: View {
    @Environment(\.calm) private var still
    let health: Double, cycles: Double
    @State private var grown = false

    var body: some View {
        GeometryReader { geo in
            let w = geo.size.width - 11
            HStack(spacing: 2) {
                HStack(spacing: 2) {
                    Rectangle().fill(Color.blue1).frame(width: max(0, w * (grown ? health : 0)))
                    Rectangle().fill(Color.aqua3).frame(width: max(2, w * cycles))
                    Rectangle().fill(Color.orange2)
                }
                .clipShape(.rect(cornerRadius: 9, style: .continuous))
                UnevenRoundedRectangle(bottomTrailingRadius: 3, topTrailingRadius: 3).fill(Color.ink2.opacity(0.45)).frame(width: 5, height: 14)   // the terminal
            }
        }
        .frame(height: 34)
        .onAppear { withAnimation(still ? nil : .spring(duration: 1, bounce: 0.1).delay(0.15)) { grown = true } }
        .animation(.value, value: health)
        .accessibilityHidden(true)
    }
}
