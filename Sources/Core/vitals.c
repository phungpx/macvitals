// System samplers. Everything here works as a normal user: no sudo, no kernel extension.
//
//   temperatures, total power   AppleSMC (read-only)
//   GPU power, CPU frequency    IOReport (private library, weakly linked)
//   CPU / memory / network      Mach and sysctl
//   GPU load, disk, battery     IORegistry
//   processes                   /bin/ps (setuid root, so it sees every process)

#include "vitals.h"

#include "accessories.h"

#include "ioreport.h"
#include "ports.h"
#include "smc.h"

#include <IOKit/IOKitLib.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <mach/mach.h>
#include <math.h>
#include <net/if.h>
#include <net/route.h>
#include <notify.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <unistd.h>

double now_s(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1e9; }

Sensor sensors[T_COUNT] = {
    [T_PCPU] = {.name = "CPU P", .warn = 80, .crit = 95, .now = NONE, .max = NONE},
    [T_ECPU] = {.name = "CPU E", .warn = 80, .crit = 95, .now = NONE, .max = NONE},
    [T_HOT]  = {.name = "Hotspot", .keys = "TCMz", .warn = 100, .crit = 110, .now = NONE, .max = NONE},
    [T_GPU]  = {.name = "GPU", .warn = 80, .crit = 95, .now = NONE, .max = NONE},
    [T_SOC]  = {.name = "SoC", .keys = "TPD0 TPD1 TPD2 TPD3 TPD4 TPD5 TPD6 TPD7 TPD8 TPD9", .warn = 75, .crit = 90, .now = NONE, .max = NONE},
    [T_SSD]  = {.name = "SSD", .keys = "TH0x", .warn = 60, .crit = 75, .now = NONE, .max = NONE},
    [T_BATT] = {.name = "Battery", .keys = "TB0T TB1T TB2T", .warn = 38, .crit = 45, .now = NONE, .max = NONE},
};

// SMC keys are undocumented and differ per chip. The table is based on the one in the Stats project
// (github.com/exelban/stats, see THIRD_PARTY_NOTICES.md). Only M4 and the CPU keys
// of a MacBook Air M2 were checked on real hardware.
// Keys a machine does not have are skipped.
static const struct { const char *chip, *pcpu, *ecpu, *gpu; } CHIP_KEYS[] = {
    {"Apple M1", "Tp01 Tp05 Tp0D Tp0H Tp0L Tp0P Tp0X Tp0b", "Tp09 Tp0T", "Tg05 Tg0D Tg0L Tg0T"},
    {"Apple M2", "Tp01 Tp05 Tp09 Tp0D Tp0X Tp0b Tp0f Tp0j", "Tp1h Tp1t Tp1p Tp1l Te05", "Tg0f Tg0j"},
    {"Apple M3", "Tf04 Tf09 Tf0A Tf0B Tf0D Tf0E Tf44 Tf49 Tf4A Tf4B Tf4D Tf4E", "Te05 Te0L Te0P Te0S", "Tf14 Tf18 Tf19 Tf1A Tf24 Tf28 Tf29 Tf2A"},
    {"Apple M4", "Tp01 Tp05 Tp09 Tp0D Tp0V Tp0Y Tp0b Tp0e", "Te05 Te09 Te0H Te0S", "Tg0G Tg0H Tg0K Tg0L Tg0d Tg0e Tg0j Tg0k Tg1U Tg1k"},
    {"Apple M5", "Tp00 Tp04 Tp08 Tp0C Tp0G Tp0K", "Tp0O Tp0R Tp0U Tp0X Tp0a Tp0d Tp0g Tp0j Tp0m Tp0p Tp0u Tp0y", "Tg0U Tg0X Tg0d Tg0g Tg0j Tg1Y Tg1c Tg1g"},
    {"Apple M6", "Tp0j Tp0g Tp09 Tp07", "Te07 Te08 Te09 Te0c Te0h Te0i", "Tg1e Tg0d Tg0c Tg0b Tg1c Tg1d Tg07 Tg1f Tg09 Tg0a Tg1g"},
    {"Apple A18 Pro", "Tp05 Tp0D", "Te05 Te0S", "Tg05 Tg0D Tg0L Tg0e"},  // MacBook Neo
};

