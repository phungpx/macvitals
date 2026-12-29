// Samplers for load, temperature, power and processes, shared by the terminal tool and the app.
// Not thread-safe: call everything from one thread or one serial queue.
#ifndef VITALS_H
#define VITALS_H

#include <CoreFoundation/CoreFoundation.h>
#include <stdbool.h>
#include <time.h>

#define MAX_CORES 64
#define MAX_PROCS 4096
#define NONE (-1.0)  // "no reading"

enum { T_PCPU, T_ECPU, T_HOT, T_GPU, T_SOC, T_SSD, T_BATT, T_COUNT };

typedef struct {
    const char *name, *keys;   // keys: space separated SMC keys, averaged
    double warn, crit;         // °C
    double now, max;           // °C, or NONE
    double seen;               // time of the last valid reading
    bool stale;                // block is power-gated; now holds the last valid reading
} Sensor;

enum { POWER_BATTERY, POWER_CHARGING, POWER_DIRECT, POWER_BOTH };  // DIRECT: charger only, battery idle

typedef struct { int pid; long rss_kb; long centisec; float cpu; char name[80]; } Proc;

typedef struct {
    int cores, ecores;             // the slower cores come first
    char slow_core, fast_core;     // 'E' and 'P'
    char slow_name[16], fast_name[16];  // "Efficiency" and "Performance"
    char core_name[MAX_CORES][5];  // "E0"
    char model[64], chip[64], os[32];
    time_t boot;
    double core[MAX_CORES], cpu, load[3];  // 0..1
    double ghz_e, ghz_p, gpu, gpu_w, sys_w;
    double mem_total, mem_app, mem_wired, mem_comp, mem_cache, swap_used, swap_total;  // bytes
    int mem_pressure;              // 1 normal, 2 warning, 4 critical
    double net_in, net_out, disk_r, disk_w, fs_free, fs_total;  // bytes per second, bytes
    int batt_pct, batt_min;        // percent (-1: no battery), minutes to full or empty
    bool batt_ac, batt_charging;
    int power;                     // POWER_*: what the Mac runs on
    double batt_w, adapter_w;      // watts into the battery (negative: out of it), watts from the charger or NONE
    int thermal;                   // 0 nominal .. 4, -1 unknown
} Vitals;

extern Vitals vitals;
extern Sensor sensors[T_COUNT];
extern Proc procs[MAX_PROCS];
extern int nprocs;

bool vitals_open(void);            // false if this is not an Apple Silicon Mac

// What to sample. Asking only for what is on screen keeps the small views cheap.
enum {
    S_CPU = 1, S_MEM = 2, S_NET = 4, S_DISK = 8, S_GPU = 16, S_CLOCKS = 32, S_POWER = 64, S_BATTERY = 128, S_THERMAL = 256,
    S_TEMP_CPU = 512,              // only T_PCPU, or T_SOC where that is missing
    S_TEMPS = 1024,                // every sensor
    S_PROCS = 2048,                // by far the most expensive
    S_TEMP_BATT = 4096,            // only T_BATT
    S_PORTS = 8192,                // see ports.h
    S_ACCESSORIES = 16384,         // see accessories.h
    S_ALL = 32767
};
void vitals_sample(int what);
void vitals_sort(bool by_memory);
int vitals_list_sensors(void);

// Accessors for Swift, which imports C arrays as tuples.
double vitals_core(int i);
const char *vitals_core_name(int i);
const char *vitals_slow_name(void);
const char *vitals_fast_name(void);
const char *vitals_proc_name(int i);
const char *vitals_chip(void);
const char *vitals_model(void);
const char *vitals_os(void);

double now_s(void);
bool dict_num(CFDictionaryRef d, CFStringRef key, int64_t *out);  // reads an integer from an IORegistry dictionary

#endif
