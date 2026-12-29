// macvitals - terminal view.

#include "battery.h"
#include "accessories.h"
#include "ports.h"
#include "vitals.h"

#include <locale.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <wchar.h>

#define HIST 1024
typedef struct { float v[HIST]; int n; } History;
static History h_cpu, h_temp, h_in, h_out, h_read, h_write;
static bool by_memory;

static void push(History *h, double v) { h->v[h->n++ % HIST] = v < 0 ? 0 : v; }

static void sample(void) {
    vitals_sample(S_ALL & ~S_PORTS & ~S_ACCESSORIES);
    push(&h_cpu, vitals.cpu);
    push(&h_temp, fmax(sensors[T_PCPU].now, sensors[T_ECPU].now));
    push(&h_in, vitals.net_in);
    push(&h_out, vitals.net_out);
    push(&h_read, vitals.disk_r);
    push(&h_write, vitals.disk_w);
}

// ---------------------------------------------------------------- drawing

enum { DEF = 0, DIM = 244, FAINT = 240, GREEN = 71, YELLOW = 178, ORANGE = 208, RED = 203, BLUE = 74, PURPLE = 140 };
typedef struct { wchar_t ch; uint8_t fg; bool bold; } Cell;

static Cell *screen;
static int W, H, clip;  // clip: first column text must not reach

static void cell(int x, int y, wchar_t ch, int fg, bool bold) {
    if (x >= 0 && x < clip && x < W && y >= 0 && y < H) screen[y * W + x] = (Cell){ch, (uint8_t)fg, bold};
}

