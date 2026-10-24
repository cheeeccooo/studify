// Le parti native di macOS: il pannello per scegliere i file e lo schermo intero "da finestra".
#include "ui/macos.hpp"

#import <Cocoa/Cocoa.h>

namespace sapp::macos {

std::vector<std::string> pick_paths(void* window, bool folder, bool exam) {
    std::vector<std::string> out;
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseDirectories = folder;
        panel.canChooseFiles = !folder;
        panel.allowsMultipleSelection = !folder;
        panel.message = folder ? @"Cartella del materiale" : exam ? @"Foto o PDF dello svolgimento" : @"File del materiale";
        panel.prompt = @"Scegli";
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        if (exam) panel.allowedFileTypes = @[ @"pdf", @"jpg", @"jpeg", @"png", @"heic", @"webp" ];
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

void fill_screen(void* window, bool on) {
    static NSRect before = NSZeroRect;
    static bool filled = false;
    NSWindow* win = (__bridge NSWindow*)window;
    if (!win || on == filled) return;
    @autoreleasepool {
        auto buttons = [&](BOOL hidden) {
            for (NSWindowButton b : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton})
                [[win standardWindowButton:b] setHidden:hidden];
        };
        if (on) {
            before = win.frame;
            win.styleMask |= NSWindowStyleMaskFullSizeContentView;
            win.titlebarAppearsTransparent = YES;
            win.titleVisibility = NSWindowTitleHidden;
            buttons(YES);
            NSScreen* screen = win.screen ? win.screen : NSScreen.mainScreen;
            [win setFrame:screen.visibleFrame display:YES animate:NO];
        } else {
            win.styleMask &= ~NSWindowStyleMaskFullSizeContentView;
            win.titlebarAppearsTransparent = NO;
            win.titleVisibility = NSWindowTitleVisible;
            buttons(NO);
            if (!NSIsEmptyRect(before)) [win setFrame:before display:YES animate:NO];
        }
        filled = on;
    }
}

} // namespace sapp::macos
