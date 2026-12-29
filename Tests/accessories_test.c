// Tests how the power sources of macOS become devices. Needs no devices, so it also runs on a virtual machine.
#include "../Sources/Core/accessories.c"  // for its static functions

static int failures;

static void check(bool ok, const char *what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static CFMutableDictionaryRef source(CFStringRef group, CFStringRef name, CFStringRef category, CFStringRef part, int percent, bool charging) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (group) CFDictionarySetValue(d, CFSTR("Group Identifier"), group);
    if (name) CFDictionarySetValue(d, CFSTR("Name"), name);
    if (category) CFDictionarySetValue(d, CFSTR("Accessory Category"), category);
    if (part) CFDictionarySetValue(d, CFSTR("Part Identifier"), part);
    CFNumberRef n = CFNumberCreate(NULL, kCFNumberIntType, &percent);
    CFDictionarySetValue(d, CFSTR("Current Capacity"), n);
    CFRelease(n);
    CFDictionarySetValue(d, CFSTR("Is Charging"), charging ? kCFBooleanTrue : kCFBooleanFalse);
    return d;
}

static void made_by(CFMutableDictionaryRef d, int vendor, int product) {
    CFNumberRef v = CFNumberCreate(NULL, kCFNumberIntType, &vendor), p = CFNumberCreate(NULL, kCFNumberIntType, &product);
    CFDictionarySetValue(d, CFSTR("Vendor ID"), v), CFDictionarySetValue(d, CFSTR("Product ID"), p);
    CFRelease(v), CFRelease(p);
}

static void read_list(CFMutableDictionaryRef *d, int n) {
    CFArrayRef list = CFArrayCreate(NULL, (const void **)d, n, &kCFTypeArrayCallBacks);
    for (int i = 0; i < n; i++) CFRelease(d[i]);
    read_sources(list);
    CFRelease(list);
}

static int percent(int device, AccessoryPart part) { return accessories[device].charge[part].percent; }

static void earbuds_and_their_case_are_one_device(void) {
    for (int case_first = 0; case_first < 2; case_first++) {
        CFMutableDictionaryRef both = source(CFSTR("A"), CFSTR("My AirPods"), CFSTR("Headset"), CFSTR("Combined"), 15, false);
        const void *parts[] = {source(CFSTR("A"), CFSTR("My AirPods"), CFSTR("Headset"), CFSTR("Left"), 65, true),
                               source(CFSTR("A"), CFSTR("My AirPods"), CFSTR("Headset"), CFSTR("Right"), 15, false)};
        CFArrayRef list = CFArrayCreate(NULL, parts, 2, &kCFTypeArrayCallBacks);
        CFRelease(parts[0]), CFRelease(parts[1]);
        CFDictionarySetValue(both, CFSTR("Combined Parts"), list);
        CFRelease(list);
        CFMutableDictionaryRef box = source(CFSTR("A"), CFSTR("My AirPods Case"), CFSTR("Audio Battery Case"), CFSTR("Case"), 61, true);
        read_list((CFMutableDictionaryRef[]){case_first ? box : both, case_first ? both : box}, 2);
        check(naccessories == 1 && !strcmp(accessories[0].name, "My AirPods") && accessories[0].kind == ACCESSORY_HEADPHONES,
              case_first ? "one device, case listed first" : "one device, case listed last");
        check(percent(0, PART_LEFT) == 65 && percent(0, PART_RIGHT) == 15 && percent(0, PART_CASE) == 61 && percent(0, PART_WHOLE) == -1, "each part has its own charge");
        const AccessoryCharge *c = accessories[0].charge;
        check(c[PART_LEFT].charging && !c[PART_RIGHT].charging && c[PART_CASE].charging, "each part says whether it charges");
        check(!c[PART_LEFT].low && c[PART_RIGHT].low && !c[PART_CASE].low, "only the low part is low");
    }
}

static void other_devices(void) {
    read_list((CFMutableDictionaryRef[]){source(CFSTR("B"), CFSTR("Mouse"), CFSTR("Mouse"), NULL, 80, false),
                                         source(CFSTR("C"), CFSTR("Keyboard"), CFSTR("Keyboard"), NULL, 10, true)}, 2);
    check(naccessories == 2 && !strcmp(accessories[0].name, "Keyboard") && !strcmp(accessories[1].name, "Mouse"), "sorted by name");
    check(percent(1, PART_WHOLE) == 80 && percent(1, PART_LEFT) == -1 && percent(1, PART_CASE) == -1, "one battery, one charge");
    check(!accessories[0].charge[PART_WHOLE].low, "a charging device is not low");

    read_list((CFMutableDictionaryRef[]){source(NULL, NULL, NULL, NULL, 50, false)}, 1);
    check(naccessories == 1 && !accessories[0].name[0] && accessories[0].kind == ACCESSORY_OTHER, "a device that says little is still shown");

    read_list((CFMutableDictionaryRef[]){source(CFSTR("D"), CFSTR("Silent"), CFSTR("Speaker"), NULL, -1, false)}, 1);
    check(naccessories == 0, "a device without a charge is left out");

    CFMutableDictionaryRef apple = source(CFSTR("F"), CFSTR("1"), CFSTR("Headset"), NULL, 50, false), other = source(CFSTR("G"), CFSTR("2"), CFSTR("Headset"), NULL, 50, false);
    made_by(apple, 76, 0x201B), made_by(other, 1, 0x201B);
    read_list((CFMutableDictionaryRef[]){apple, other}, 2);
    check(accessories[0].apple_product == 0x201B && accessories[1].apple_product == 0, "only a product of Apple counts as one");

    CFMutableDictionaryRef many[MAX_ACCESSORIES + 4];
    for (int i = 0; i < MAX_ACCESSORIES + 4; i++) {
        CFStringRef id = CFStringCreateWithFormat(NULL, NULL, CFSTR("device %d"), i);
        many[i] = source(id, id, CFSTR("Mouse"), NULL, 50, false);
        CFRelease(id);
    }
    read_list(many, MAX_ACCESSORIES + 4);
    check(naccessories == MAX_ACCESSORIES, "too many devices do not overflow the list");

    CFMutableStringRef name = CFStringCreateMutable(NULL, 0);
    for (int i = 0; i < 100; i++) CFStringAppend(name, CFSTR("ệ"));
    read_list((CFMutableDictionaryRef[]){source(CFSTR("E"), name, CFSTR("Mouse"), NULL, 50, false)}, 1);
    check(strlen(accessories[0].name) == 126, "a long name is cut between two letters");
    CFRelease(name);

    read_sources(NULL);
    check(naccessories == 0, "nothing connected");
}

int main(void) {
    earbuds_and_their_case_are_one_device();
    other_devices();
    printf("%d failed\n", failures);
    return failures != 0;
}
