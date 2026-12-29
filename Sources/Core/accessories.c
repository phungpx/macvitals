// macOS collects these charges for its own battery menu and lists them as power sources of the type "accessory".
// Reading that list needs no permission for Bluetooth. The function is not documented, so it is looked up
// while running: a macOS without it shows no devices, and everything else still works.

#include "accessories.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/ps/IOPowerSources.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Accessory accessories[MAX_ACCESSORIES];
int naccessories;

enum { SOURCES_ACCESSORY = 4 };  // 1 is the battery of the Mac, 3 a UPS
enum { VENDOR_APPLE = 76 };     // as registered for Bluetooth

static bool text(CFDictionaryRef d, CFStringRef key, char *buf, size_t size) {
    CFTypeRef v = CFDictionaryGetValue(d, key);
    CFIndex used = 0;
    // Unlike CFStringGetCString, this shortens a long name instead of giving nothing, and never cuts a letter in two.
    if (v && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetBytes(v, CFRangeMake(0, CFStringGetLength(v)), kCFStringEncodingUTF8, 0, false, (UInt8 *)buf, (CFIndex)size - 1, &used);
    buf[used] = 0;
    return used > 0;
}

static int number(CFDictionaryRef d, CFStringRef key, int missing) {
    CFTypeRef v = CFDictionaryGetValue(d, key);
    int n = missing;
    if (v && CFGetTypeID(v) == CFBooleanGetTypeID()) return CFBooleanGetValue(v);
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberIntType, &n);
    return n;
}

static AccessoryKind kind_of(const char *category) {
    const struct { const char *word; AccessoryKind kind; } kinds[] = {
        {"Head", ACCESSORY_HEADPHONES}, {"Audio Battery Case", ACCESSORY_HEADPHONES}, {"Speaker", ACCESSORY_SPEAKER},
        {"Keyboard", ACCESSORY_KEYBOARD}, {"Mouse", ACCESSORY_MOUSE}, {"Trackpad", ACCESSORY_TRACKPAD}, {"Phone", ACCESSORY_PHONE},
        {"Watch", ACCESSORY_WATCH}, {"Game", ACCESSORY_GAMEPAD}, {"Stylus", ACCESSORY_STYLUS}, {"Pencil", ACCESSORY_STYLUS},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) if (strstr(category, kinds[i].word)) return kinds[i].kind;
    return ACCESSORY_OTHER;
}

static AccessoryPart part_of(CFDictionaryRef d) {
    char part[16];
    text(d, CFSTR("Part Identifier"), part, sizeof part);
    return !strcmp(part, "Left") ? PART_LEFT : !strcmp(part, "Right") ? PART_RIGHT : !strcmp(part, "Case") ? PART_CASE : PART_WHOLE;
}

static void set_charge(Accessory *a, CFDictionaryRef d) {
    int now = number(d, CFSTR("Current Capacity"), -1), max = number(d, CFSTR("Max Capacity"), 100);
    if (now < 0 || max <= 0 || !number(d, CFSTR("Is Present"), 1)) return;
    AccessoryCharge *c = &a->charge[part_of(d)];
    c->percent = now >= max ? 100 : (int)(100.0 * now / max + 0.5);
    c->charging = number(d, CFSTR("Is Charging"), 0);
    c->low = !c->charging && c->percent <= number(d, CFSTR("Low Warn Level"), 20);
}

static bool has_charge(const Accessory *a) {
    for (int i = 0; i < PART_COUNT; i++) if (a->charge[i].percent >= 0) return true;
    return false;
}