__attribute__((format(printf, 5, 6)))
static int text(int x, int y, int fg, bool bold, const char *fmt, ...) {
    char buf[512];
    wchar_t wide[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    size_t n = mbstowcs(wide, buf, 511);
    if (n == (size_t)-1) {  // not valid UTF-8, or cut inside a character
        for (n = 0; buf[n]; n++) wide[n] = (unsigned char)buf[n] < 128 ? buf[n] : '?';
    }
    for (size_t i = 0; i < n; i++) cell(x++, y, wcwidth(wide[i]) == 1 ? wide[i] : '?', fg, bold);
    return x;
}

static int heat(double frac) { return frac < .5 ? GREEN : frac < .75 ? YELLOW : frac < .9 ? ORANGE : RED; }
static int temp_color(const Sensor *s, double t) {
    if (s->stale) return DIM;
    return t >= s->crit ? RED : t >= s->warn ? ORANGE : t >= s->warn - 12 ? YELLOW : GREEN;
}

static void bar(int x, int y, int w, double frac, int fg) {
    int fill = (int)(frac * w + .5);
    if (frac > 0.005 && fill < 1) fill = 1;
    for (int i = 0; i < w; i++) cell(x + i, y, i < fill ? L'━' : L'─', i < fill ? fg : FAINT, false);
}

// Filled braille area chart, newest sample on the right. fg < 0 colors rows by height.
static void graph(int x, int y, int w, int h, const History *hist, double max, int fg) {
    static const int bits[2][4] = {{0x40, 0x04, 0x02, 0x01}, {0x80, 0x20, 0x10, 0x08}};
    for (int c = 0; c < w; c++) {
        int dots[2];
        for (int k = 0; k < 2; k++) {
            int i = hist->n - 2 * w + 2 * c + k;
            double v = i >= 0 && i >= hist->n - HIST ? hist->v[i % HIST] / max : 0;
            dots[k] = (int)(v * h * 4 + .5);
            if (v > 0 && !dots[k]) dots[k] = 1;
        }
        for (int r = 0; r < h; r++) {
            int glyph = 0;
            for (int k = 0; k < 2; k++)
                for (int d = 0; d < 4; d++)
                    if (dots[k] > r * 4 + d) glyph |= bits[k][d];
            if (glyph) cell(x + c, y + h - 1 - r, 0x2800 + glyph, fg < 0 ? heat((r + .5) / h) : fg, false);
        }
    }
}

static double hist_max(const History *h, int samples, double floor) {
    double m = floor;
    for (int i = h->n - 1; i >= 0 && i >= h->n - samples && i > h->n - HIST; i--)
        if (h->v[i % HIST] > m) m = h->v[i % HIST];
    return m;
}

static void panel(int x, int y, int w, int h, const char *title) {
    clip = W;
    for (int i = 1; i < w - 1; i++) cell(x + i, y, L'─', FAINT, false), cell(x + i, y + h - 1, L'─', FAINT, false);
    for (int i = 1; i < h - 1; i++) cell(x, y + i, L'│', FAINT, false), cell(x + w - 1, y + i, L'│', FAINT, false);
    cell(x, y, L'╭', FAINT, false), cell(x + w - 1, y, L'╮', FAINT, false);
    cell(x, y + h - 1, L'╰', FAINT, false), cell(x + w - 1, y + h - 1, L'╯', FAINT, false);
    text(x + 2, y, DEF, true, " %s ", title);
    clip = x + w - 1;
}

static const char *size_in(double unit, double b, char out[16]) {
    const char *u[] = {"B", "KB", "MB", "GB", "TB"};
    int i = 0;
    while (b >= 1000 && i < 4) b /= unit, i++;
    snprintf(out, 16, i && b < 10 ? "%.1f %s" : "%.0f %s", b, u[i]);
    return out;
}
static const char *bytes(double b, char out[16]) { return size_in(1024, b, out); }

static const char *num(double v, const char *fmt, char out[16]) {
    if (v < 0) return "n/a";
    snprintf(out, 16, fmt, v);
    return out;
}

static const char *thermal_name(void) {
    static const char *n[] = {"Nominal", "Moderate", "Heavy", "Trapping", "Sleeping"};
    return vitals.thermal >= 0 && vitals.thermal < 5 ? n[vitals.thermal] : "n/a";
}
static const char *pressure_name(void) {
    return vitals.mem_pressure == 1 ? "Normal" : vitals.mem_pressure == 2 ? "Warning" : vitals.mem_pressure == 4 ? "Critical" : "n/a";
}
static int pressure_color(void) { return vitals.mem_pressure >= 4 ? RED : vitals.mem_pressure == 2 ? ORANGE : GREEN; }

static int core_color(int i) {
    double v = vitals.core[i];
    return v > .95 ? RED : v > .8 ? ORANGE : v > .5 ? YELLOW : i < vitals.ecores ? GREEN : BLUE;
}

static void draw_core(int x, int y, int w, int i) {
    text(x, y, DIM, false, "%s", vitals.core_name[i]);
    bar(x + 3, y, w - 8, vitals.core[i], core_color(i));
    text(x + w - 4, y, DEF, false, "%3.0f%%", vitals.core[i] * 100);
}

// Rows of the core list: two columns, with clocks and load average under the shorter one.
static int cpu_rows(void) {
    int slow = vitals.ecores, fast = vitals.cores - slow, longer = slow > fast ? slow : fast, shorter = slow + fast - longer;
    return longer > shorter + 2 ? longer : shorter + 2;
}

static void draw_cpu(int x, int y, int w, int h) {
    char b[16];
    panel(x, y, w, h, "CPU");
    text(x + 8, y, heat(vitals.cpu), true, " %.0f%% ", vitals.cpu * 100);
    int gh = h - 2 - cpu_rows(), half = (w - 5) / 2, right = x + 3 + half;
    graph(x + 2, y + 1, w - 4, gh, &h_cpu, 1, -1);
    int top = y + 1 + gh;
    for (int i = 0; i < vitals.ecores; i++) draw_core(x + 2, top + i, half, i);
    for (int i = vitals.ecores; i < vitals.cores; i++) draw_core(right, top + i - vitals.ecores, half, i);
    int fast = vitals.cores - vitals.ecores, r = top + (fast <= vitals.ecores ? fast : vitals.ecores);
    int at = fast <= vitals.ecores ? right : x + 2;
    int c = text(at, r, DIM, false, "GHz ");
    c = text(c, r, DEF, false, "%c %s", vitals.slow_core, num(vitals.ghz_e, "%.1f", b));
    text(c, r, DEF, false, " %c %s", vitals.fast_core, num(vitals.ghz_p, "%.1f", b));
    c = text(at, r + 1, DIM, false, "load ");
    text(c, r + 1, DEF, false, "%.1f %.1f %.1f", vitals.load[0], vitals.load[1], vitals.load[2]);
}

static void draw_temps(int x, int y, int w, int h) {
    panel(x, y, w, h, "Temperature °C");
    for (int i = 0; i < T_COUNT; i++) {
        Sensor *s = &sensors[i];
        int r = y + 1 + i;
        text(x + 2, r, DIM, false, "%s", s->name);
        if (s->now < 0) {
            text(x + 11, r, DIM, false, s->max > 0 ? "asleep" : "n/a");
            continue;
        }
        int fg = temp_color(s, s->now);
        text(x + 10, r, fg, true, "%5.1f°C", s->now);
        bar(x + 18, r, w - 30, (s->now - 20) / (120 - 20), fg);
        text(x + w - 11, r, DIM, false, "max %5.1f", s->max);
    }
    int r = y + 1 + T_COUNT;
    int c = text(x + 2, r, DIM, false, "Thermal pressure ");
    text(c, r, vitals.thermal > 1 ? RED : vitals.thermal == 1 ? ORANGE : GREEN, true, "%s", thermal_name());
    int gh = h - 2 - T_COUNT - 1;
    if (gh > 0) graph(x + 2, r + 1, w - 4, gh, &h_temp, 120, ORANGE);
}

static void draw_mem(int x, int y, int w, int h) {
    char a[16], b[16], c[16];
    double used = vitals.mem_app + vitals.mem_wired + vitals.mem_comp, frac = used / vitals.mem_total;
    panel(x, y, w, h, "Memory");
    text(x + 11, y, heat(frac), true, " %.0f%% ", frac * 100);
    bar(x + 2, y + 1, w - 20, frac, heat(frac));
    text(x + w - 17, y + 1, DEF, false, "%6s / %s", bytes(used, a), bytes(vitals.mem_total, b));
    text(x + 2, y + 2, DIM, false, "app %s  wired %s  comp %s", bytes(vitals.mem_app, a), bytes(vitals.mem_wired, b), bytes(vitals.mem_comp, c));
    int e = text(x + 2, y + 3, DIM, false, "swap %s  pressure ", bytes(vitals.swap_used, a));
    text(e, y + 3, pressure_color(), true, "%s", pressure_name());
}

static BatteryWear wear;

static void battery_text(char *out, size_t n) {
    if (vitals.batt_pct < 0) { snprintf(out, n, "n/a"); return; }
    static const char *source[] = {"on battery", "charging", "charger only", "charger + battery"};
    int len = snprintf(out, n, "%d%% %s", vitals.batt_pct, source[vitals.power]);
    if (vitals.batt_min > 0 && (vitals.batt_charging || !vitals.batt_ac)) snprintf(out + len, n - len, " %dh%02dm", vitals.batt_min / 60, vitals.batt_min % 60);
}

static void draw_gpu(int x, int y, int w, int h) {
    char b[16], batt[64];
    panel(x, y, w, h, "GPU & Power");
    double g = vitals.gpu < 0 ? 0 : vitals.gpu;
    text(x + 2, y + 1, DIM, false, "GPU");
    bar(x + 10, y + 1, w - 26, g, heat(g));
    text(x + w - 15, y + 1, DEF, false, "%s", num(vitals.gpu * 100, "%3.0f%%", b));
    text(x + w - 9, y + 1, DEF, false, "%s", num(vitals.gpu_w, "%4.1f W", b));
    text(x + 2, y + 2, DIM, false, "System");
    text(x + 10, y + 2, DEF, true, "%s", num(vitals.sys_w, "%.1f W", b));
    battery_text(batt, sizeof batt);
    text(x + 2, y + 3, DIM, false, "Battery");
    if (wear.present && w >= 60) text(x + w - 26, y + 3, DIM, false, "health %.0f%%  %d cycles", wear.health[WEAR_LIKELY] * 100, wear.cycles);
    text(x + 10, y + 3, vitals.batt_pct >= 0 && vitals.batt_pct < 20 && !vitals.batt_ac ? RED : DEF, false, "%s", batt);
}

static void draw_rates(int x, int y, int w, int h, const char *title, const char *la, const char *lb,
                       double a, double b, const History *ha, const History *hb) {
    char s[16];
    panel(x, y, w, h, title);
    int gw = w - 18;
    double m = hist_max(ha, gw * 2, 64 * 1024), m2 = hist_max(hb, gw * 2, 64 * 1024);
    text(x + 2, y + 1, BLUE, true, "%s", la);
    text(x + 4, y + 1, DEF, false, "%7s/s", bytes(a, s));
    graph(x + 15, y + 1, gw, 1, ha, m, BLUE);
    text(x + 2, y + 2, PURPLE, true, "%s", lb);
    text(x + 4, y + 2, DEF, false, "%7s/s", bytes(b, s));
    graph(x + 15, y + 2, gw, 1, hb, m2, PURPLE);
}

static double interval = 2;
static bool paused;

static void draw_procs(int x, int y, int w, int h) {
    char b[16];
    panel(x, y, w, h, by_memory ? "Processes by memory" : "Processes by CPU");
    text(x + 2, y + 1, DIM, false, "%7s %7s %8s  %s", "PID", "CPU %", "MEM", "NAME");
    for (int i = 0; i < nprocs && i < h - 3; i++) {
        Proc *p = &procs[i];
        int c = text(x + 2, y + 2 + i, DIM, false, "%7d", p->pid);
        c = text(c, y + 2 + i, p->cpu >= 80 ? RED : p->cpu >= 30 ? ORANGE : DEF, false, " %7.1f", p->cpu);
        c = text(c, y + 2 + i, DEF, false, " %8s", bytes(p->rss_kb * 1024.0, b));
        text(c + 2, y + 2 + i, DEF, false, "%s", p->name);
    }
    text(x + 2, y + h - 1, DIM, false, " q quit  c/m sort  +/- %gs  p %s ", interval, paused ? "resume" : "pause");
}

// Plain lines for terminals too small for the panels.
static void draw_compact(void) {
    char a[16], b[16], batt[64];
    int y = 0, bw = W - 32 > 4 ? W - 32 : 4;
    double mem = (vitals.mem_app + vitals.mem_wired + vitals.mem_comp) / vitals.mem_total, g = vitals.gpu < 0 ? 0 : vitals.gpu;
    struct { const char *n; double f; Sensor *t; } rows[] = {{"CPU", vitals.cpu, &sensors[T_PCPU]}, {"GPU", g, &sensors[T_GPU]}, {"MEM", mem, NULL}};
    for (int i = 0; i < 3; i++, y++) {
        text(0, y, DEF, true, "%s", rows[i].n);
        bar(4, y, bw, rows[i].f, heat(rows[i].f));
        int c = text(5 + bw, y, DEF, false, "%3.0f%%  ", rows[i].f * 100);
        if (rows[i].t) text(c, y, temp_color(rows[i].t, rows[i].t->now), true, "%s", num(rows[i].t->now, "%.1f°C", a));
        else text(c, y, pressure_color(), false, "%s", pressure_name());
    }
    int c = text(0, y, DIM, false, "Hotspot ");
    c = text(c, y, temp_color(&sensors[T_HOT], sensors[T_HOT].now), true, "%s", num(sensors[T_HOT].now, "%.1f°C", a));
    c = text(c, y, DIM, false, "  SSD ");
    c = text(c, y, temp_color(&sensors[T_SSD], sensors[T_SSD].now), true, "%s", num(sensors[T_SSD].now, "%.1f°C", a));
    c = text(c, y, DIM, false, "  Battery ");
    text(c, y++, temp_color(&sensors[T_BATT], sensors[T_BATT].now), true, "%s", num(sensors[T_BATT].now, "%.1f°C", a));
    battery_text(batt, sizeof batt);
    text(0, y++, DEF, false, "Power %s  Battery %s", num(vitals.sys_w, "%.1f W", a), batt);
    text(0, y++, DEF, false, "Net  ↓ %s/s  ↑ %s/s", bytes(vitals.net_in, a), bytes(vitals.net_out, b));
    text(0, y++, DEF, false, "Disk R %s/s  W %s/s", bytes(vitals.disk_r, a), bytes(vitals.disk_w, b));
    for (int i = 0; i < nprocs && y < H; i++, y++)
        text(0, y, DIM, false, "%6.1f%% %7s  %s", procs[i].cpu, bytes(procs[i].rss_kb * 1024.0, a), procs[i].name);
}

static void render(bool color) {
    char title[64], a[16], b[16];
    screen = realloc(screen, sizeof(Cell) * W * H);
    if (!screen) exit(1);
    for (int i = 0; i < W * H; i++) screen[i] = (Cell){' ', DEF, false};
    clip = W;

    int extra = (H - 24) / 3, top = 10 + (extra > 6 ? 6 : extra);
    if (top < cpu_rows() + 2) top = cpu_rows() + 2;
    if (W < 80 || H < 24 || H < top + 14) {
        draw_compact();
    } else {
        time_t t = time(NULL);
        long up = t - vitals.boot;
        char clock[16];
        strftime(clock, sizeof clock, "%H:%M:%S", localtime(&t));
        int c = text(1, 0, DEF, true, "macvitals");
        text(c + 2, 0, DIM, false, "%s · %s · macOS %s", vitals.chip, vitals.model, vitals.os);
        if (up >= 86400) snprintf(title, sizeof title, "up %ldd%ldh  %s", up / 86400, up % 86400 / 3600, clock);
        else snprintf(title, sizeof title, "up %ldh%02ldm  %s", up / 3600, up % 3600 / 60, clock);
        text(W - 1 - (int)strlen(title), 0, DIM, false, "%s", title);

        int lw = W / 2, rw = W - lw, y = 1;
        draw_cpu(0, y, lw, top);
        draw_temps(lw, y, rw, top);
        y += top;
        draw_mem(0, y, lw, 5);
        draw_gpu(lw, y, rw, 5);
        y += 5;
        draw_rates(0, y, lw, 4, "Network", "↓", "↑", vitals.net_in, vitals.net_out, &h_in, &h_out);
        snprintf(title, sizeof title, "Disk · %s free / %s", size_in(1000, vitals.fs_free, a), size_in(1000, vitals.fs_total, b));  // as Finder counts
        draw_rates(lw, y, rw, 4, title, "R", "W", vitals.disk_r, vitals.disk_w, &h_read, &h_write);
        y += 4;
        draw_procs(0, y, W, H - y);
    }

    if (color) fputs("\033[?2026h\033[H", stdout);  // synchronized update: no flicker
    for (int y = 0; y < H; y++) {
        int fg = DEF, end = W;
        bool bold = false;
        while (!color && end && screen[y * W + end - 1].ch == ' ') end--;
        for (int x = 0; x < end; x++) {
            Cell *k = &screen[y * W + x];
            if (color && (k->fg != fg || k->bold != bold)) {
                printf("\033[0%s", k->bold ? ";1" : "");
                if (k->fg) printf(";38;5;%d", k->fg);
                putchar('m');
                fg = k->fg, bold = k->bold;
            }
            printf("%lc", (wint_t)k->ch);
        }
        if (color) fputs("\033[0m", stdout);
        if (!color || y < H - 1) fputs(color ? "\r\n" : "\n", stdout);
    }
    if (color) fputs("\033[?2026l", stdout);
    fflush(stdout);
}

// ---------------------------------------------------------------- terminal

static struct termios saved_tty;
static volatile sig_atomic_t quit, resized;

static void on_quit(int sig) { (void)sig; quit = 1; }
static void on_resize(int sig) { (void)sig; resized = 1; }

static void tty_restore(void) {
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_tty);
}

