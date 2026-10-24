// Le parti native di macOS: il pannello per scegliere i file e lo schermo intero.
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

} // namespace sapp::macos