static void choose_sensor_keys(void) {
    for (size_t i = 0; i < sizeof CHIP_KEYS / sizeof *CHIP_KEYS; i++) {
        if (strncmp(vitals.chip, CHIP_KEYS[i].chip, strlen(CHIP_KEYS[i].chip))) continue;
        sensors[T_PCPU].keys = CHIP_KEYS[i].pcpu;
        sensors[T_ECPU].keys = CHIP_KEYS[i].ecpu;
        sensors[T_GPU].keys = CHIP_KEYS[i].gpu;
    }
}

// Average of the "PMU tdie" HID sensors: works on every Apple Silicon chip, so it stands in
// for the SoC temperature where the SMC keys above are missing.
typedef struct __IOHIDEvent *HIDEvent;
typedef struct __IOHIDServiceClient *HIDService;
typedef struct __IOHIDEventSystemClient *HIDClient;
extern HIDClient IOHIDEventSystemClientCreate(CFAllocatorRef);
extern int IOHIDEventSystemClientSetMatching(HIDClient, CFDictionaryRef);
extern CFArrayRef IOHIDEventSystemClientCopyServices(HIDClient);
extern HIDEvent IOHIDServiceClientCopyEvent(HIDService, int64_t, int32_t, int64_t);
extern CFTypeRef IOHIDServiceClientCopyProperty(HIDService, CFStringRef);
extern double IOHIDEventGetFloatValue(HIDEvent, int32_t);

static double hid_die_temp(void) {
    static HIDClient client;
    if (!client) {
        int page = 0xff00, usage = 5;  // Apple vendor page, temperature sensor
        CFNumberRef p = CFNumberCreate(NULL, kCFNumberIntType, &page), u = CFNumberCreate(NULL, kCFNumberIntType, &usage);
        const void *keys[] = {CFSTR("PrimaryUsagePage"), CFSTR("PrimaryUsage")}, *values[] = {p, u};
        CFDictionaryRef match = CFDictionaryCreate(NULL, keys, values, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        client = IOHIDEventSystemClientCreate(NULL);
        if (client) IOHIDEventSystemClientSetMatching(client, match);
        CFRelease(match), CFRelease(p), CFRelease(u);
    }
    CFArrayRef list = client ? IOHIDEventSystemClientCopyServices(client) : NULL;
    double sum = 0;
    int n = 0;
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        HIDService service = (HIDService)CFArrayGetValueAtIndex(list, i);
        CFStringRef name = IOHIDServiceClientCopyProperty(service, CFSTR("Product"));
        if (name && CFStringFind(name, CFSTR("tdie"), 0).location != kCFNotFound) {
            HIDEvent event = IOHIDServiceClientCopyEvent(service, 15, 0, 0);
            double v = event ? IOHIDEventGetFloatValue(event, 15 << 16) : 0;
            if (v > 10 && v < 130) sum += v, n++;
            if (event) CFRelease(event);
        }
        if (name) CFRelease(name);
    }
    if (list) CFRelease(list);
    return n ? sum / n : NONE;
}

// A sleeping GPU or CPU cluster reports about 0 or below. Keep its last reading for a while.
#define STALE_AFTER 30

static void sample_temps(int what) {
    double t = now_s();
    for (int i = 0; i < T_COUNT; i++) {
        bool wanted = what & S_TEMPS || (i == T_BATT && what & S_TEMP_BATT)
                   || (what & S_TEMP_CPU && (i == T_PCPU || (i == T_SOC && sensors[T_PCPU].now < 0)));
        if (!wanted) continue;
        Sensor *s = &sensors[i];
        double sum = 0, v;
        int n = 0;
        for (const char *k = s->keys ? s->keys : ""; *k; k += k[4] ? 5 : 4)
            if (smc_float(smc_code(k), &v) && v > 10 && v < 130) sum += v, n++;
        if (!n && i == T_SOC && (v = hid_die_temp()) > 0) sum = v, n = 1;
        s->stale = !n;
        if (n) s->now = sum / n, s->seen = t;
        else if (t - s->seen > STALE_AFTER) s->now = NONE;
        if (s->now > s->max) s->max = s->now;
    }
}

