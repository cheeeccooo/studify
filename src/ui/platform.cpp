// La finestra e il sistema: lo schermo intero e le finestre di sistema per scegliere i file (materiale ed elaborato).
// Su macOS passano dal codice nativo in macos.mm, altrove da raylib e da un processo in sottofondo.
#include <future>

#include "ai/process.hpp"
#include "ui/app_state.hpp"
#ifdef __APPLE__
#include "ui/macos.hpp"
#endif

namespace sapp {

std::future<std::vector<std::string>> open_picker(bool folder, proc::Pick kind, std::shared_ptr<std::atomic<bool>>* cancel) {
    *cancel = std::make_shared<std::atomic<bool>>(false);
#ifdef __APPLE__
    // Il pannello di sistema, modale sulla finestra: subito, sullo stesso desktop, e l'app non risponde finché è aperto
    std::promise<std::vector<std::string>> done;
    done.set_value(macos::pick_paths(GetWindowHandle(), folder, kind));
    return done.get_future();
#else
    // A schermo intero la finestra di sistema finirebbe sotto l'app: lo schermo intero si toglie finché è aperta
    if (app->settings.fullscreen && !app->picker_left_fullscreen) ToggleBorderlessWindowed(), app->picker_left_fullscreen = true;
    return std::async(std::launch::async, [folder, kind, c = *cancel] { return proc::pick_paths(folder, kind, c.get()); });
#endif
}

void set_fullscreen(bool on) {
    app->fullscreen_pending_until = GetTime() + 3; // l'animazione di macOS dura un attimo: fino ad allora lo stato è quello di prima
#ifdef __APPLE__
    macos::fullscreen(GetWindowHandle(), on); // lo schermo intero di macOS: un desktop suo, si cambia scorrendo
#else
    if (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) != on) ToggleBorderlessWindowed();
#endif
}

static bool fullscreen_now() {
#ifdef __APPLE__
    return macos::is_fullscreen(GetWindowHandle());
#else
    return IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE);
#endif
}

void fullscreen_sync() {
#ifndef __APPLE__
    // Su Windows e Linux il tasto per lo schermo intero è F11 (su macOS il tasto verde della finestra)
    if (IsKeyPressed(KEY_F11)) {
        app->settings.fullscreen = !app->settings.fullscreen;
        set_fullscreen(app->settings.fullscreen);
        save_settings_now();
        return;
    }
#endif
    if (app->picker_left_fullscreen) return; // tolto apposta per la finestra dei file: torna da solo
    bool now = fullscreen_now();
    if (now == app->settings.fullscreen) {
        app->fullscreen_pending_until = 0;
        return;
    }
    if (GetTime() < app->fullscreen_pending_until) return;
    app->settings.fullscreen = now; // cambiato da fuori (il tasto verde): l'impostazione lo segue
    save_settings_now();
}

void picker_watch(bool closing) {
    if (closing) { // con l'app si chiudono anche le finestre aperte
        if (app->picker_cancel) *app->picker_cancel = true;
        if (app->picker.valid()) app->picker.wait();
        exam_picker_watch(true);
        return;
    }
    exam_picker_watch(false);
    if (app->picker_left_fullscreen && !app->picker.valid() && !app->exam_picker.valid() && !app->archive_picker.valid() &&
        !app->slots.picker.valid()) {
        set_fullscreen(true);
        app->picker_left_fullscreen = false;
    }
}

} // namespace sapp
