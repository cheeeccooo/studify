# Studify

Studio trasformato in un roguelike. Le regole complete sono in [DESIGN.md](DESIGN.md).

## Primi passi

1. **Installa** (vedi sotto) e fai il login a Claude Code una volta: apri un terminale e lancia `claude`.
2. **Avvia** con `play.sh` (Mac, Linux) o `play.bat` (Windows).
3. **Crea un world**: *Worlds* → *Crea nuovo world*. Dai un nome alla materia, trascina sulla finestra la cartella con
   tutto il materiale del corso (libri, dispense, schede, esami, soluzioni) e, se la sai, la data dell'esame.
   Il materiale di carta va fotografato: l'indice del libro, le pagine di esercizi (e di soluzioni, se ci sono),
   formulari e riepiloghi. Le foto (jpg, png, heic) vanno insieme al resto; la teoria la leggerai sul libro.
   *Evoca il Demiurgo*: legge tutto e costruisce il world. Per un corso intero servono 20-40 minuti; puoi chiudere
   l'app, riprende da solo. Se il limite di utilizzo di Claude finisce, aspetta il reset e riparte.
   Dopo puoi cambiare tutto con *MODIFICA* sulla scheda del world: data, tipo d'esame, voto obiettivo, materiale da
   aggiungere. Il Demiurgo integra i file nuovi senza toccare ciò che c'è e i tuoi progressi, poi rifà la verifica del world.
4. **Gioca**: dal world, *Inizia run*. Sulla mappa scegli il percorso; le stanze nemico possono essere teoria
   (leggi fino alla pagina indicata, nel PDF dell'app o sul libro di carta), esercizi a tempo o a vite (con autocorrezione); a volte una stanza è hardcore: più difficile, ma paga di più. A fine piano c'è il
   boss. Lo score si incassa solo finendo la run; nel *Supermarket* lo spendi in svago.
5. **Il traguardo**: con tutte le lezioni fatte e ogni capacità allenata, nel world compare *Evoca il Demiurgo*: scrive
   la sua prova d'esame, e batterlo vale il **platino**. Il **Dead God** è fare ogni singola cosa.

Per poco materiale o un capitolo solo c'è la *Partita rapida*: una run unica con checkpoint, chiusa dall'Enigmista.
Se carichi solo teoria (dispense, appunti, un capitolo), gli esercizi e le domande di comprensione li plasma l'Enigmista,
su misura per quelle pagine, e un revisore li ricontrolla prima che arrivino nelle stanze.

## Installazione

Clona o copia la cartella, poi:

| Sistema | Installa | Gioca |
|---|---|---|
| macOS | `./install.sh` | `./play.sh` |
| Linux (apt, dnf, pacman) | `./install.sh` | `./play.sh` |
| Windows | doppio clic su `install.bat` | doppio clic su `play.bat` |

L'installer aggiunge solo ciò che manca: compilatore C++, CMake 3.21+, TeX (TeX Live, MacTeX, BasicTeX o MiKTeX, più i
pochi pacchetti LaTeX che servono), Poppler (`pdftoppm`, con cui Claude Code legge le pagine dei PDF), Claude Code.
Riconosce anche ciò che è stato installato a mano o con un altro gestore (npm, MacPorts, la CMake di Visual Studio).
Poi compila il gioco (la prima volta scarica raylib, nlohmann/json e PDFium, circa un minuto) e lancia i test.
Prima di fare qualsiasi cosa dice cosa ha trovato, cosa installerebbe e dove, e chiede conferma. Si può rilanciare
quando si vuole.
Dopo l'installazione, lancia `claude` una volta in un terminale per fare il login.

### Aggiornare e disinstallare

| Sistema | Aggiorna | Disinstalla |
|---|---|---|
| macOS, Linux | `./update.sh` | `./uninstall.sh` |
| Windows | doppio clic su `update.bat` | doppio clic su `uninstall.bat` |

L'aggiornamento controlla su GitHub se c'è una versione nuova e dice cosa cambia. Se confermi, la scarica e passa
all'installer, che controlla anche i requisiti nuovi prima di ricompilare. I tuoi dati (`worlds/`, `quick/`, `save/`)
non vengono toccati; eventuali modifiche tue ai file del gioco vengono messe da parte con `git stash`.