// ---------------------------------------------------------------- state

Vitals vitals;
Proc procs[MAX_PROCS];
int nprocs;
static bool sort_mem;

double vitals_core(int i) { return i >= 0 && i < vitals.cores ? vitals.core[i] : 0; }
const char *vitals_core_name(int i) { return i >= 0 && i < MAX_CORES ? vitals.core_name[i] : ""; }
const char *vitals_slow_name(void) { return vitals.slow_name; }
const char *vitals_fast_name(void) { return vitals.fast_name; }
const char *vitals_proc_name(int i) { return procs[i].name; }
const char *vitals_chip(void) { return vitals.chip; }
const char *vitals_model(void) { return vitals.model; }
const char *vitals_os(void) { return vitals.os; }

// ---------------------------------------------------------------- IOReport

static IOReportSub report;
static CFMutableDictionaryRef report_channels;
static CFDictionaryRef report_last;
static double report_time;
static uint32_t freq_e[32], freq_p[32];  // kHz per performance state

static void cstr(CFStringRef s, char *buf, size_t n) {
    buf[0] = 0;
    if (s) CFStringGetCString(s, buf, (CFIndex)n, kCFStringEncodingUTF8);
}

static void load_freq_table(io_service_t pmgr, CFStringRef key, uint32_t out[32]) {
    if (out[0] || out[1]) return;
    CFDataRef data = IORegistryEntryCreateCFProperty(pmgr, key, NULL, 0);
    if (!data) return;
    if (CFGetTypeID(data) == CFDataGetTypeID()) {
        const uint8_t *p = CFDataGetBytePtr(data);
        for (int i = 0; i < 32 && (i + 1) * 8 <= CFDataGetLength(data); i++) {
            memcpy(&out[i], p + i * 8, 4);
            if (out[i] > 100000000) out[i] /= 1000;  // Hz before M4, kHz since
        }
    }
    CFRelease(data);
}

static void report_open(void) {
    if (!IOReportCopyChannelsInGroup || !IOReportCreateSubscription) return;
    CFDictionaryRef energy = IOReportCopyChannelsInGroup(CFSTR("Energy Model"), NULL, 0, 0, 0);
    CFDictionaryRef cores = IOReportCopyChannelsInGroup(CFSTR("CPU Stats"), CFSTR("CPU Core Performance States"), 0, 0, 0);
    if (energy && cores) {
        IOReportMergeChannels(energy, cores, NULL);
        CFMutableDictionaryRef wanted = CFDictionaryCreateMutableCopy(NULL, 0, energy);
        report = IOReportCreateSubscription(NULL, wanted, &report_channels, 0, NULL);
        CFRelease(wanted);
    }
    if (energy) CFRelease(energy);
    if (cores) CFRelease(cores);

    io_iterator_t it;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("AppleARMIODevice"), &it)) return;
    for (io_service_t e; (e = IOIteratorNext(it)); IOObjectRelease(e)) {
        io_name_t name;
        if (IORegistryEntryGetName(e, name) || (strcmp(name, "pmgr") && strcmp(name, "pmgr-child"))) continue;
        load_freq_table(e, CFSTR("voltage-states1-sram"), freq_e);
        load_freq_table(e, CFSTR("voltage-states5-sram"), freq_p);
    }
    IOObjectRelease(it);
}