static void add(CFDictionaryRef d) {
    char id[sizeof accessories->id], category[48];
    if (!text(d, CFSTR("Group Identifier"), id, sizeof id) && !text(d, CFSTR("Accessory Identifier"), id, sizeof id))
        snprintf(id, sizeof id, "source %d", number(d, CFSTR("Power Source ID"), naccessories));
    Accessory *a = NULL;
    for (int i = 0; i < naccessories && !a; i++) if (!strcmp(accessories[i].id, id)) a = &accessories[i];
    bool new = !a;
    if (new) {
        if (naccessories == MAX_ACCESSORIES) return;
        a = &accessories[naccessories];
        *a = (Accessory){0};
        for (int i = 0; i < PART_COUNT; i++) a->charge[i].percent = -1;
        strlcpy(a->id, id, sizeof a->id);
    }
    // The case is listed on its own and has its own name. The device gives the name to both.
    if (new || part_of(d) != PART_CASE) {
        text(d, CFSTR("Name"), a->name, sizeof a->name);
        text(d, CFSTR("Accessory Category"), category, sizeof category);
        a->kind = kind_of(category);
        a->apple_product = number(d, CFSTR("Vendor ID"), 0) == VENDOR_APPLE ? number(d, CFSTR("Product ID"), 0) : 0;
    }
    set_charge(a, d);
    CFArrayRef parts = CFDictionaryGetValue(d, CFSTR("Combined Parts"));
    if (parts && CFGetTypeID(parts) == CFArrayGetTypeID()) for (CFIndex i = 0; i < CFArrayGetCount(parts); i++) {
        CFDictionaryRef part = CFArrayGetValueAtIndex(parts, i);
        if (CFGetTypeID(part) == CFDictionaryGetTypeID()) set_charge(a, part);
    }
    // The charge of both earbuds together only repeats the lower one.
    if (a->charge[PART_LEFT].percent >= 0 || a->charge[PART_RIGHT].percent >= 0) a->charge[PART_WHOLE].percent = -1;
    if (new && has_charge(a)) naccessories++;
}

// macOS lists the latest first; by name, they keep their places.
static int by_name(const void *a, const void *b) {
    const Accessory *x = a, *y = b;
    int order = strcmp(x->name, y->name);
    return order ? order : strcmp(x->id, y->id);
}

static void read_sources(CFArrayRef list) {  // of dictionaries
    naccessories = 0;
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        CFDictionaryRef d = CFArrayGetValueAtIndex(list, i);
        if (d && CFGetTypeID(d) == CFDictionaryGetTypeID()) add(d);
    }
    qsort(accessories, (size_t)naccessories, sizeof *accessories, by_name);
}

void accessories_sample(void) {
    static CFTypeRef (*copy)(int);
    static bool looked;
    if (!looked) looked = true, copy = (CFTypeRef (*)(int))dlsym(RTLD_DEFAULT, "IOPSCopyPowerSourcesByType");
    CFTypeRef info = copy ? copy(SOURCES_ACCESSORY) : NULL;
    CFArrayRef sources = info ? IOPSCopyPowerSourcesList(info) : NULL;
    CFMutableArrayRef list = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    for (CFIndex i = 0; sources && i < CFArrayGetCount(sources); i++) {
        CFDictionaryRef d = IOPSGetPowerSourceDescription(info, CFArrayGetValueAtIndex(sources, i));
        if (d) CFArrayAppendValue(list, d);
    }
    read_sources(list);
    CFRelease(list);
    if (sources) CFRelease(sources);
    if (info) CFRelease(info);
}

// ---------------------------------------------------------------- report

const char *accessory_kind_name(AccessoryKind kind) {
    static const char *names[] = {"Device", "Headphones", "Speaker", "Keyboard", "Mouse", "Trackpad", "Phone", "Watch", "Game controller", "Stylus"};
    return names[kind];
}

void accessories_report(void) {
    static const char *parts[] = {"Battery", "Left", "Right", "Case"};
    if (!naccessories) puts("No connected device tells macOS its battery charge.");
    for (int i = 0; i < naccessories; i++) {
        const Accessory *a = &accessories[i];
        printf("%s%s", i ? "\n" : "", accessory_kind_name(a->kind));
        a->name[0] ? printf(": %s\n", a->name) : puts("");
        for (int p = 0; p < PART_COUNT; p++) {
            const AccessoryCharge *c = &a->charge[p];
            if (c->percent >= 0) printf("  %-8s %3d%%%s\n", parts[p], c->percent, c->charging ? "  charging" : c->low ? "  low" : "");
        }
    }
}