La disinstallazione chiede pezzo per pezzo cosa togliere e cosa tenere: la cartella intera (con la possibilità di
mettere da parte world e profilo in `~/Studify-dati-<data>`), oppure il gioco compilato, i world e il profilo separatamente.
Dei programmi esterni propone di togliere solo quelli installati da Studify, che l'installer annota in `.installati`:
ciò che c'era già non viene mai toccato. Prima di eseguire riepiloga e chiede conferma.

A mano, con compilatore e CMake già presenti:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

`-DSTUDIFY_SYSTEM_DEPS=ON` usa raylib e nlohmann/json già installati invece di scaricarli. PDFium arriva sempre
precompilato (versione fissata in `CMakeLists.txt`) e la sua libreria viene copiata accanto all'eseguibile.

## Dati

| Percorso | Contenuto |
|---|---|
| `worlds/<nome>/world.json` | Il world: esame, argomenti, mappa delle pagine |
| `worlds/<nome>/progress.json` | Progresso e velocità personale (creato dall'app) |
| `data/meta_shop.json` | Premi del supermarket, durata di partenza, fissa o minima |
| `save/profile.json` | Score, token, cronometro totale, durate reali dei premi |
| `save/run.json` | La run in corso |
| `save/log.jsonl` | Ogni evento con timestamp: il dataset per tarare l'inflazione |

Tutti i tempi sono timestamp: chiudere l'app non ferma nulla. Una stanza aperta continua a scorrere,
e al riavvio si applicano cuori persi e run scadute.

## Scrivere un world a mano

Finché il Demiurgo non lo genera dai PDF con Claude Code, un world si scrive così:

```json
{
  "name": "Analisi 2",
  "exam": { "date": "2027-01-20", "cfu": 9, "target_grade": 27, "type": "scritto" },
  "topics": [
    { "id": "t1", "title": "Integrali doppi" },
    { "id": "t2", "title": "Integrali tripli", "requires": ["t1"] }
  ],
  "page_ranges": [
    { "source": "dispense.pdf", "from": 1,  "to": 40, "topic": "t1", "difficulty": 3, "est_minutes": 5 },
    { "source": "dispense.pdf", "from": 41, "to": 90, "topic": "t2", "difficulty": 4, "est_minutes": 7 }
  ]
}
```

`page_ranges` raggruppa pagine con le stesse caratteristiche; in alternativa `pages` le elenca una per una
(`source`, `page`, `topic`, `difficulty` 1-5, `est_minutes`). Le stime iniziali contano poco: l'app le corregge
con i tuoi tempi reali, partendo da 3 stanze di calibrazione con tempo generoso.

## Semplificazioni attuali

Rispetto al design completo, in attesa delle tappe successive:

- Il boss di fine piano usa i quesiti d'esame originali; il materiale AGGIUNTO si genera a mano, non tra una run e l'altra.
- Il megatoken cade raramente dalle stanze (1%, 3% da quelle grandi).
- Cleared room si attiva dopo il primo minuto.

## Il Demiurgo da terminale

```sh
./build/studify_demiurge new <cartella_materiale> "Nome materia" [AAAA-MM-GG]
./build/studify_demiurge run worlds/<nome>     # riprende un world interrotto
./build/studify_demiurge boss worlds/<nome>    # scrive e compila la prova del Demiurgo
./build/studify_demiurge boss worlds/<nome> lacune   # esercizi AGGIUNTI per le lacune
```

Se il limite di utilizzo di Claude finisce, il Demiurgo aspetta l'ora di reset e riprende da solo.
Ogni chiamata ai sub-agenti è registrata in `worlds/<nome>/demiurge/calls/` (prompt, risposta, errori).

## Debug

- `STUDIFY_SAVE_DIR=<dir>` usa un'altra cartella di salvataggio.
- `STUDIFY_SHOT=<file.png>` salva uno screenshot dopo 2 secondi ed esce.
- `STUDIFY_DEMO=clear|death|shop|worlds|settings|run|resetall|detail:<world>|edit:<world>|library:<world>` apre direttamente una schermata
  (con `detail:`, `STUDIFY_FLOORS=1-4` apre la scelta dei piani).
- `STUDIFY_ROOT=<dir>` indica la cartella del gioco se l'eseguibile è stato spostato.
