#include "MacWindowStyle.h"

#include <QMetaObject>
#include <QPointer>
#include <QWindow>
#include <atomic>

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

namespace {

QPointer<QWindow> g_mainWindow;
std::atomic<bool> g_isQuitting{false};
bool g_lifecycleInstalled = false;

using ShouldTerminateImp = NSApplicationTerminateReply (*)(id, SEL, NSApplication *);
using ShouldReopenImp = BOOL (*)(id, SEL, NSApplication *, BOOL);

ShouldTerminateImp g_origShouldTerminate = nullptr;
ShouldReopenImp g_origShouldReopen = nullptr;

void restoreMainWindow()
{
    if (!g_mainWindow)
        return;
    if (g_mainWindow->windowStates() & Qt::WindowMinimized) {
        g_mainWindow->showNormal();
    } else if (!g_mainWindow->isVisible()) {
        g_mainWindow->show();
    }
    g_mainWindow->raise();
    g_mainWindow->requestActivate();
}

NSApplicationTerminateReply traceBayShouldTerminate(id self, SEL _cmd, NSApplication *sender)
{
    g_isQuitting.store(true);
    NSApplicationTerminateReply reply = NSTerminateNow;
    if (g_origShouldTerminate) {
        reply = g_origShouldTerminate(self, _cmd, sender);
    }
    return reply;
}

BOOL traceBayShouldReopen(id self, SEL _cmd, NSApplication *sender, BOOL hasVisibleWindows)
{
    BOOL handled = YES;
    if (g_origShouldReopen) {
        handled = g_origShouldReopen(self, _cmd, sender, hasVisibleWindows);
    }
    if (g_mainWindow && (!hasVisibleWindows || !g_mainWindow->isVisible()
                         || (g_mainWindow->windowStates() & Qt::WindowMinimized))) {
        QMetaObject::invokeMethod(g_mainWindow, []() {
            restoreMainWindow();
        }, Qt::QueuedConnection);
    }
    return handled;
}

void attachDelegateHooksIfReady()
{
    if (g_lifecycleInstalled || !NSApp)
        return;
    id<NSApplicationDelegate> delegate = [NSApp delegate];
    if (!delegate)
        return;

    Class cls = object_getClass(delegate);
    if (!cls)
        return;

    SEL termSel = @selector(applicationShouldTerminate:);
    if (Method m = class_getInstanceMethod(cls, termSel)) {
        g_origShouldTerminate = reinterpret_cast<ShouldTerminateImp>(
            method_setImplementation(m, reinterpret_cast<IMP>(traceBayShouldTerminate)));
    } else {
        class_addMethod(cls, termSel, reinterpret_cast<IMP>(traceBayShouldTerminate), "Q@:@");
    }

    SEL reopenSel = @selector(applicationShouldHandleReopen:hasVisibleWindows:);
    if (Method m = class_getInstanceMethod(cls, reopenSel)) {
        g_origShouldReopen = reinterpret_cast<ShouldReopenImp>(
            method_setImplementation(m, reinterpret_cast<IMP>(traceBayShouldReopen)));
    } else {
        class_addMethod(cls, reopenSel, reinterpret_cast<IMP>(traceBayShouldReopen), "B@:@B");
    }

    g_lifecycleInstalled = true;
}

} // namespace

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

void installMacLifecycle(QWindow *mainWindow)
{
    g_mainWindow = mainWindow;
    g_isQuitting.store(false);

    attachDelegateHooksIfReady();
    if (!g_lifecycleInstalled) {
        [[NSNotificationCenter defaultCenter]
            addObserverForName:NSApplicationDidFinishLaunchingNotification
                        object:nil
                         queue:[NSOperationQueue mainQueue]
                    usingBlock:^(NSNotification *) {
                        attachDelegateHooksIfReady();
                    }];
    }
}

bool isMacAppQuitting()
{
    return g_isQuitting.load();
}