static void sample_report(void) {
    vitals.gpu_w = vitals.ghz_e = vitals.ghz_p = NONE;
    if (!report) return;
    CFDictionaryRef cur = IOReportCreateSamples(report, report_channels, NULL);
    if (!cur) return;
    double t = now_s(), dt = t - report_time;
    CFDictionaryRef delta = report_last ? IOReportCreateSamplesDelta(report_last, cur, NULL) : NULL;
    if (report_last) CFRelease(report_last);
    report_last = cur;
    report_time = t;
    if (!delta) return;

    double active[2] = {0}, weighted[2] = {0};
    CFArrayRef list = CFDictionaryGetValue(delta, CFSTR("IOReportChannels"));
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        CFDictionaryRef ch = CFArrayGetValueAtIndex(list, i);
        char name[64], group[32], unit[16], state[32];
        cstr(IOReportChannelGetChannelName(ch), name, sizeof name);
        if (!strcmp(name, "GPU Energy")) {
            cstr(IOReportChannelGetUnitLabel(ch), unit, sizeof unit);
            double scale = unit[0] == 'n' ? 1e-9 : unit[0] == 'u' ? 1e-6 : 1e-3;
            vitals.gpu_w = IOReportSimpleGetIntegerValue(ch, 0) * scale / dt;
            continue;
        }
        // ECPU0, PACC0_PCPU0 or DIE_1_PCPU1_CPU0, depending on the chip. The middle tier of newer chips
        // (MCPU) is left out: which frequency table it uses is not known for all of them.
        cstr(IOReportChannelGetGroup(ch), group, sizeof group);
        int p = strstr(name, "PCPU") != NULL;
        if (strcmp(group, "CPU Stats") || (!p && !strstr(name, "ECPU"))) continue;
        const uint32_t *table = p ? freq_p : freq_e;
        int states = IOReportStateGetCount(ch);
        for (int j = 0; j < states && states < 64; j++) {
            int v;
            cstr(IOReportStateGetNameForIndex(ch, j), state, sizeof state);
            if (sscanf(state, "V%d", &v) != 1 || v < 0 || v >= 32 || !table[v]) continue;
            double r = IOReportStateGetResidency(ch, j);
            active[p] += r;
            weighted[p] += r * table[v];
        }
    }
    if (active[0] > 0) vitals.ghz_e = weighted[0] / active[0] / 1e6;
    if (active[1] > 0) vitals.ghz_p = weighted[1] / active[1] / 1e6;
    CFRelease(delta);
}

// ---------------------------------------------------------------- samplers

static void sample_cpu(void) {
    static unsigned int prev[MAX_CORES][CPU_STATE_MAX];
    natural_t n;
    processor_cpu_load_info_t info;
    mach_msg_type_number_t count;
    static mach_port_t host;
    if (!host) host = mach_host_self();
    if (host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &n, (processor_info_array_t *)&info, &count)) return;
    double busy_all = 0, total_all = 0;
    vitals.cores = n < MAX_CORES ? (int)n : MAX_CORES;
    for (int i = 0; i < vitals.cores; i++) {
        double total = 0, idle = 0;
        for (int s = 0; s < CPU_STATE_MAX; s++) {
            double d = (unsigned int)(info[i].cpu_ticks[s] - prev[i][s]);
            prev[i][s] = info[i].cpu_ticks[s];
            total += d;
            if (s == CPU_STATE_IDLE) idle = d;
        }
        vitals.core[i] = total > 0 ? 1 - idle / total : 0;
        busy_all += total - idle;
        total_all += total;
    }
    vitals.cpu = total_all > 0 ? busy_all / total_all : 0;
    vm_deallocate(mach_task_self(), (vm_address_t)info, count * sizeof(integer_t));
    getloadavg(vitals.load, 3);
}

static void sample_mem(void) {
    static mach_port_t host;
    if (!host) host = mach_host_self();
    vm_statistics64_data_t vm;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (!host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &count)) {
        double pg = vm_kernel_page_size;
        vitals.mem_app = ((double)vm.internal_page_count - vm.purgeable_count) * pg;
        vitals.mem_wired = vm.wire_count * pg;
        vitals.mem_comp = vm.compressor_page_count * pg;
        vitals.mem_cache = ((double)vm.external_page_count + vm.purgeable_count) * pg;
    }
    struct xsw_usage sw;
    size_t len = sizeof sw;
    if (!sysctlbyname("vm.swapusage", &sw, &len, NULL, 0)) vitals.swap_used = sw.xsu_used, vitals.swap_total = sw.xsu_total;
    len = sizeof vitals.mem_pressure;
    sysctlbyname("kern.memorystatus_vm_pressure_level", &vitals.mem_pressure, &len, NULL, 0);
}

