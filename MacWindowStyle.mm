#include "MacWindowStyle.h"

#import <AppKit/AppKit.h>

void applyMacAppAppearance(bool dark)
{
    if (!NSApp)
        return;

    NSAppearance *appearance = [NSAppearance appearanceNamed:(dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua)];
    [NSApp setAppearance:appearance];

    NSColor *barColor = dark
        ? [NSColor colorWithSRGBRed:0.094 green:0.094 blue:0.094 alpha:1.0]  // #181818
        : [NSColor colorWithSRGBRed:0.965 green:0.969 blue:0.976 alpha:1.0]; // #F6F7F9

    for (NSWindow *win in [NSApp windows]) {
        [win setAppearance:appearance];
        [win setBackgroundColor:barColor];
    }
}
