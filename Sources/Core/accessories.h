// Battery charge of the devices that are connected to this Mac, such as AirPods, a mouse or a keyboard.
#ifndef ACCESSORIES_H
#define ACCESSORIES_H

#include <stdbool.h>

#define MAX_ACCESSORIES 16

typedef enum {
    ACCESSORY_OTHER, ACCESSORY_HEADPHONES, ACCESSORY_SPEAKER, ACCESSORY_KEYBOARD, ACCESSORY_MOUSE, ACCESSORY_TRACKPAD,
    ACCESSORY_PHONE, ACCESSORY_WATCH, ACCESSORY_GAMEPAD, ACCESSORY_STYLUS
} AccessoryKind;

// Most devices have one battery. Earbuds have one each, and one more in their case.
typedef enum { PART_WHOLE, PART_LEFT, PART_RIGHT, PART_CASE, PART_COUNT } AccessoryPart;

typedef struct {
    int percent;                 // -1: this part does not exist or does not say
    bool charging, low;
} AccessoryCharge;

typedef struct {
    char id[64];                 // the same for every part of a device
    char name[128];              // "" if unknown
    AccessoryKind kind;
    int apple_product;           // which AirPods, for example, or 0 if Apple did not make it
    AccessoryCharge charge[PART_COUNT];
} Accessory;

extern Accessory accessories[MAX_ACCESSORIES];
extern int naccessories;

void accessories_sample(void);
void accessories_report(void);   // prints them
const char *accessory_kind_name(AccessoryKind kind);

#endif
