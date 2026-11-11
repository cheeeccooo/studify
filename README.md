# Studify

Studify trasforma lo studio in un roguelike alla *The Binding of Isaac*. Si dà il materiale di un corso a un'AI (il **Demiurgo**, cioè Claude Code), che lo legge e costruisce un **world**: la mappa delle pagine, gli argomenti, gli esercizi trascritti. Poi si gioca: ogni **run** è una sessione di studio fatta di stanze su una mappa a bivi, con un tempo nascosto da battere, cuori, oggetti e boss. Lo score che si guadagna si spende fuori dalla run in svago vero, a un prezzo che sale se si è in ritardo sull'esame. Le regole complete sono in [DESIGN.md](DESIGN.md).

È un progetto personale per una persona sola; questa è la versione **V1.1 beta**.

## Primi passi

1. **Installa** (sotto) e fai il login a Claude Code una volta: apri un terminale e lancia `claude`.
2. **Avvia** con `play.sh` (macOS, Linux) o `play.bat` (Windows).
3. **Crea un world**: *Worlds* → *Crea nuovo world*. Dai un nome alla materia, trascina sulla finestra la cartella con tutto il materiale del corso (libri, dispense, schede, esami, soluzioni) e, se la sai, la data dell'esame. Il materiale di carta va fotografato: l'indice del libro, le pagine di esercizi e di soluzioni, formulari e riepiloghi. Il Demiurgo legge tutto e costruisce il world: per un corso intero servono 20-40 minuti; puoi chiudere l'app, riprende da solo. Dopo puoi cambiare tutto con *MODIFICA* sulla scheda del world: data, voto obiettivo, materiale da aggiungere.
4. **Gioca**: dal world, *Inizia run* e scegli quanti piani. Sulla mappa scegli il percorso; le stanze sono teoria (leggi fino alla pagina indicata, nel PDF dell'app o sul libro), esercizi a tempo o a vite (con autocorrezione); a fine piano c'è il boss, una prova con i quesiti d'esame. Lo score si incassa solo finendo la run; nel *Supermarket* lo spendi in svago.
5. **Il traguardo**: all'80% del platino nel world compare *Sfida il Demiurgo*: scrive la sua prova d'esame, tu la svolgi sul quaderno, la fotografi e lui la corregge con un voto in trentesimi. Batterlo vale il **platino**. Il **Dead God** è fare ogni singola cosa.

Ogni argomento si studia anche da solo, dal suo pannello nel dettaglio del world: *Studia argomento* ed *Esercitati* sono sessioni fuori dalle run, la *Run su argomento* è una partita con solo ciò che serve per platinarlo, e *Completa ora* (sunto, un esercizio per tipo, poi il **Test del Padrone**) è per chi lo sa già. Chi batte il Padrone ne diventa padrone (una corona) e può toglierlo dalle run. Ogni argomento guadagna stelline: una per barra piena, la terza, passate 24 ore dalla seconda, completando un ripasso di teoria e superandone uno di esercizi (le barre non scendono mai); con tre stelline si sblocca *Sfida il Padrone*, che le trasforma in un diamante. Stelline e diamanti si vendono nel supermarket per token e megatoken. *Stats* mostra progressi e velocità, con il glossario; lo *Storico* tiene teoria, esercizi ed esami.

Per poco materiale o un capitolo solo c'è la *Partita rapida*: una run unica con checkpoint, chiusa dall'Enigmista. Se carichi solo teoria, gli esercizi li scrive lui, su misura per quelle pagine.

In qualunque momento la linguetta *CHAT* sul bordo destro apre la **chat con il Demiurgo**: conosce il world aperto e sa dove sei; con *SCREENSHOT* ritagli un pezzo dello schermo (una pagina, un esercizio, una correzione) e glielo alleghi. Si scelgono il modello (Sonnet 5.5, o Opus 5.5 per le domande difficili) e le chat passate dallo storico.

## Installazione

Clona o copia la cartella, poi:

| Sistema | Installa | Gioca | Aggiorna | Disinstalla |
|---|---|---|---|---|
| macOS, Linux (apt, dnf, pacman) | `./install.sh` | `./play.sh` | `./update.sh` | `./uninstall.sh` |
| Windows | `install.bat` | `play.bat` | `update.bat` | `uninstall.bat` |

L'installer aggiunge solo ciò che manca: compilatore C++, CMake 3.21+, TeX (TeX Live, MacTeX, BasicTeX o MiKTeX, più i pochi pacchetti LaTeX che servono), Poppler (`pdftoppm`, con cui Claude Code legge i PDF), Claude Code. Prima di fare qualsiasi cosa dice cosa ha trovato, cosa installerebbe e dove, e chiede conferma; annota in `.installati` ciò che installa davvero. Poi compila il gioco (la prima volta scarica raylib, nlohmann/json, MicroTeX e PDFium) e lancia i test.

L'aggiornamento controlla su GitHub se c'è una versione nuova, la scarica e rilancia l'installer; i tuoi dati (`worlds/`, `quick/`, `save/`) non vengono toccati. La disinstallazione chiede pezzo per pezzo cosa togliere e cosa tenere, e dei programmi esterni propone solo quelli installati da Studify.

A mano, con compilatore e CMake già presenti:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

`-DSTUDIFY_SYSTEM_DEPS=ON` usa raylib e nlohmann/json già installati. PDFium arriva sempre precompilato, a versione fissa. Una CI su GitHub (`.github/workflows/build.yml`) compila e testa sui tre sistemi a ogni push.

## Dati

| Percorso | Contenuto |
|---|---|
| `data/items.json`, `data/events.json`, `data/meta_shop.json` | Item, eventi, premi del supermarket |
| `data/demiurge/*.md`, `schemas.json` | I prompt del Demiurgo e gli schemi delle sue risposte |
| `worlds/<nome>/world.json` | Il world: esame, argomenti, capacità, pagine, esercizi, libreria |
| `worlds/<nome>/library/`, `items/`, `boss/`, `history/`, `demiurge/` | Materiale ordinato, trascrizioni, prova finale, storico, lavoro del Demiurgo |
| `worlds/<nome>/progress.json` | Progresso e velocità personali |
| `quick/<nome>/` | Le partite rapide, come i world |
| `save/profile.json`, `run.json`, `room_ui.json`, `settings.json` | Profilo, run in corso, cosa si stava facendo nella stanza, impostazioni |
| `save/log.jsonl` | Ogni evento con timestamp e, se è di una run, il suo seed: alimenta l'inflazione, quanto manca al platino e Gestisci run |
| `save/chat/<data>.json`, `save/chat/<data>/` | Le chat con il Demiurgo e i loro screenshot |

Tutti i tempi sono timestamp: chiudere l'app non ferma nulla. Al riavvio i tempi sono rimasti fermi e si riprende da dove si era; il tempo fuori dall'app si somma, e a 5 minuti in tutto la run è persa.

Un world si può anche scrivere a mano: `name`, `exam` (`date`, `cfu`, `target_grade`, `type`), `topics` (`id`, `title`, `requires`), `pages` (`source`, `page`, `topic`, `difficulty` 1-5, `est_minutes`) o `page_ranges` (`from`, `to`), `exercises` (`id`, `source`, `page`, `requires`, `difficulty`, `est_minutes`). Le stime contano poco: l'app le corregge con i tempi reali.

## Il Demiurgo da terminale

```sh
./build/studify_demiurge new <cartella_materiale> "Nome materia" [AAAA-MM-GG]
./build/studify_demiurge quick <cartella_materiale> "Nome"
./build/studify_demiurge run worlds/<nome>                 # riprende un world interrotto
./build/studify_demiurge boss worlds/<nome> [enigmista|lacune]   # la prova finale, o esercizi per le lacune
./build/studify_demiurge grade worlds/<nome> <foto o pdf>...     # corregge un elaborato
./build/studify_demiurge types worlds/<nome>                     # tipo e argomento principale di ogni esercizio
./build/studify_demiurge master worlds/<nome> <argomento>        # sunto e Test del Padrone di un argomento
```

Ogni chiamata ai sub-agenti è registrata in `worlds/<nome>/demiurge/calls/` (prompt, risposta, errori).

## Com'è organizzato il codice

C++20, CMake, dipendenze scaricate da CMake a versione fissa: raylib (finestra, disegno, audio), nlohmann/json, MicroTeX (le formule), PDFium (i PDF). Tre eseguibili: `studify` (il gioco), `studify_demiurge` (il Demiurgo da terminale) e `test_core` (i test). Ogni file comincia con poche righe che dicono cosa contiene.

| Cartella | Namespace | Cosa c'è |
|---|---|---|
| `src/core/` | `st` | Le regole di gioco, senza grafica: `run` (run, mappa, stanze, cuori, score, break, boss, sala giochi), `items` (item, contenitori, shop, diavolo), `events`, `profile` (score, token, svago), `inflation` (ritmo, tasso di cambio, quanto manca al platino), `settings`, `rng` |
| `src/world/` | `st` | Il world e il progresso: `world` (caricamento, velocità personali, platino, scelta degli esercizi), `knowledge` (argomenti, padronanza, ripasso), `history` (lo storico), `registry` (le schede delle stanze: ricalcolo dei progressi, cestino, migrazione) |
| `src/save/` | `st` | Lettura e scrittura di profilo, run, progresso, impostazioni, log |
| `src/ai/` | `st::ai`, `st::proc` | Claude Code: `agent` (una chiamata `claude -p`), `demiurge*` (la costruzione del world, fase per fase, e l'aggiornamento), `forge` (prova finale, correzione, lacune, grafici, trascrizioni 1:1), `types` (i tipi degli esercizi), `master` (sunto e Test del Padrone), `chat` (le chat salvate e la domanda al Demiurgo), `process` (processi, finestre di sistema, TeX), `common` (file e prompt) |
| `src/pdf/` | `st::pdf` | PDFium: pagine e PDF composti |
| `src/ui/` | `ui`, `sapp` | L'interfaccia con raylib. `ui.*` i mattoni (testi, tasti, campi, pannelli); `math`, `rich_text`, `sheets` le formule, il testo con formule e i fogli; `pdf_view` il lettore di PDF; `audio`, `awake`, `platform`, `macos.mm` il sistema. `app_state.hpp` lo stato dell'app e le funzioni che le schermate si scambiano; `app.cpp` il main, i salvataggi e la run; le schermate in `screens_*.cpp` (menu, world, world_forms, run, room, exam, quiz, map, casino, knowledge, history, debug) e la chat con il Demiurgo in `screens_chat.cpp`; `demo.cpp` gli hook per le prove |
| `tests/` | | `test_core.cpp` (le regole, deterministiche dal seed) e `test_ai.cpp` (le parti del Demiurgo senza Claude). Si lanciano con `ctest` |
| `tools/` | | `demiurge_cli.cpp` |

Il filo di un frame: `main` in `app.cpp` aggiorna il core (`update`), fa avanzare i lavori in sottofondo e chiama `draw_frame`, che disegna la schermata corrente; ogni schermata è una funzione `draw_*` che legge e cambia `app`, chiama le regole del core e disegna con `ui::`. Le regole non sanno niente della grafica: tutto ciò che decide cuori, score, tempi e premi sta in `core` e `world`, ed è coperto dai test.

## Prove e debug

Variabili d'ambiente per provare l'app senza toccare i dati veri (`STUDIFY_ROOT=<cartella>` indica una copia della cartella del gioco, `STUDIFY_SAVE_DIR=<cartella>` un'altra cartella di salvataggio):

- `STUDIFY_SHOT=<file.png>` salva uno screenshot dopo 2 secondi (`STUDIFY_SHOT_AT=<secondi>`) ed esce. Il percorso è relativo alla cartella di lavoro.
- `STUDIFY_DEMO=<cosa>` apre direttamente una schermata o una situazione: `worlds`, `quick`, `new`, `settings`, `debugmenu`, `monitor`, `shop`, `summary` (il riepilogo; `summary:<0-4>[:<indietro>]` per giorno, settimana, mese, anno, totale e quanti periodi fa; nel menu `STUDIFY_STREAK=<giorni>` finge la serie, `STUDIFY_STREAK_SEEN=<giorni>` quella già festeggiata, per vedere la festa, e `STUDIFY_STREAK_VIEW=1` apre la scala dei traguardi), `clear`, `death`, `run`, `resetall`, `math`, `mathcheck`, `icons` (tutte le icone in griglia); `detail:<world>`, `edit:<world>`, `library:<world>`, `reset:<world>`, `history:<world>[:0-2]` (teoria, esercizi, esami; `STUDIFY_EXAMS=<0-3>` sceglie boss, Padrone, Enigmista o Demiurgo e `STUDIFY_SELECT=<n>` apre la voce n), `final:<world>`, `debug:<world>`, `rates:<world>`, `runs:<world>`, `progress:<world>`, `stats:<world>` (con `STUDIFY_GLOSSARY=1` il glossario), `session:<world>:<argomento>:teoria|ripasso|esercizi|fine` `master:<world>:<argomento>:0|1|2|test|fine` e `topicrun:<world>:<argomento>` (solo su una copia), `discard:<world>` (una run di prova scartata subito, come il tasto in modalità debug), `deleteworld:<world>` (solo su una copia); `map:<world>` (anche `mapshop`, `maptreasure`, `mapbreak`, `mapevent`, `mapgamble`, `mapdevil`, `mapangel`, `maphard`; con `STUDIFY_ALARM=<secondi>` l'allarme tra le stanze suona da tanti secondi, da 60 con i serpenti, `STUDIFY_ALARM_PROMPT=1` fa comparire «sei ancora qui?» e `STUDIFY_ALARM_TYPED=<lettere>` apre la frase già scritta fin lì; con `STUDIFY_SHOT` l'allarme è muto); la chat con una conversazione di prova: `chat`, `chatempty` (vuota), `chathistory`, `chatcapture` (il riquadro da catturare), `chatgrab` (lo ritaglia e lo allega), `chatview` (lo ritaglia e lo apre in grande), `chatsend` (manda la domanda: con un `claude` finto nei Settings si prova tutto il giro), tutti anche con `:<world>`.
- Con `shop`, `STUDIFY_INFLATION=1` apre il riquadro dell'inflazione.
- Con `final:` vale `STUDIFY_REAL=<n>` (la prova reale n-esima, dalla più recente). Con `detail:` valgono `STUDIFY_FLOORS=1-4` (la scelta dei piani), `STUDIFY_RAPID=1-10` (le stanze della run rapida), `STUDIFY_CHALLENGE=1` (la scelta della prova della sfida), `STUDIFY_TOPIC=<argomento>` (il suo pannello). Con `history:` `STUDIFY_REVEAL=<esercizio>` lo apre nella scheda Esercizi. Con `run` e `debug:` `STUDIFY_THEORY=<argomento>[,<argomento>...][:full]` apre la teoria accanto agli esercizi.
- Con `debug:<world>` `STUDIFY_DEBUG_TEST=<test>` avvia un test del menu di debug: `teoria`, `grande`, `tempo`, `vite`, `correzione`, `boss_tempo`, `boss_vite`, `boss_correzione`, `enigmista`, `enigmista_correzione`, `finale`, `finale_scadenza`, `consegna`, `consegna_da_solo`, `mappa`, `mappa_fine`, `shop`, `tesoro`, `tesoro_chiuso`, `segreta`, `giochi`, `diavolo`, `angel`, `break`, `clear`, `morte`. Con `consegna`: `STUDIFY_EXAM_TEX=<cartella>` scrive lì la prova finta come la riceve chi corregge, `STUDIFY_GRADE=<voto.json>` mostra una correzione già fatta, `STUDIFY_EXAM_APP=1` la prova nell'app; con `correzione`: `STUDIFY_OVERVIEW=1` la vista a colpo d'occhio, `STUDIFY_QSCROLL=<px>` lo scorrimento.
- Con `map*:` `STUDIFY_CASINO=slot|slotwin|chicken|chickenhit|aviator|aviatorcrash|roulette|roulettebang|wheel|wheelspin|wheelmid` apre la sala giochi su quel minigioco.

Su Linux senza schermo: `xvfb-run -a -s "-screen 0 1280x800x24" ./build/studify`.
