// Le parti native di macOS: il pannello per scegliere i file e lo schermo intero.
#include "ui/macos.hpp"

#import <Cocoa/Cocoa.h>

namespace sapp::macos {

std::vector<std::string> pick_paths(void* window, bool folder, st::proc::Pick kind) {
    std::vector<std::string> out;
    bool exam = kind == st::proc::Pick::Exam, archive = kind == st::proc::Pick::Archive;
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseDirectories = folder;
        panel.canChooseFiles = !folder;
        panel.canCreateDirectories = folder;
        panel.allowsMultipleSelection = !folder && !archive;
        panel.message = kind == st::proc::Pick::Install ? @"Dove metto Studify?"
                      : folder ? @"Cartella del materiale"
                      : archive ? @"Archivio di Studify da importare (.zip)"
                      : exam ? @"Foto o PDF dello svolgimento" : @"File del materiale";
        panel.prompt = archive ? @"Importa" : @"Scegli";
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        if (exam) panel.allowedFileTypes = @[ @"pdf", @"jpg", @"jpeg", @"png", @"heic", @"webp" ];
        if (archive) panel.allowedFileTypes = @[ @"zip" ];
#pragma clang diagnostic pop
        NSWindow* win = (__bridge NSWindow*)window;
        [NSApp activateIgnoringOtherApps:YES];
        if (win) [win makeKeyAndOrderFront:nil];
        // Modale: finché il pannello è aperto l'app non risponde (il ciclo di raylib è fermo qui)
        if ([panel runModal] == NSModalResponseOK)
            for (NSURL* url in panel.URLs) out.emplace_back(url.path.UTF8String);
        if (win) [win makeKeyAndOrderFront:nil];
    }
    return out;
}

void fullscreen(void* window, bool on) {
    NSWindow* win = (__bridge NSWindow*)window;
    if (!win) return;
    // Il desktop suo: la finestra deve poterci andare; il passaggio avviene al giro dopo del ciclo degli eventi (così
    // funziona anche appena aperta, prima che si veda)
    win.collectionBehavior = (win.collectionBehavior & ~NSWindowCollectionBehaviorFullScreenAuxiliary) |
                             NSWindowCollectionBehaviorFullScreenPrimary;
    dispatch_async(dispatch_get_main_queue(), ^{
        bool now = (win.styleMask & NSWindowStyleMaskFullScreen) != 0;
        if (now != on) [win toggleFullScreen:nil];
    });
}

bool is_fullscreen(void* window) {
    NSWindow* win = (__bridge NSWindow*)window;
    return win && (win.styleMask & NSWindowStyleMaskFullScreen) != 0;
}

bool screen_away() {
    // Lo stop lo annuncia il sistema: tra l'annuncio e il risveglio l'app può girare ancora un po', o a tratti
    static bool asleep = false, watching = false;
    if (!watching) {
        watching = true;
        NSNotificationCenter* nc = [[NSWorkspace sharedWorkspace] notificationCenter];
        [nc addObserverForName:NSWorkspaceWillSleepNotification object:nil queue:nil usingBlock:^(NSNotification*) { asleep = true; }];
        [nc addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:nil usingBlock:^(NSNotification*) { asleep = false; }];
    }
    if (asleep || CGDisplayIsAsleep(CGMainDisplayID())) return true;
    bool locked = false;
    if (CFDictionaryRef session = CGSessionCopyCurrentDictionary()) {
        CFTypeRef v = CFDictionaryGetValue(session, CFSTR("CGSSessionScreenIsLocked"));
        locked = v && CFGetTypeID(v) == CFBooleanGetTypeID() && CFBooleanGetValue(static_cast<CFBooleanRef>(v));
        CFRelease(session);
    }
    return locked;
}

} // namespace sapp::macos