static void tty_setup(void) {
    tcgetattr(STDIN_FILENO, &saved_tty);
    atexit(tty_restore);
    struct termios raw = saved_tty;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    fputs("\033[?1049h\033[?25l\033[2J", stdout);
    struct sigaction q = {.sa_handler = on_quit}, r = {.sa_handler = on_resize, .sa_flags = SA_RESTART};
    sigaction(SIGINT, &q, NULL);
    sigaction(SIGTERM, &q, NULL);
    sigaction(SIGHUP, &q, NULL);
    sigaction(SIGQUIT, &q, NULL);
    sigaction(SIGWINCH, &r, NULL);
    signal(SIGTSTP, SIG_IGN);
}

static void get_size(void) {
    struct winsize ws;
    if (!ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) && ws.ws_col && ws.ws_row) W = ws.ws_col, H = ws.ws_row;
    else W = 100, H = 36;
}

static bool handle_key(char k) {  // true if the screen needs a redraw
    switch (k) {
        case 'q': case 'Q': quit = 1; return false;
        case 'c': by_memory = false; vitals_sort(false); return true;
        case 'm': by_memory = true; vitals_sort(true); return true;
        case 'p': case ' ': paused = !paused; return true;
        case '+': case '=': if (interval < 10) interval += 1; return true;
        case '-': case '_': if (interval > 1) interval -= 1; return true;
    }
    return false;
}