// Seconds since the previous call with the same `last`, or 0 the first time.
static double since(double *last) {
    double t = now_s(), dt = *last ? t - *last : 0;
    *last = t;
    return dt;
}

static double rate(double cur, double *prev, double dt) {
    double r = dt > 0 && cur >= *prev ? (cur - *prev) / dt : 0;
    *prev = cur;
    return r;
}

static void sample_net(void) {
    static double prev_in, prev_out, last;
    double dt = since(&last);
    int mib[] = {CTL_NET, PF_ROUTE, 0, 0, NET_RT_IFLIST2, 0};
    size_t len = 0;
    if (sysctl(mib, 6, NULL, &len, NULL, 0)) return;
    len += 4096;  // interfaces may appear between the two calls
    char *buf = malloc(len);
    if (!buf) return;
    if (!sysctl(mib, 6, buf, &len, NULL, 0)) {
        double in = 0, out = 0;
        for (char *p = buf; p < buf + len; p += ((struct if_msghdr *)p)->ifm_msglen) {
            struct if_msghdr2 *m = (struct if_msghdr2 *)p;
            if (!((struct if_msghdr *)p)->ifm_msglen) break;
            char name[IF_NAMESIZE];
            // en* only: VPN tunnels and bridges would count the same bytes twice.
            if (m->ifm_type != RTM_IFINFO2 || !if_indextoname(m->ifm_index, name) || strncmp(name, "en", 2)) continue;
            in += m->ifm_data.ifi_ibytes;
            out += m->ifm_data.ifi_obytes;
        }
        vitals.net_in = rate(in, &prev_in, dt);
        vitals.net_out = rate(out, &prev_out, dt);
    }
    free(buf);
}

bool dict_num(CFDictionaryRef d, CFStringRef key, int64_t *out) {
    CFTypeRef v = d && CFGetTypeID(d) == CFDictionaryGetTypeID() ? CFDictionaryGetValue(d, key) : NULL;
    if (!v) return false;
    if (CFGetTypeID(v) == CFBooleanGetTypeID()) return *out = CFBooleanGetValue(v), true;
    return CFGetTypeID(v) == CFNumberGetTypeID() && CFNumberGetValue(v, kCFNumberSInt64Type, out);
}

static void sample_disk(void) {
    static double prev_r, prev_w, last;
    double dt = since(&last);
    io_iterator_t it;
    if (!IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOBlockStorageDriver"), &it)) {
        double r = 0, w = 0;
        for (io_service_t e; (e = IOIteratorNext(it)); IOObjectRelease(e)) {
            CFDictionaryRef st = IORegistryEntryCreateCFProperty(e, CFSTR("Statistics"), NULL, 0);
            int64_t v;
            if (dict_num(st, CFSTR("Bytes (Read)"), &v)) r += v;
            if (dict_num(st, CFSTR("Bytes (Write)"), &v)) w += v;
            if (st) CFRelease(st);
        }
        IOObjectRelease(it);
        vitals.disk_r = rate(r, &prev_r, dt);
        vitals.disk_w = rate(w, &prev_w, dt);
    }
    struct statfs fs;
    if (!statfs("/System/Volumes/Data", &fs)) {
        vitals.fs_total = (double)fs.f_blocks * fs.f_bsize;
        vitals.fs_free = (double)fs.f_bavail * fs.f_bsize;
    }
}

static void sample_gpu(void) {
    vitals.gpu = NONE;
    io_iterator_t it;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &it)) return;
    for (io_service_t e; (e = IOIteratorNext(it)); IOObjectRelease(e)) {
        CFDictionaryRef st = IORegistryEntryCreateCFProperty(e, CFSTR("PerformanceStatistics"), NULL, 0);
        int64_t v;
        if (dict_num(st, CFSTR("Device Utilization %"), &v)) vitals.gpu = v / 100.0;
        if (st) CFRelease(st);
    }
    IOObjectRelease(it);
}

