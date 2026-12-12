#pragma once
#include <raylib.h>

// Effetti sonori sintetizzati al volo: nessun file audio da distribuire.
namespace audio {

struct Sounds {
    Sound fanfare;  // stanza superata
    Sound alarm;    // l'allarme di un timer scaduto: in loop, fortissimo
    Sound hurt;     // mezzo cuore perso
    Sound death;
    Sound click;
    Sound coin;     // drop, acquisti
    Sound complete; // run completata
    Sound timeup;   // un timer scaduto (tempo da battere, prova, stima della correzione...)
    Sound win;      // sfida vinta: allegro
    Sound lose;     // sfida persa: triste
    Sound boom;     // una bomba esplode
};

Sounds load();
void unload(Sounds& s);

} // namespace audio