int main(int argc, char **argv) {
    bool once = false, dump = false, battery = false, plugged = false, devices = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--once")) once = true;
        else if (!strcmp(argv[i], "--sensors")) dump = true;
        else if (!strcmp(argv[i], "--battery")) battery = true;
        else if (!strcmp(argv[i], "--ports")) plugged = true;
        else if (!strcmp(argv[i], "--accessories")) devices = true;
        else if (!strcmp(argv[i], "--since") && i + 1 < argc) {
            int year, month;
            if (sscanf(argv[++i], "%d-%d", &year, &month) != 2 || !wear_set_since(year, month, 1))
                return fputs("macvitals: --since needs a past month such as 2025-06\n", stderr), 2;
            battery = true;
        }
        else if (!strcmp(argv[i], "-i") && i + 1 < argc && atof(argv[i + 1]) >= 1 && atof(argv[i + 1]) <= 10) interval = atof(argv[++i]);
        else {
            bool help = !strcmp(argv[i], "-h") || !strcmp(argv[i], "--help");
            fprintf(help ? stdout : stderr,
                    "usage: macvitals [-i seconds] [--once] [--battery [--since YYYY-MM]] [--ports] [--accessories] [--sensors]\n"
                    "  -i N       refresh interval, 1-10 seconds (default 2)\n"
                    "  --once     print one snapshot and exit\n"
                    "  --battery  battery health and wear estimate\n"
                    "  --since    month this battery entered service; remembered\n"
                    "  --ports    what is plugged in, the power through each port and its data rate\n"
                    "  --accessories  battery charge of connected devices, such as AirPods\n"
                    "  --sensors  list every raw SMC temperature sensor\n"
                    "keys: q quit, c sort by CPU, m sort by memory, +/- interval, p pause\n");
            return help ? 0 : 2;
        }
    }
    if (!setlocale(LC_CTYPE, "") || MB_CUR_MAX < 2) setlocale(LC_CTYPE, "en_US.UTF-8");
    if (!vitals_open()) return fputs("macvitals: needs a Mac with Apple Silicon\n", stderr), 1;
    if (dump) return vitals_list_sensors();
    if (battery) return wear_log(), wear_report(), 0;
    if (plugged) return sleep(1), ports_sample(), ports_report(), 0;
    if (devices) return accessories_sample(), accessories_report(), 0;

    if (once || !isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        sleep(1);
        sample();
        get_size();
        render(false);
        return 0;
    }

    tty_setup();
    wear = wear_read();
    double next = now_s() + 0.5;
    bool dirty = false, ready = false;
    while (!quit) {
        double wait = next - now_s();
        if (wait <= 0) {
            if (!paused) sample(), wear_log();
            ready = dirty = true;
            next = now_s() + interval;
            continue;
        }
        if (resized) resized = 0, dirty = ready, fputs("\033[2J", stdout);
        if (dirty) get_size(), render(true), dirty = false;
        struct pollfd fd = {.fd = STDIN_FILENO, .events = POLLIN};
        wait = next - now_s();
        if (poll(&fd, 1, wait > 0 ? (int)(wait * 1000) + 1 : 0) > 0) {
            char k;
            if (read(STDIN_FILENO, &k, 1) != 1) break;  // terminal went away
            dirty = handle_key(k) && ready;
        }
    }
    return 0;
}