static void sample_battery(void) {
    vitals.batt_pct = vitals.batt_min = -1;
    vitals.batt_w = 0, vitals.adapter_w = NONE, vitals.power = POWER_DIRECT;
    io_service_t e = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSmartBattery"));
    if (!e) return;
    CFMutableDictionaryRef d = NULL;
    if (!IORegistryEntryCreateCFProperties(e, &d, NULL, 0) && d) {
        int64_t v;
        if (dict_num(d, CFSTR("CurrentCapacity"), &v)) vitals.batt_pct = (int)v;
        vitals.batt_ac = dict_num(d, CFSTR("ExternalConnected"), &v) && v;
        vitals.batt_charging = dict_num(d, CFSTR("IsCharging"), &v) && v;
        int64_t ma, mv;
        if (dict_num(d, CFSTR("Amperage"), &ma) && dict_num(d, CFSTR("Voltage"), &mv)) vitals.batt_w = ma * mv / 1e6;
        if (vitals.batt_ac && dict_num(CFDictionaryGetValue(d, CFSTR("PowerTelemetryData")), CFSTR("SystemPowerIn"), &v) && v > 0) vitals.adapter_w = v / 1e3;
        // Plugged in does not mean running on the charger alone: a heavy load can draw on both.
        vitals.power = !vitals.batt_ac ? POWER_BATTERY : vitals.batt_w < -0.5 ? POWER_BOTH
                     : vitals.batt_charging || vitals.batt_w > 0.5 ? POWER_CHARGING : POWER_DIRECT;
        CFRelease(d);
    }
    IOObjectRelease(e);

    // The registry's own TimeRemaining is unsmoothed; this is the estimate pmset and the menu bar show.
    CFTypeRef info = IOPSCopyPowerSourcesInfo();
    CFArrayRef list = info ? IOPSCopyPowerSourcesList(info) : NULL;
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        int64_t v;
        CFDictionaryRef ps = IOPSGetPowerSourceDescription(info, CFArrayGetValueAtIndex(list, i));
        CFStringRef key = vitals.batt_charging ? CFSTR(kIOPSTimeToFullChargeKey) : CFSTR(kIOPSTimeToEmptyKey);
        if (dict_num(ps, key, &v) && v > 0) vitals.batt_min = (int)v;
    }
    if (list) CFRelease(list);
    if (info) CFRelease(info);
}

static int by_pid(const void *a, const void *b) { return ((const Proc *)a)->pid - ((const Proc *)b)->pid; }
static int by_cpu(const void *a, const void *b) {
    float x = ((const Proc *)a)->cpu, y = ((const Proc *)b)->cpu;
    return (x < y) - (x > y);
}
static int by_mem(const void *a, const void *b) {
    long x = ((const Proc *)a)->rss_kb, y = ((const Proc *)b)->rss_kb;
    return (x < y) - (x > y);
}
void vitals_sort(bool by_memory) {
    sort_mem = by_memory;
    qsort(procs, nprocs, sizeof *procs, sort_mem ? by_mem : by_cpu);
}

static void sample_procs(void) {
    static Proc prev[MAX_PROCS];
    static int nprev;
    static double last;
    // Fixed locale: a decimal comma would break the parsing, and the C locale would escape names.
    FILE *f = popen("LC_ALL= LC_CTYPE=en_US.UTF-8 LC_NUMERIC=C /bin/ps -Axco pid=,rss=,pcpu=,time=,comm=", "r");
    if (!f) return;
    double t = now_s(), dt = t - last;
    nprocs = 0;
    char line[1024];
    while (nprocs < MAX_PROCS && fgets(line, sizeof line, f)) {
        Proc *p = &procs[nprocs];
        char *tm = NULL, *name = NULL;
        int a = 0, b = 0, c = 0;
        if (sscanf(line, "%d %ld %f %n%*s%n %n", &p->pid, &p->rss_kb, &p->cpu, &a, &b, &c) < 3 || !c) continue;
        line[b] = 0;
        tm = line + a;
        name = line + c;
        name[strcspn(name, "\n")] = 0;
        // time is [H:]MM:SS.cc
        double sec = 0;
        for (char *s = tm; s; s = strchr(s, ':') ? strchr(s, ':') + 1 : NULL) sec = sec * 60 + strtod(s, NULL);
        p->centisec = (long)(sec * 100 + 0.5);
        strlcpy(p->name, name, sizeof p->name);
        nprocs++;
    }
    pclose(f);
    // ps reports a decaying average; the CPU-time delta is the actual load over the interval.
    qsort(procs, nprocs, sizeof *procs, by_pid);
    for (int i = 0; i < nprocs; i++) {
        Proc *o = nprev ? bsearch(&procs[i], prev, nprev, sizeof *prev, by_pid) : NULL;
        if (o && dt > 0 && dt < 30 && procs[i].centisec >= o->centisec) procs[i].cpu = (procs[i].centisec - o->centisec) / dt;
    }
    memcpy(prev, procs, nprocs * sizeof *procs);
    nprev = nprocs;
    last = t;
    vitals_sort(sort_mem);
}

static void sample_thermal(void) {
    static int token = -1;
    uint64_t level = 0;
    if (token == -1 && notify_register_check("com.apple.system.thermalpressurelevel", &token)) token = -2;
    vitals.thermal = token >= 0 && !notify_get_state(token, &level) ? (int)level : -1;
}

void vitals_sample(int what) {
    if (what & S_CPU) sample_cpu();
    if (what & S_MEM) sample_mem();
    if (what & S_NET) sample_net();
    if (what & S_DISK) sample_disk();
    if (what & S_GPU) sample_gpu();
    if (what & S_CLOCKS) sample_report();
    if (what & (S_TEMPS | S_TEMP_CPU | S_TEMP_BATT)) sample_temps(what);
    if (what & S_BATTERY) sample_battery();
    if (what & S_THERMAL) sample_thermal();
    if (what & S_POWER && !smc_float(smc_code("PSTR"), &vitals.sys_w)) vitals.sys_w = NONE;
    if (what & S_PORTS) ports_sample();
    if (what & S_ACCESSORIES) accessories_sample();
    if (what & S_PROCS) sample_procs();
}

// Level 0 is the fastest kind of core and the last level the slowest, but the slowest are numbered first.
static void name_cores(void) {
    int levels = 1, count = 0;
    size_t len = sizeof levels;
    char key[40];
    sysctlbyname("hw.nperflevels", &levels, &len, NULL, 0);
    len = sizeof count;
    sysctlbyname("hw.logicalcpu_max", &count, &len, NULL, 0);
    strcpy(vitals.slow_name, "Efficiency"), strcpy(vitals.fast_name, "Performance");
    len = sizeof vitals.fast_name;
    sysctlbyname("hw.perflevel0.name", vitals.fast_name, &len, NULL, 0);
    if (levels > 1) {
        snprintf(key, sizeof key, "hw.perflevel%d.logicalcpu", levels - 1);
        len = sizeof vitals.ecores;
        sysctlbyname(key, &vitals.ecores, &len, NULL, 0);
        snprintf(key, sizeof key, "hw.perflevel%d.name", levels - 1);
        len = sizeof vitals.slow_name;
        sysctlbyname(key, vitals.slow_name, &len, NULL, 0);
    }
    vitals.slow_core = vitals.slow_name[0], vitals.fast_core = vitals.fast_name[0];

    char kind[MAX_CORES];
    for (int i = 0; i < MAX_CORES; i++) kind[i] = i < vitals.ecores ? vitals.slow_core : vitals.fast_core;
    io_iterator_t it;
    io_registry_entry_t cpus = levels > 2 ? IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/cpus") : 0;
    if (cpus && !IORegistryEntryGetChildIterator(cpus, "IODeviceTree", &it)) {  // three kinds: ask for each core
        for (io_registry_entry_t e; (e = IOIteratorNext(it)); IOObjectRelease(e)) {
            CFDataRef type = IORegistryEntryCreateCFProperty(e, CFSTR("cluster-type"), NULL, 0);
            CFDataRef id = IORegistryEntryCreateCFProperty(e, CFSTR("logical-cpu-id"), NULL, 0);
            uint32_t n = MAX_CORES;
            if (type && id && CFGetTypeID(type) == CFDataGetTypeID() && CFGetTypeID(id) == CFDataGetTypeID() && CFDataGetLength(type) && CFDataGetLength(id) >= 4) {
                memcpy(&n, CFDataGetBytePtr(id), 4);
                char c = (char)CFDataGetBytePtr(type)[0];
                if (n < MAX_CORES) kind[n] = c == 'M' ? 'P' : c == 'P' ? 'S' : c;  // performance, super
            }
            if (type) CFRelease(type);
            if (id) CFRelease(id);
        }
        IOObjectRelease(it);
    }
    if (cpus) IOObjectRelease(cpus);
    int seen[256] = {0};
    for (int i = 0; i < count && i < MAX_CORES; i++)
        snprintf(vitals.core_name[i], sizeof vitals.core_name[i], "%c%d", kind[i], seen[(unsigned char)kind[i]]++ % 100);

    static char fast[8], slow[8];
    snprintf(fast, sizeof fast, "CPU %c", vitals.fast_core), snprintf(slow, sizeof slow, "CPU %c", vitals.slow_core);
    sensors[T_PCPU].name = fast, sensors[T_ECPU].name = slow;
}

static void load_static_info(void) {
    size_t len = sizeof vitals.model;
    sysctlbyname("hw.model", vitals.model, &len, NULL, 0);
    len = sizeof vitals.chip;
    sysctlbyname("machdep.cpu.brand_string", vitals.chip, &len, NULL, 0);
    len = sizeof vitals.os;
    sysctlbyname("kern.osproductversion", vitals.os, &len, NULL, 0);
    uint64_t mem = 0;
    len = sizeof mem;
    sysctlbyname("hw.memsize", &mem, &len, NULL, 0);
    vitals.mem_total = mem;
    name_cores();
    struct timeval tv = {0};
    len = sizeof tv;
    sysctlbyname("kern.boottime", &tv, &len, NULL, 0);
    vitals.boot = tv.tv_sec;
}

int vitals_list_sensors(void) {
    SmcMessage in = {.key = smc_code("#KEY"), .command = SMC_KEY_INFO}, out;
    if (!smc_call(&in, &out)) return fputs("macvitals: cannot read AppleSMC\n", stderr), 1;
    in.info.size = out.info.size;
    in.command = SMC_READ;
    if (!smc_call(&in, &out)) return fputs("macvitals: cannot read AppleSMC\n", stderr), 1;
    uint32_t n = (uint32_t)out.bytes[0] << 24 | (uint32_t)out.bytes[1] << 16 | (uint32_t)out.bytes[2] << 8 | out.bytes[3];
    for (uint32_t i = 0; i < n; i++) {
        SmcMessage q = {.command = SMC_KEY_AT_INDEX, .data32 = i};
        double v;
        if (!smc_call(&q, &out) || out.key >> 24 != 'T') continue;
        uint32_t k = out.key;
        if (smc_float(k, &v) && v > 0 && v < 130) printf("%c%c%c%c  %6.1f °C\n", k >> 24, k >> 16 & 255, k >> 8 & 255, k & 255, v);
    }
    return 0;
}

bool vitals_open(void) {
    int arm = 0;
    size_t len = sizeof arm;
    if (sysctlbyname("hw.optional.arm64", &arm, &len, NULL, 0) || !arm) return false;
    load_static_info();
    choose_sensor_keys();
    smc_open();
    report_open();
    vitals_sample(S_ALL);  // baseline for everything measured as a rate
    return true;
}
