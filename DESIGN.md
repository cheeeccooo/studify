# Studify — Design

App personale di aiuto allo studio che trasforma lo studio in un roguelike alla *The Binding of Isaac*: ogni sessione è una run casuale fatta di stanze, con cuori, oggetti, mappa a bivi e premi reali da riscattare fuori dalla run.

- **Utente**: uno solo, con ADHD, giocatore di roguelike. L'app non verrà pubblicata.
- **Linguaggio**: C++.
- **Piattaforme**: macOS, Windows, Linux. Un installer per sistema installa tutto il necessario (§15.3).
- **AI**: Claude Code, nel ruolo del Demiurgo (§14). Nessuna AI locale.
- **Requisiti esterni**: per ora solo **TeX Live** e **Claude Code**. Altre distribuzioni TeX e altri agenti potranno essere aggiunti in futuro.
- **Stato del documento**: regole approvate. I numeri segnati *da tarare* sono valori di partenza, elencati in [Valori da tarare](#17-valori-da-tarare).

---

## 1. Principi

1. **L'AI lavora fuori dalla run.** Costruisce il world e prepara il materiale in anticipo; durante una stanza non si aspetta mai una risposta dell'AI.
2. **La run è deterministica dato il seed.** Mappa, stanze, tempi nascosti e drop derivano da un seed mostrato a schermo.
3. **Niente ansia da countdown.** Il tempo limite è nascosto; i premi reali non hanno durata fissa.
4. **Nessuna regola premia la velocità pura.** Si viene puniti per la lentezza eccessiva, non premiati per aver corso.
5. **L'azzardo non tocca mai lo score.** Si rischiano solo risorse interne alla run.
6. **Contenuti nei dati, non nel codice.** Item, eventi, mendicanti e stanze speciali sono file dati: aggiungerne non richiede di ricompilare.

---

## 2. Valute e risorse

| Risorsa | Dove si ottiene | Dove si usa | Persistenza |
|---|---|---|---|
| **Score** | Stanze nemico e boss (minuti di studio) | Supermarket, fuori dalla run | Incassato solo a run finita |
| **Coins** | Stanze, eventi, azzardo | Shop interno, mendicanti, azzardo | Solo dentro la run |
| **Token** | Uno ogni 20 minuti di studio effettivo, uno per boss, uno per stanza hardcore, supermarket | Break room, patti col diavolo | Persistente |
| **Megatoken** | Forzieri, drop molto raro | Break da 30 minuti in qualsiasi momento | Persistente |
| **Batterie** | Ricompense, shop interno | Ricaricano l'item attivo | Solo dentro la run |
| **Cuori** | Inizio run, pickup, cure | Si perdono con ritardi ed errori | Solo dentro la run |
| **Chiavi, bombe** | Pickup | Eventi tra le stanze | Solo dentro la run |

**Valori fissi: 1 token = 10 minuti di break, 1 megatoken = 30 minuti.** Sono gli unici valori che l'inflazione non tocca.

---

## 3. World

Un world è un corso/esame. Lo costruisce il Demiurgo (§14) una volta, a partire dal materiale fornito. Per poco materiale o un solo capitolo c'è la partita rapida (§4.7), che non crea un world.

### 3.1 Materiale in ingresso

- Materiale di studio (libri, dispense, slide)
- Programma del corso
- Eserciziari
- Prove d'esame passate
- Dati dell'esame: data, CFU, voto obiettivo, tipo di prova

Il materiale si dà **tutto insieme**, digitale o di carta, e il Demiurgo lo organizza da sé (§3.9).

### 3.2 Cosa produce l'AI

- **Mappa delle pagine**: per ogni pagina, argomento, difficoltà e minuti stimati.
- **Grafo dei prerequisiti**: quali argomenti servono per affrontarne altri.
- **Indice degli esercizi**: per ogni esercizio, fonte, argomenti richiesti, difficoltà, minuti stimati.
- **Indice delle prove d'esame**: ogni prova scomposta in quesiti, ciascuno con gli argomenti richiesti.
- **Eventi a tema** (facoltativo): scene per gli intermezzi, ambientate nella materia.

Schema indicativo di `world.json`:

```json
{
  "name": "Analisi 2",
  "exam": { "date": "2027-01-20", "cfu": 9, "target_grade": 27, "type": "scritto+orale" },
  "topics": [
    { "id": "t3", "title": "Integrali doppi", "requires": ["t1", "t2"] }
  ],
  "pages": [
    { "source": "dispense.pdf", "page": 41, "topic": "t3", "difficulty": 4, "est_minutes": 6.5 }
  ],
  "exercises": [
    { "id": "e17", "source": "eserciziario.pdf", "page": 12, "requires": ["t3"], "difficulty": 3, "est_minutes": 12 }
  ],
  "exams": [
    { "id": "x2", "source": "esame_2025_06.pdf",
      "questions": [ { "id": "x2q1", "requires": ["t1", "t3"], "est_minutes": 20 } ] }
  ]
}
```

### 3.3 Obiettivi page-wise

Gli obiettivi di teoria sono del tipo **"arriva a pagina X"**, non "fai N pagine". La teoria è lineare: una stanza di teoria riparte sempre dalla prima pagina non ancora completata.

### 3.4 Rispetto dello scope

- Un argomento è **sbloccato** (studiato) quando almeno l'**80%** delle sue pagine di teoria è completato e i suoi prerequisiti sono sbloccati: a volte il Demiurgo assegna a un argomento una pagina sparsa molto più avanti, e quella non deve bloccare gli esercizi.
- **Esercizi che mancano**: se un argomento appena studiato non ha nessun esercizio che si possa fare adesso (quelli del materiale richiedono argomenti che vengono dopo), a fine stanza il Demiurgo ne scrive da solo, una volta per argomento, usando solo argomenti già studiati (AGGIUNTO). Appena pronti il world si ricarica, anche a run aperta, ed escono nelle stanze successive.
- Un esercizio o un quesito d'esame può uscire solo se **tutti** i suoi argomenti richiesti sono sbloccati. Al capitolo 3 non compaiono esercizi del capitolo 8.
- I boss sono prove d'esame **adattate allo scope**: contengono solo quesiti sugli argomenti sbloccati.

### 3.5 Materiale generato

Se il materiale fornito non basta per lo scope attuale, l'AI ne produce di nuovo o adatta quello esistente, mantenendo stile e filo logico delle fonti. Ordine di preferenza:

1. Esercizio preso direttamente dalle fonti
2. Ibrido (esercizio delle fonti adattato allo scope)
3. Generato ex novo

Regole:

- Il materiale generato è **etichettato** come tale nel PDF.
- Viene prodotto **a lotti tra una run e l'altra**, mai durante una stanza.
- Ogni esercizio ha un tasto **"esercizio sbagliato"** che lo scarta dal pool e non penalizza.
- Il materiale generato **non conta** per il platino né per il Dead God.
- **Come si genera oggi**: dal dettaglio del world, *Colma le lacune*. Il Demiurgo riprende le lacune trovate in verifica (al massimo 6 per lotto, saltando quelle già colmate due volte), legge schede ed esami per lo stile e scrive fino a 8 esercizi con soluzioni. L'app scrive testi e soluzioni come blocchi LaTeX in `generated/lotto_N.tex` e `lotto_N_soluzioni.tex`, senza compilarli, e aggiunge gli esercizi al world come esercizi trascritti (una parte aperta ciascuno, che si autocorregge sulla soluzione), etichettati AGGIUNTO e collegati ad argomenti e capacità. Da lì entrano nelle stanze di esercizi come gli altri e si leggono con le formule dell'app. In una stanza che si gioca sul PDF composto (quando contiene un esercizio non trascritto) un esercizio aggiunto non ha pagine e resta solo nell'elenco.

### 3.6 Stime che si correggono

I minuti stimati per pagina li dà il Demiurgo, pagina per pagina, leggendola: tengono già conto di quanto è densa (tipicamente 3-12 minuti). Sono un punto di partenza: l'app li corregge con i tempi reali.

- **Velocità di lettura**: ogni stanza di teoria finita registra il rapporto *minuti reali ÷ minuti stimati* e gli argomenti delle sue pagine (le ultime 30 stanze). La velocità generale è la media geometrica di questi rapporti, con le stanze più recenti che pesano di più (ognuna il 75% della successiva) e quelle brevissime meno: si adatta in una o due stanze.
- **Fattore dell'argomento**: quanto si è andati più piano (o più veloci) della velocità generale sulle pagine di un argomento. Così due pagine dense possono valere il doppio di quattro scorrevoli. È prudente finché le stanze sull'argomento sono poche (pesa come un'altra stanza alla velocità generale).
- **Esercizi**: una velocità a parte (minuti reali ÷ stimati, media mobile), e una per l'autocorrezione.
- **Nel dettaglio** del world ogni argomento mostra, accanto al titolo, i suoi tempi alla velocità attuale: minuti a pagina e minuti a esercizio (es. `9'/pag 16'/es`).
- **Tempo nascosto**: la stima corretta per un fattore casuale tra 0,95 e 1,40 (in media il 17% in più), così il tempo si batte in circa 3 stanze su 4; a secondi interi. Le prime 3 stanze di ogni world sono di calibrazione, con 1,4 volte la stima.

### 3.7 Platino e Dead God

Un world (o una partita rapida) ha due traguardi distinti, come in Isaac, con **due barre separate**:

- **Platino**: ciò che il Demiurgo (o l'Enigmista) ritiene necessario per avere una buona conoscenza e copertura del materiale: **tutta la teoria** e il **set essenziale** di esercizi e quesiti, che sceglie in verifica (ogni capacità allenata da 1-2 elementi, difficoltà variata, quesiti d'esame rappresentativi; di solito il 20-35%). Finiti questi si sblocca il boss finale, e batterlo dà il platino.
- **Dead God**: **ogni singola cosa in scope**: tutta la teoria, tutti gli esercizi e tutti i quesiti d'esame, risolti giusti, il **diamante** nella valutazione di ogni argomento e il boss finale. In futuro conteranno anche le altre collezioni (item scoperti, secret room).

Il materiale fuori scope non conta mai: viene escluso alla costruzione (§14.1). Il materiale AGGIUNTO dall'AI non conta per nessuna delle due barre.

Il dettaglio dice anche, in un riquadro suo (**Tempo al platino**, sopra il pannello del Demiurgo), **quanto manca al platino**, in una barra sola con un colore per parte (teoria, esercizi con la loro autocorrezione, prova finale); quanti piani di run mancano, circa (un piano sono ~170 minuti di stanze più l'autocorrezione); quanto studiare al giorno, in ore e in piani, per arrivarci prima dell'esame (o, senza data, quanti piani al giorno si fanno al ritmo di adesso); e quando ci si arriva al ritmo di adesso (minuti studiati su quel world negli ultimi 7 giorni, o da quando lo si è iniziato), confrontato con la data d'esame. Non usa le stime grezze del Demiurgo ma la velocità misurata: la teoria che resta, alla velocità di lettura dell'argomento (§3.6); per gli argomenti segnati come già studiati, la valutazione delle conoscenze (10 minuti) invece della lettura; il set essenziale non ancora giusto (nei world senza set, l'esercizio più breve per ogni capacità da allenare) alla velocità sugli esercizi, più la sua autocorrezione (il tempo largo concesso per quell'esercizio per la velocità di correzione), il tutto moltiplicato per i tentativi attesi (1 diviso la padronanza delle sue capacità già provate, tra 0,35 e 1); la durata della prova del boss finale, se è già scritta. Finché le stanze di calibrazione non sono fatte lo dice: la stima è ancora grezza. L'autocorrezione conta sia nella stima sia nel ritmo (il cronometro totale invece conta solo il tempo nelle stanze).

Il dettaglio mostra anche il progresso **per argomento** e le **capacità** allenate (una capacità è allenata quando si risolve giusto un esercizio che la allena; se nessun esercizio la allena, basta averne studiato la teoria). Nei world costruiti prima del set essenziale, il boss si sblocca con tutte le lezioni e ogni capacità allenata.

Per la teoria del platino contano le pagine lette nelle stanze e gli argomenti **superati** nella valutazione delle conoscenze (§3.8); quelli solo segnati come già studiati no.

### 3.8 Il modello delle conoscenze

Il Demiurgo sa, argomento per argomento e capacità per capacità, cosa lo studente sa, quanto bene e da quando, e adatta di conseguenza tutto quello che viene dopo.

- **Argomenti**: ogni pagina di teoria appartiene a un argomento; ogni esercizio richiede degli argomenti e allena delle capacità. Un esercizio si sblocca quando i suoi argomenti sono studiati.
- **Stato di un argomento**:
  - *studiato* nelle stanze di teoria;
  - *già studiato* (dichiarato dallo studente, dal dettaglio del world, anche "questo e i precedenti"): sblocca subito gli esercizi e le sue pagine escono dalle stanze di teoria, ma non vale per il platino; la barra è tratteggiata;
  - *verificato* con la **valutazione delle conoscenze**: vale anche per il platino;
  - *da ripassare*: la rete di sicurezza (sotto).
- **Valuta conoscenze** (prima *test d'ingresso*): si fa in qualsiasi momento da un argomento del dettaglio, anche già studiato o superato. Il Demiurgo prepara 5-7 domande brevi, vero/falso e aperte, sulle capacità che contano, scritte in LaTeX e disegnate dall'app con le sue formule (vedi *Formule*); ogni valutazione nuova ha domande diverse dalle precedenti (quelle fatte vanno in `tests/fatte/`). I vero/falso si correggono da soli, le aperte lo studente le valuta sulla soluzione. Esito: dal **60%** è superata e l'argomento conta come studiato, anche per il platino, con una **stella**; con **tutto giusto** un **diamante**. L'icona migliore resta anche se una valutazione successiva va male. Sotto il 60%: su un argomento già studiato (letto o superato) la prossima stanza di teoria è un ripasso; su uno solo dichiarato, dal 40% un ripasso veloce, sotto il segno si toglie. **Azzera valutazione** toglie segno, icona e ripasso, e fa ripartire da capo la padronanza delle sue capacità (il pallino colorato accanto all'argomento, che viene da esercizi e valutazioni), con una conferma (due se c'è un'icona). Il tempo della valutazione conta come studio (score e cronometro totale). Le risposte aggiornano la padronanza delle capacità.
- **Storico** (dal dettaglio del world, tasto STORICO): tre schede. *Valutazioni*, per argomento, anche quelle preparate e non ancora fatte (di queste si vedono le domande, non le soluzioni); di quelle fatte domande, soluzioni, punteggio e tempo, e le risposte date (registrate da quando c'è lo storico; per le precedenti punteggio e tempo vengono dal registro). *Esercizi* (le stanze di esercizi) ed *Esami*, divisi in BOSS (fine piano), ENIGMISTA (fine run e partita rapida) e DEMIURGO (la sfida; boss di fine piano e prove finali, più la prova finale già scritta e non ancora fatta): ogni stanza si registra quando si chiude l'autocorrezione, in `<world>/history/stanze/` o `history/esami/`, con esercizi, esiti, risposte date (vero/falso, autovalutazioni, appunti), tempi; per la prova finale voto, obiettivo, chi l'ha corretta, commenti per esercizio e una copia dei PDF. Ogni scheda si rivede sui fogli, come nella stanza, e si può eliminare (con conferma): toglie la scheda, mentre progressi e tempo studiato restano. Eliminare la prova finale pronta fa scrivere una prova nuova alla prossima evocazione. Nella scheda *Esercizi* due viste: *Stanze* (le stanze fatte) e *Libreria*: tutti gli esercizi del world raggruppati per fonte, ogni fonte una voce che si apre e si chiude con quanti esercizi ha e quanti sono giusti (schede per docente e numero, poi esoneri ed esami dal più recente); ogni esercizio con l'ultima risposta data o "non incontrato". Cliccare il nome di un esercizio in una stanza o in un esame lo apre nella libreria, con la sua fonte aperta. Le fonti hanno un nome breve sempre con lo stesso schema, senza la materia: `Esonero 1 - 15/11/2016 - Lanzara, Vernole`, `Esame - 24/06/2020 - De Marchis, Lanzara, Terracina`, `Scheda 4 - Montefusco`; docente e data solo se il documento li indica, l'anno accademico solo se due nomi coinciderebbero. Lo scrive il Demiurgo nell'inventario (`label`, in `world.json` nella libreria); per i world di prima si ricava dal percorso. Sotto ogni esercizio, ovunque (stanze, storico, libreria), c'è in piccolo la sua fonte, per ritrovarlo a mano.
- **Padronanza** di ogni capacità: media mobile degli esiti di esercizi e test (parte da 0,5, quindi "non si sa"). **Storico** di ogni esercizio: tentativi, giusti di fila, ultima volta.
- **Scelta degli esercizi** per una stanza, in ordine di priorità:
  - *ripasso a intervalli*: uno sbagliato torna dopo un giorno (e prima dei nuovi), uno giusto dopo 3, 7, 21, 60 giorni;
  - *peso d'esame*: quanto le sue capacità escono nelle prove del professore;
  - *debolezza*: prima le capacità dove si va peggio;
  - *difficoltà adatta*: dopo un argomento appena studiato esercizi più semplici, poi più difficili man mano che la padronanza cresce;
  - lo *stile d'esame* (quesiti d'esame ed esercizi AGGIUNTI) pesa un po' di più.
- **Rete di sicurezza**: se gli esercizi di un argomento già studiato (o dichiarato) vanno male (almeno 3 tentativi, padronanza sotto 0,4), l'argomento diventa *da ripassare* e lo studente viene avvisato. La prossima stanza di teoria è un **RIPASSO** più corto, sulle pagine delle capacità deboli; finito il ripasso le capacità dell'argomento ripartono da capo.
- **Lacune automatiche**: se una capacità che esce all'esame resta debole e non ha più esercizi nuovi, il Demiurgo ne scrive di nuovi in stile esame, da solo (al più una volta al giorno), e lo dice con un avviso.

### 3.9 Materiale di carta

Lo scopo è avvicinarsi il più possibile a quello che il Demiurgo sa fare con il materiale digitale.

- **Cosa fotografare**: l'indice del libro; tutte le pagine di esercizi, e delle soluzioni se ci sono; formulari e riepiloghi di fine capitolo se ci sono. Il resto (PDF, appunti, prove d'esame) si dà come sempre, tutto insieme. Niente foto di "pagine campione": la densità di una pagina non segue nessuna regola.
- **Foto**: il form accetta jpg, png e heic (convertite con sips su macOS), anche trascinate. Il Demiurgo le guarda tutte e le classifica (indice, esercizi, soluzioni, formulario, riepilogo, teoria, esame, appunti), riconosce il libro da cui vengono e il numero di pagina stampato; poi l'app le raggruppa per libro e tipo, in ordine di pagina, e ne fa un PDF per gruppo (con TeX Live, raddrizzando le foto con l'orientamento EXIF). Da lì in avanti sono materiale come gli altri.
- **Teoria sul libro**: dalle foto dell'indice il Demiurgo ricava la mappa delle pagine stampate (argomento, difficoltà, capacità, minuti stimati dall'argomento della sezione). Le stanze di teoria dicono "Leggi sul libro fino a pagina N", con i numeri stampati; il resto (cronometro, tempo nascosto, CLEARED) non cambia. I primi tempi vengono dal numero di pagine e dalla difficoltà dell'argomento, poi la calibrazione li adatta.
- **Esercizi dalle foto**: si trascrivono come quelli dei PDF; dove mancano le soluzioni (e la loro spiegazione) le scrive il Demiurgo. Riepiloghi e formulari vanno in libreria, da consultare.
- **Esercizi per l'esame, non per il libro**: in verifica il Demiurgo segnala come lacuna anche lo *stile* (capacità d'esame allenate solo da esercizi da libro molto diversi da come le chiede il professore); gli esercizi AGGIUNTI fondono quelli del libro con le prove d'esame.
- Il modello delle conoscenze (§3.8) vale uguale: lo stato degli argomenti viene dall'indice, la padronanza dagli esercizi e dai test.

---

## 4. Run

Una run è una sessione di studio su un world. È casuale, come una partita di Isaac: non si sa in anticipo a che pagina si arriverà o quanti esercizi si faranno.

### 4.1 Struttura

- La run è fatta di **piani**. Ogni piano è una mappa a nodi che termina con un **boss**.
- Il **numero di piani lo sceglie il giocatore** all'inizio della run (1-4, con la stima delle ore di studio). Il victory lap tiene lo stesso numero.
- Dopo l'ultimo boss la run è **finita** e lo score viene incassato.

### 4.2 Seed

Ogni run ha un seed, mostrato a schermo, da cui derivano mappa, tipi di stanza, fattori casuali dei tempi nascosti e drop. Il contenuto (quali pagine, quali esercizi) dipende anche dal progresso nel world, quindi lo stesso seed non riproduce le stesse pagine.

### 4.3 Mappa

Mappa procedurale a nodi con bivi, nello stile di *Slay the Spire* / *Mewgenics*: si vede il percorso, si sceglie dove andare.

| Nodo | Visibile sulla mappa | Contenuto |
|---|---|---|
| **Nemico** | Sì, ma **non** dice se è teoria o esercizi | Stanza di studio (§5) |
| **Boss** | Sì | Prova d'esame adattata (§5.4) |
| **Break room** | Sì | Unico posto dove spendere token (§8) |
| **Shop** | Sì | Item, pickup, batterie, token, score e contenitori in cambio di coins (§9.5) |
| **Tesoro** | Sì | Scelta di un item |
| **Evento** | Sì | Scena con scelte (§11) |
| **Azzardo** | Sì | Giochi d'azzardo e mendicanti (§11) |
| **Diavolo** | Sì | Patti (§10.4) |
| **Angel room** | No: appare dopo il boss se non si sono presi danni | §10.3 |
| **Secret room** | No: si apre da certi eventi | Ricompensa extra |

Ogni piano è fatto di **strade separate**: 10 strati da sinistra a destra. Si parte da **una sola stanza** (di calibrazione: due partenze uguali non sarebbero una scelta), che si apre in 2 o 3 strade; le strade non si toccano più fino alla break room finale, dove si riuniscono prima del boss. Niente scorciatoie da una strada all'altra: chi sceglie la strada facile non può raggiungere i premi di quella difficile. Dentro una strada ci può essere un **rombo**: un bivio che si richiude dopo 2-3 nodi.

- **Ogni strada costa e vale qualcosa.** Costo: lo studio (stanza 1, stanza grande 2). Valore: tesoro 2, shop, diavolo e sala giochi 1,5, evento e break room 1, stanza grande 3 (è un'élite, §5.6), stanza normale 0,5.
- **A ogni bivio** (la prima stanza tra le strade, l'inizio di un rombo), tra le alternative fino a dove si riuniscono: se chiedono lo stesso studio valgono uguale (scarto al più 0,5) e non sono la stessa cosa; se una chiede più studio dà almeno 0,75 di valore in più per ogni stanza in più. Nessuna strada è migliore dell'altra sotto ogni aspetto.
- **Su ogni percorso**: 5 o 6 stanze nemico, al più l'equivalente di 8 stanze normali (le grandi contano doppio), una break room almeno ogni 3 stanze (le grandi contano doppio), un solo shop; niente due pause, due tesori o due sale giochi di fila. L'ultimo nodo di ogni strada, prima della break room comune, non è una stanza: è il suo premio (tesoro, shop, evento, sala giochi, diavolo). In ogni piano c'è almeno uno shop.
- **I piani crescono.** Il primo è il più semplice: 2 strade, nessun rombo, al più un tesoro di solito, niente diavolo, poche élite e poco hardcore. Poi 2-3 strade e un rombo, e dal quarto piano 3 strade e 2 rombi; tesori, sale giochi, diavoli, élite e hardcore (dal 7% al 18% delle stanze, dal 12% al 30% dei boss) aumentano di piano in piano. Nella partita rapida il conto continua sui piani aggiunti.
- I tipi si sistemano con una ricerca locale (dal seed) che toglie le violazioni delle regole; la funzione `map_penalty` le misura e i test controllano che sia zero.

- Il tipo di una stanza nemico è estratto alla generazione e si scopre entrando, a meno di avere la Mappa: con teoria ed esercizi disponibili, metà teoria, un quarto esercizi a tempo, un quarto esercizi a vite. Il boss è a tempo o a vite alla pari.
- **Hardcore** non è un tipo di stanza ma un modificatore casuale, estratto alla generazione: circa il 12% delle stanze nemico e il 20% dei boss. La stanza diventa più difficile (§5.7) e paga di più. Si scopre entrando; sulla mappa lo rivelano la Mappa o certi eventi (la planimetria del piano).
- **Icone della mappa**: stanza nemico = teschio (più grande se è una stanza grande), boss = mega teschio con le corna, shop = $, evento = ?, break room = falò, diavolo = diavolo che sorride, tesoro = scrigno, sala giochi = dado. Una stanza hardcore rivelata ha una corona di spuntoni intorno al cerchio, con lo stesso simbolo dentro; se il tipo è rivelato, sotto il nodo c'è scritto "teoria", "a tempo" o "a vite", e il teschio ha negli occhi due libri (teoria), due orologi (a tempo) o due cuori (a vite).

### 4.4 Fine run, victory lap, abbandono

- **Run finita**: lo score della run viene incassato.
- **Victory lap**: a run finita si può iniziare subito una nuova run **tenendo oggetti e coins**. I premi della run precedente sono già incassati. Ogni lap alza la difficoltà (obiettivi più grandi, margine di tempo più stretto), per bilanciare gli oggetti accumulati.
- **Abbandono**: se si molla a metà **si perde tutto** lo score della run, compresa la parte bloccata (§7.3), e i token guadagnati in quella run e non ancora spesi.
- **Uscita prima di cominciare**: finché la run è all'ingresso del primo piano (nessun nodo scelto, nessuna stanza) al posto di *Abbandona* c'è *Esci dalla run*: la run si chiude come se non fosse partita, senza contare come persa e senza toccare score e statistiche (il registro annota `run_left_unstarted`). Non vale per i victory lap, che portano oggetti e coins della run prima, né per la prova finale.

### 4.5 Uscita di emergenza

- Pausa gratuita che congela tutti i timer, per un massimo di **5 minuti**. Se non si torna entro 5 minuti, la run è persa.
- Al più **3 uscite di emergenza di fila** senza una stanza completata in mezzo. Il tasto dice quante ne **restano** (3/3 all'inizio, come l'uscita pasto); a 0/3 si spegne (opaco, non cliccabile). Una stanza completata le ricarica tutte.
- **Chiudere l'app, un crash, un blackout o il computer in stop contano come un'uscita di emergenza**, cominciata quando l'app ha dato l'ultimo segno di vita (lo salva ogni 5 secondi, e alla chiusura): al ritorno la serie sale, i tempi sono rimasti fermi da quel momento e si trova la schermata dell'emergenza, con un avviso. Più di 5 minuti di assenza fanno perdere la run, come un'emergenza non chiusa in tempo; con la serie già a 3, chiudere l'app fa perdere la run. Un'assenza di pochi secondi (riavvio veloce) non conta. Durante un break l'assenza non conta: il tempo del break scorre comunque.
- **Al ritorno tutto riprende com'era**: la run (salvata con timestamp a ogni evento e ogni 5 secondi) e anche quello che si stava facendo nella stanza, salvato a parte in `save/room_ui.json`: la pagina del PDF, l'esercizio aperto, le risposte vero/falso, gli appunti, l'autocorrezione già segnata.

### 4.6 Tempo tra le stanze

Tra una stanza e l'altra c'è un timer di **5 minuti** per decidere che percorso prendere. Oltre, i reward accumulati nella run iniziano a calare:

| Tempo fuori dalle stanze | Reward accumulati |
|---|---|
| 0 – 5 min | 100% |
| 5 – 10 min | Calano progressivamente |
| 10 min | Ridotti a **un quarto** |
| 15 min | **Run persa** |

- Il timer parte quando si esce da una stanza di studio e si ferma all'**Enter room** successivo o all'inizio di un break.
- La riduzione colpisce lo score non ancora incassato, compresa la parte bloccata, ed è permanente: tornare non la annulla.
- La stessa curva vale per il **break sforato** (§8.3).

### 4.7 Partita rapida

Per quando il materiale è poco, o si vuole fare un solo capitolo di una materia senza creare un world apposta.

- Si carica il materiale; il Demiurgo lo elabora come per un world, ma senza dati d'esame e senza world permanente.
- È **un'unica grande run** che finisce quando tutto il materiale caricato è platinato. Il numero di piani non è casuale: si va avanti finché c'è materiale.
- **Checkpoint a fine piano**: lo score del piano viene incassato, i token passano al profilo e si può salvare e uscire. Alla ripresa si parte dal piano successivo, con oggetti e cuori del checkpoint.
- Dentro un piano valgono tutte le regole normali. Abbandonare a metà piano fa perdere solo lo score non ancora incassato di quel piano; si riparte dall'ultimo checkpoint.
- Senza data d'esame l'inflazione usa parametri neutri.
- Il boss finale è **l'Enigmista**, una prova costruita allo stesso modo sullo scope caricato (4 esercizi, 90 minuti): il Demiurgo appare solo nei world. Si sblocca quando tutto il materiale caricato è fatto; batterlo vale il platino della partita rapida.
- **L'Enigmista sa di essere l'Enigmista**: ogni suo prompt comincia con chi è e in cosa differisce dal Demiurgo (`data/demiurge/identity_enigmista.md`; quello del Demiurgo è `identity_demiurge.md`). Lavora su un materiale ristretto, che di solito è una parte di un corso: non lo giudica rispetto al corso intero, e ciò che non tratta non è una lacuna. Non c'è un esame (l'app non chiede data, tipo, voto obiettivo o CFU, e non sono dati mancanti): riepilogo, set essenziale, lacune, valutazione delle conoscenze, esercizi aggiunti e correzione della prova finale mirano a padroneggiare il materiale, non a preparare un esame. Eventuali prove d'esame tra i file servono solo a capire come si usa quella teoria.
- **Sola teoria**: se il materiale non ha esercizi né quesiti in scope, l'Enigmista **plasma** lui esercizi e domande di comprensione, su misura per le pagine (§14.1, passo 6). Sono il materiale della partita: contano per il platino e per il Dead God, entrano nel set essenziale e nell'app hanno l'etichetta ENIGMISTA. Ogni esercizio si sblocca dopo la lettura dei suoi argomenti.

---

## 5. Stanze di studio

Ogni stanza inizia con **Enter room** e finisce con **Cleared room**. Al clear partono animazione e suono di traguardo.

### 5.1 Teoria (a tempo)

- Obiettivo: "arriva a pagina X".
- Timer nascosto (§6).
- Score: minuti reali trascorsi nella stanza.

### 5.2 Esercizi a tempo

- Gli esercizi si fanno **dentro l'app**, sulla loro trascrizione (§14.1): testo comune e parti, una alla volta. Le parti vero/falso hanno i tasti **Vero** e **Falso**; le domande aperte si svolgono sul quaderno, e nell'app c'è solo uno spazio per un appunto. Se l'esercizio ha un grafico, **Genera grafico** apre una finestra con il ritaglio dell'originale accanto al disegno rifatto in TikZ dall'AI.
- **Conferma risposte** ferma il tempo e apre la correzione: i vero/falso si correggono da soli e mostrano la spiegazione; per le aperte compaiono soluzione e spiegazione, e lo studente si autocorregge. Un esercizio è giusto se tutte le sue parti lo sono.
- Se gli esercizi di una stanza non sono trascritti (world vecchi), l'app compone un PDF con le loro pagine originali e le soluzioni, come prima.
- Si scelgono solo esercizi sbloccati (tutti gli argomenti richiesti già studiati), prima quelli mai provati, poi quelli sbagliati. La stanza si riempie con i minuti che ci mette lo studente (stima per la velocità sugli esercizi), come quella di teoria: chi è più lento fa meno esercizi, non una stanza più lunga.
- Timer nascosto e perdita di cuori per i ritardi, come nella teoria.
- A fine stanza si aprono le soluzioni (un secondo PDF composto) e si segna **giusto/sbagliato** per ogni esercizio (autocorrezione).
- L'autocorrezione serve a **capire** le soluzioni, non a correre (il tempo che ci si mette davvero, rispetto a quello concesso, è la **velocità di correzione** del world, che parte da 0,5 e si aggiorna a ogni stanza come le altre velocità): ha un tempo largo, mostrato senza conto alla rovescia ("ancora ~20 min"). Cinque minuti per orientarsi più, per ogni esercizio, almeno 5 minuti per ogni domanda da correggere: 5 per ogni vero/falso e 8 per ogni domanda aperta, o 12 minuti se si correggono le pagine originali. Non costa cuori: oltre quel tempo lo score della stanza cala piano, al massimo di un quarto (raggiunto al triplo del tempo). Il boss finale non ha questo limite.
- Score: minuti reali. **Bonus**: metà dei minuti, in proporzione alle risposte giuste.

### 5.3 Esercizi a vite

- **Nessun timer.**
- Ogni errore costa cuori (mezzo cuore per errore, un cuore intero se la stanza è hardcore).
- Score: tempo trascorso ÷ numero di quesiti, incassato **per ogni quesito giusto**.
- **Tetto**: oltre 1,5 × il tempo stimato per quegli esercizi, i minuti non contano più.
- **Grande bonus** se si completa senza perdere cuori.

### 5.4 Boss

- Prova d'esame adattata allo scope attuale, in PDF.
- Può essere **a tempo** (regole §5.2) o **a vite** (regole §5.3), alla pari; e a volte hardcore (§5.7).
- Dà più token (3 o più) e ricompense maggiori.
- Se non si prendono danni nella stanza del boss, appare l'**angel room**.

### 5.5 Boss finale: il Demiurgo

Il boss finale dell'intero world è **il Demiurgo di quella materia** (es. *il Demiurgo dell'Analisi Vettoriale*): l'AI orchestratrice che ha costruito il world (§14) si presenta in persona. Batterlo significa essere più bravi dell'AI in quella materia.

- **Non si incontra nelle run**: è una **simulazione d'esame** a parte, con la consegna effettiva dell'elaborato, che si lancia dal dettaglio del world con il tasto **SFIDA IL DEMIURGO** (con la sua icona: l'occhio dell'architetto in un triangolo d'oro). Nelle run, alla fine dell'ultimo piano (nelle run da due piani in su) c'è invece **l'Enigmista** (icona: un giullare mascherato con il punto di domanda): anche lui una simulazione d'esame, ma solo sulle cose fatte (i quesiti si scelgono come per i boss e le stanze di esercizi, tra quelli sbloccati) e dentro l'app, senza consegna dell'elaborato. È sempre a tempo: il tempo della consegna si vede dall'inizio (a 5 minuti, come un esame), si può consegnare prima, e allo scadere suona la sveglia e non si risponde più; poi l'autocorrezione classica, che dà un **voto in trentesimi**: 30 punti divisi tra i quesiti in proporzione al tempo stimato, e di ogni quesito vale la parte azzeccata (le sue parti). Il voto si vede mentre si corregge, nel riepilogo (PROMOSSO, BOCCIATO, 30 E LODE; solo il voto, senza i giusti) e nello storico. **Bocciati** (sotto il 18) niente premi: né token, né coins, né drop, né bonus; restano i minuti di studio, che vanno ai token successivi. **Promossi**, i premi salgono con il voto: i token del boss da 1 (18) a 3 (30), coins e probabilità di sacchi, casse, forzieri e megatoken da metà (18) a una volta e mezzo (30), il bonus di score dal 25% al 100% dei minuti; con 30 la cassa è assicurata. Né lui né il Demiurgo portano la scritta "a tempo" o "a vite". Nelle run da un piano il boss è quello di fine piano. Nella partita rapida la sfida a parte è all'Enigmista.

- È **l'ultimo passo per il platino**: senza batterlo il world non arriva al 100%.
- È la prova d'esame più difficile che il Demiurgo sa costruire, sull'intero programma, con quesiti originali, ibridi e generati.
- La sfida si sblocca all'**80% del platino** (la barra del dettaglio; `kDemiurgeUnlock`): prima il tasto c'è, spento, con la percentuale che manca. Nella partita rapida l'Enigmista si sblocca finendo teoria e set essenziale.
- **Evocazione**: il primo SFIDA IL DEMIURGO fa scrivere al Demiurgo la sua prova in LaTeX (5 esercizi, 30 punti, 150 minuti) con le soluzioni complete, ispirandosi alle prove originali della libreria. L'app la compila con TeX Live; se non compila, il Demiurgo corregge il proprio LaTeX leggendo il log (fino a due volte). La prova resta in `worlds/<nome>/boss/`; quando è pronta, SFIDA IL DEMIURGO comincia la simulazione.
- **Sfida**: una simulazione d'esame di una sola stanza, **non una run**: niente cuori, coins, chiavi, bombe o oggetti (la barra in alto mostra solo score, token, megatoken e i cronometri). Si vince con il voto minimo: score doppio sui minuti della prova, 5 token e il megatoken; altrimenti restano i minuti di studio.
  - **Tempo**: la stanza della prova mostra grande il tempo che resta (con una barra e la durata), gli esercizi con i loro punti e accanto la prova: il PDF scritto dal Demiurgo, o, se non è ancora stata evocata, i testi degli esercizi su fogli, senza tasti per rispondere. Si può consegnare prima (CONSEGNA ORA); allo scadere suona la sveglia e la prova si consegna da sola, come all'esame (penne giù). La prova del Demiurgo si legge nel PDF o nell'interfaccia dell'app (tasto APP | PDF sopra la prova, anche nella consegna per prova e soluzioni: nell'app il suo LaTeX su un foglio); anche la prova finta del debug ha il suo PDF, compilato con i soli quesiti usati (`boss/prova_finta/`), e nella consegna compaiono solo i suoi quesiti, non le pagine intere delle fonti; anche a chi corregge l'elaborato (Claude) arrivano solo quelli: testo con i punti e soluzioni trascritte, in `boss/prova_finta/` (`STUDIFY_EXAM_TEX=<cartella>` nel test di consegna li scrive dove si vuole). Dall'autocorrezione da sé (CORREGGO DA SOLO) si torna alla consegna con *< CONSEGNA*. La finestra per scegliere i file (l'elaborato, il materiale dei world) su macOS è il pannello di sistema, modale: si apre subito sopra l'app, sullo stesso desktop, e finché è aperto l'app non risponde. Altrove si apre in sottofondo (a schermo intero lo schermo intero si toglie finché è aperta) e si chiude da sola uscendo dalla consegna o dall'app. Chiudendo l'app, i lavori in sottofondo (Claude, pdflatex) si fermano subito: l'app non li aspetta. Nel cartellino in alto accanto al nome ci sono i simboli: il Demiurgo in oro che scintilla, l'Enigmista in verde (verde anche il suo nodo sulla mappa e il tasto della sfida nella partita rapida; SFIDA IL DEMIURGO è d'oro). Nell'autocorrezione valgono le singole parti: nell'app ogni quesito vale per le parti azzeccate, sul PDF si danno i punti di ogni quesito a mezzi punti (− 3,5/6 +); il voto si vede man mano. Lo stesso per l'Enigmista, e per il bonus degli altri boss e delle stanze di esercizi, che conta anche le parti azzeccate degli esercizi non giusti del tutto.
  - **Consegna**: lo studente svolge la prova sul quaderno, poi fotografa o scansiona i fogli e li carica (foto o PDF, anche trascinandoli). Il Demiurgo (o l'Enigmista) **corregge l'elaborato** come un docente severo ma giusto, con le sue soluzioni: punti per esercizio (anche mezzi), un commento per ognuno e un giudizio finale. Se l'elaborato non c'entra (per esempio sono le soluzioni stesse) vale 0. Il voto in trentesimi è la somma dei punti. Si può ricaricare l'elaborato se una foto era illeggibile. Gli elaborati restano in `boss/consegne/`.
  - Senza Claude Code ci si può correggere da soli, esercizio per esercizio, come nelle altre stanze.
- **Vittoria**: voto almeno pari al voto obiettivo del world (18 se non indicato). In ogni caso i minuti di studio restano. Alla fine non compare *run completata* ma **HAI VINTO!** o **HAI PERSO!**, con due suoni diversi (un jingle allegro e un trombone triste) e i coriandoli solo se si vince. Lo stesso per l'Enigmista: promossi il suono allegro, bocciati quello triste.
- Vincerlo dà il **platino**, minuti raddoppiati, 5 token e il megatoken. Si può riaffrontare.

Nella partita rapida il boss finale è **l'Enigmista** (§4.7).

### 5.6 Taglia

Le stanze nemico possono essere **normali** o **grandi** (obiettivo circa doppio, quindi più token: i token vengono dai minuti di studio). La stanza grande è un'**élite**: superarla dà anche un token e una **cassa** in più, e sulla mappa lo dice. Così la strada che la contiene vale la fatica (§4.3).

### 5.7 Hardcore

Un modificatore casuale che può capitare su qualsiasi stanza nemico (circa il 12%) e sul boss (circa il 20%):

- **Teoria ed esercizi a tempo**: il tempo nascosto è il 30% più corto.
- **Esercizi a vite**: ogni errore costa un cuore intero invece di mezzo.
- **Premio**: +50% dello score della stanza e un token in più.
- Entrando, accanto al titolo della stanza compare l'etichetta rossa **HARDCORE** (passandoci sopra si leggono le regole). Sulla mappa si vede solo con la Mappa o dopo l'evento della planimetria (§4.3).

---

## 6. Cronometri e tempo nascosto

### 6.1 Cronometri a schermo

- **Cronometro totale**: tempo di studio complessivo. Non si resetta mai e conta solo il tempo passato dentro le stanze.
- **Suonano quando scadono**: un rintocco di campanello quando si supera il tempo da battere, quando finisce il tempo della prova (Demiurgo, Enigmista), quando finiscono i reward pieni tra le stanze, la stima e il tempo per correggere; il break sforato ha la sua sveglia in loop.
- **Sincronizzati**: totale, run e stanza scattano nello stesso istante (i secondi già salvati e quelli della stanza aperta si contano interi, ciascuno per conto suo); i conti alla rovescia arrotondano per eccesso, così scattano insieme al cronometro accanto e la somma torna.
- **Cronometro della run**: accanto al totale, il tempo di studio della run in corso, che continua nei victory lap (nella partita rapida, di tutta la partita, checkpoint compresi). Come il totale, conta solo il tempo dentro le stanze.
- **Cronometro di stanza**: più piccolo, mostra il tempo trascorso nella stanza corrente e si azzera a ogni stanza.

### 6.2 Tempo nascosto

Il giocatore vede il tempo trascorso ma **non il limite**.

```
tempo_nascosto = somma dei minuti stimati dell'obiettivo
               × fattore di velocità personale
               × fattore casuale (0,85 – 1,30, dal seed)
```

- Obiettivo di bilanciamento: battere il tempo nel 70-75% delle stanze (*da tarare*).
- Al **Cleared room** viene sempre mostrato qual era il tempo da battere.
- Il limite si rivela di fatto al primo mezzo cuore perso.
- **Autocorrezione come studio**: in autocorrezione i cronometri (run e totale) continuano per il tempo che di solito serve per correggere (tempo largo × velocità di correzione misurata, con margine 1,25); poi si fermano e la colonna lo dice. Le pause non contano.
- **Quanto conta una stanza per le velocità personali** (pagine, esercizi, correzione): uno switch accanto al cartellino della stanza (o nella barra in alto, se la finestra è stretta), anche in autocorrezione, e di nuovo nel riepilogo di fine stanza: CONTA (per intero), POCO (15%), NO (niente). Le **stanze di ripasso** partono da NO: si leggono di corsa. Dal riepilogo la scelta si cambia a posteriori: il campione di teoria cambia peso, e per una stanza di esercizi le velocità si ricalcolano da quelle di prima (`last_rate`). Il tempo studiato conta sempre, per score, cronometri e ritmo.

---

## 7. Cuori e morte

### 7.1 Cuori

- Si parte con **3 cuori**, divisi in mezzi cuori.
- Il numero massimo (gli *slot*) può aumentare con gli item o diminuire con i patti col diavolo.

### 7.2 Come si perdono

- **Stanze a tempo** (teoria, esercizi, boss): mezzo cuore ogni volta che trascorre un intervallo pari al tempo nascosto (a 1×, 2×, 3×…).
- **Esercizi a vite**: per ogni risposta sbagliata (un cuore intero se la stanza è hardcore).
- **Eventi, azzardo, patti**: secondo la scelta fatta.

Non esiste più la riduzione progressiva del reward: il ritardo costa solo cuori.

### 7.3 Morte

Quando i cuori arrivano a zero:

1. Si perde **metà dello score non bloccato** accumulato nella run.
2. L'altra metà viene **bloccata**: non potrà più essere dimezzata.
3. I cuori tornano pieni; **oggetti e coins restano**.
4. Si continua a reward pieno. Un'altra morte dimezza solo lo score guadagnato dopo la precedente.

Esempio: 80 di score → morte → 40 persi, 40 bloccati. Poi +60 → morte → 30 persi, 30 bloccati. Totale bloccato: 70.

La parte bloccata **non** è al sicuro dall'abbandono: mollando la run si perde anche quella.

---

## 8. Break

### 8.1 Break room

- I token si spendono **solo** nelle break room della mappa.
- Nella break room il token **si spende, non si compra**.
- Di norma se ne può spendere **uno solo** per break room.
- I token guadagnati in una run sono spendibili subito nelle break room della stessa run.
- 1 token = 10 minuti. Parte un timer; alla scadenza suona un allarme.
- Il break **non dà punti** e non conta nel cronometro totale.

Gli item possono cambiare queste regole (più token per stanza, break più lunghi, break pagabile in coins): vedi §10.

### 8.2 Megatoken

- Molto raro: si trova soprattutto nei forzieri (§9.4).
- Vale **30 minuti** di break.
- Si può usare **in qualsiasi momento**, anche dentro una stanza: congela il timer nascosto e apre un break.

### 8.2b Uscita pasto

- Una pausa di **50 minuti** per andare a mangiare: gratis, si usa ovunque come il megatoken (anche dentro una stanza, il timer nascosto si ferma).
- Al più **2 al giorno** (giorno di calendario); il tasto dice quante ne restano e chiede conferma prima di partire.
- Alla scadenza suona la sveglia e vale il break sforato (§8.3).

### 8.3 Break sforato

Alla scadenza del break (token o megatoken) suona l'allarme. Da lì vale la stessa curva del tempo tra le stanze (§4.6), contata dall'allarme:

| Tempo dopo l'allarme | Reward accumulati |
|---|---|
| 0 – 5 min | 100% |
| 5 – 10 min | Calano progressivamente |
| 10 min | Ridotti a **un quarto** |
| 15 min | **Run persa** |

---

## 9. Score e ricompense

### 9.1 Score

| Stanza | Score |
|---|---|
| Teoria | Minuti reali |
| Esercizi a tempo | Minuti reali + bonus per le risposte giuste |
| Esercizi a vite | (minuti ÷ quesiti) × quesiti giusti, con tetto a 1,5 × il tempo stimato; grande bonus se senza danni |
| Boss | Come esercizi a tempo o a vite, con ricompense maggiori |
| Hardcore (qualsiasi) | +50% dello score della stanza e un token in più |

La lentezza non conviene: restare troppo in una stanza a tempo fa perdere cuori, e morire dimezza tutto lo score accumulato.

### 9.2 Quando si incassa

- Lo score si accumula durante la run e viene incassato **solo se la run viene finita**.
- Iniziare un victory lap incassa la run precedente.

### 9.3 Ricompense

I token vengono dal tempo di studio: ogni stanza aggiunge i suoi minuti (al massimo il doppio della stima) a un salvadanaio della run, che dà un token ogni 20 minuti; il boss ne dà uno in più, e così ogni stanza hardcore. I bonus (risposte giuste, esercizi a vite senza danni, boss, eventi, tesori) pescano da queste ricompense:

| Ricompensa | Contenuto |
|---|---|
| Coins | Valuta della run |
| Pickup | Cuori, chiavi, bombe |
| Batterie | Ricaricano l'item attivo |
| Token | 10 minuti di break ciascuno |
| Score | Minuti extra, soggetti alle stesse regole dello score di stanza |
| Contenitori | Vedi §9.4 |

### 9.4 Contenitori

Contengono più ricompense insieme. Più sono rari, più roba e di qualità migliore contengono.

| Contenitore | Rarità | Contenuto |
|---|---|---|
| **Sacchetto** | Comune | Alcune ricompense dal pool base (coins, pickup, batterie) |
| **Cassa** | Rara | Più ricompense, pool base più token, score e a volte un item |
| **Forziere** | Leggendaria | Pool leggendario: megatoken, item rari, grandi quantità di risorse |

I contenuti si estraggono dal seed della run. I pool sono definiti in file dati.

### 9.5 Shop interno

Nodo della mappa, si paga in coins. Vende **tutto ciò che compare in §9.3 e §9.4**: pickup, batterie, token, score, sacchetti, casse, forzieri, oltre agli item. Prezzi e disponibilità dipendono dalla rarità.

Le coins devono restare scarse, perché ogni acquisto sia una scelta: una stanza ne dà circa 1 + 1 ogni 8 minuti + 1 per risposta giusta (6 in più per il boss), e i pickup cadono in una stanza su cinque circa. Prezzi indicativi: cuore 10, chiave o bomba 9, batteria 14, token 25, 10 score 30, sacchetto 16, cassa 40, forziere 110, item 30-55.

---

## 10. Item

Gli item valgono per la run in corso e per gli eventuali victory lap. Le sinergie verranno progettate più avanti; quella che segue è la dotazione iniziale.

### 10.1 Attivi

Uno slot. Si ricaricano completando stanze e con le **batterie**.

| Item | Effetto |
|---|---|
| Clessidra | Rivela il tempo nascosto della stanza corrente |
| Dado | Rigenera il contenuto della stanza prima di entrare |
| Orologio rotto | Congela il timer nascosto per 3 minuti |

### 10.2 Passivi

Si accumulano.

| Item | Effetto |
|---|---|
| Mappa | Rivela se i nodi nemico sono teoria o esercizi |
| Scudo | Assorbe il primo mezzo cuore perso in ogni piano |
| Salvadanaio | 1 token extra ogni 4 stanze |
| Tessera sconto | Shop interno a -15% |
| Quadrifoglio | Più probabilità di trovare un megatoken |
| Tessera del bar | Nella break room si può comprare un break con le coins |
| Doppio espresso | Nella break room si possono spendere 2 token |
| Amaca | Ogni token speso vale 15 minuti invece di 10 |
| Calamita | +50% coins dalle stanze |
| Pagnotta | Un cuore in più, e lo riempie |

Solo dal diavolo (§10.4):

| Item | Effetto |
|---|---|
| Patto di sangue | +30% score da ogni stanza |
| Corno dell'abbondanza | Coins raddoppiate dalle stanze |
| Occhio del diavolo | Il tempo da battere è sempre visibile, e ce n'è il 15% in più |
| Sigillo infernale | La prima morte della run non dimezza lo score |
| Zoccolo caprino | I boss danno 2 token in più |

Le definizioni degli item (nome, descrizione, prezzo, rarità, pool) stanno in `data/items.json`; aggiungerne uno nuovo richiede di scriverne l'effetto nel codice.

### 10.3 Angel room

Appare dopo il boss **se non si sono presi danni nella stanza del boss**. Per ora contiene un solo item:

| Item | Effetto |
|---|---|
| Aureola | Cura un cuore dopo ogni stanza nemico sconfitta |

### 10.4 Diavolo

È un nodo della mappa. Offre item forti in cambio di:

- **token**, e/o
- **cuori**: come danno immediato, oppure come **slot** permanente per la run (come in Isaac).

Ogni nodo diavolo offre tre item del **suo pool**, che non si trovano nello shop né nei tesori (§10.2); il prezzo cresce con la rarità. Il diavolo non uccide: un patto che lascerebbe a zero cuori non si può fare. Al massimo un diavolo per piano, mai nei primi strati.

---

## 11. Eventi, pickup e azzardo

### 11.1 Eventi

Intermezzi tra una stanza e l'altra, nello stile di *Mewgenics*: una scena descritta a testo e alcune scelte. Alcune scelte richiedono un pickup.

Esempio: *un muro crepato*. Usare una **bomba** può aprire una secret room, non fare nulla, oppure causare un malus.

Gli eventi stanno in `data/events.json`: titolo, testo, scelte con un costo (chiavi, bombe, coins) ed esiti con probabilità, guadagni, danno ed eventuale stanza segreta. Aggiungere un evento non richiede di ricompilare. Nella stessa run non si ripete un evento finché non sono stati visti tutti.

La **stanza segreta** offre la scelta tra tre item e lascia una cassa.

### 11.2 Pickup

- **Cuori**: curano.
- **Chiavi**: aprono scelte negli eventi (porte, lucchetti).
- **Bombe**: aprono scelte negli eventi (muri, secret room).

### 11.3 Azzardo

- **Mendicanti**: come in Isaac, si dona finché, dopo un numero di volte che non si conosce, regalano un item e se ne vanno.
- **Sala giochi**: si gioca quante volte si vuole, mentre il timer tra le stanze corre. Gli esiti sono estratti dal seed della run; le animazioni sono solo spettacolo.
  - **Slot machine** (5 coins a giro): leva e tre rulli che girano davvero e si fermano uno dopo l'altro. Tre ciliegie 9 coins, tre campane un sacchetto, tre chiavi o tre bombe una chiave o una bomba, 777 (jackpot) una cassa.
  - **Il pollo** (tipo Crossy Road): si punta 1, 3, 5 o 10 coins e il pollo attraversa la strada una corsia alla volta. Il rischio di essere investiti sale a ogni corsia (dal 10% al 27,5%) e con lui il moltiplicatore (da 1,06x a 5,10x su otto corsie, con il 5% al banco). Si incassa quando si vuole; se passa una macchina la puntata è persa.
  - **L'aereo** (tipo Aviator): si punta e l'aereo decolla; il moltiplicatore cresce col tempo (×2 dopo circa 8 secondi) finché l'aereo non vola via, in un punto estratto con il 4% al banco (P(oltre x) = 0,96/x). Bisogna incassare prima. Si vedono gli ultimi voli.
  - **Roulette** (europea, 0-36): ruota e pallina animate, tavolo con le fiches da 1, 3, 5 o 10 coins su numeri (35 a 1), dozzine (2 a 1), rosso/nero, pari/dispari, 1-18/19-36 (1 a 1). Lo 0 fa perdere le chance semplici. Le fiches restano sul tavolo, anche mentre la ruota gira e da un giro all'altro (ogni giro le ripaga), finché non si tolgono con TOGLI o col clic destro.
  - **Roulette russa**: un colpo in sei camere, il tamburo gira una volta sola. Ogni colpo a vuoto alza il moltiplicatore (da 1,14x a 5,70x, con il 5% al banco); si incassa quando si vuole. Il BANG fa perdere la puntata e **un cuore intero**: con l'ultimo si muore.
  - **Mendicante** (dona 5 coins; tra la 3ª e la 7ª donazione regala un item e se ne va) e **mendicante del sangue** (mezzo cuore alla volta, anche l'ultimo: può uccidere; dà coins o contenitori e tra la 2ª e la 5ª volta un item, poi sparisce).
  - Uscire a metà di una giocata la fa perdere.
- Si possono puntare **solo coins, pickup e cuori**. Mai lo score, mai i token.

---

## 12. Supermarket

Il meta shop si chiama **Supermarket**. Si usa **fuori dalle run** e si paga in score.

| Premio | Note |
|---|---|
| Token | 1 token = 10 minuti di break |
| 1 run di Isaac | Durata libera; per il prezzo conta almeno 45 minuti (una run persa subito se ne ricomincia un'altra) |
| 1 boss di Silksong | Come Isaac: almeno 45 minuti |
| Video YouTube | Fasce da 10, 20, 30 minuti e un'ora: **durata fissa**, il prezzo non segue il tempo reale |

### 12.1 Sessioni senza durata fissa

I premi **non hanno un timer**: non devono mettere ansia. Quando la sessione finisce si preme un tasto, e l'app salva il tempo effettivamente speso.

### 12.2 Prezzo

```
prezzo = durata media reale di quel premio × tasso di cambio
```

- La **durata media** si calcola dalle sessioni registrate. Se le run di Isaac si allungano, il loro prezzo sale.
- Il **tasso di cambio** (minuti di studio per minuto di svago) è l'inflazione (§13).

---

## 13. Inflazione

L'inflazione adatta l'economia agli impegni reali. I valori cambiano **solo tra una run e l'altra**, mai durante, e sono sempre limitati a un intervallo ammesso.

### 13.1 Cosa modifica

- Tasso di cambio del supermarket
- Dimensione degli obiettivi delle stanze
- Probabilità dei tipi di stanza (teoria, esercizi a tempo, a vite)
- Quantità di coins e frequenza dei drop

Non modifica mai: il valore del token (10 minuti) e la regola dello score (minuti di studio).

### 13.2 Pressione

Il fattore principale:

```
pressione = ritmo necessario ÷ ritmo reale
ritmo necessario = materiale rimanente ÷ ore disponibili prima dell'esame
```

Sopra 1 si è in ritardo. Quando la pressione sale si alzano le ricompense, **non** si stringono i tempi nascosti: stringerli spingerebbe a leggere male.

Implementazione attuale (deterministica, senza AI):

- **Materiale che manca**: lo stesso conto del tempo al platino (§3.7): teoria alla velocità misurata, valutazione degli argomenti già studiati, set essenziale con tentativi attesi e autocorrezione, prova del boss finale.
- **Ritmo necessario**: materiale che manca diviso i giorni all'esame, sommato su tutti i world con una data. **Ritmo reale**: minuti di studio (stanze e autocorrezione) degli **ultimi 5 giorni, pesati con continuità** (un minuto studiato adesso pesa 5, uno di 5 giorni fa 0, in mezzo in proporzione: il ritmo cambia ora dopo ora, non a scatti; chi ha cominciato da poco conta solo i giorni da allora, almeno uno), mai meno di 20 al giorno (chi parte da zero non viene schiacciato). Lo stesso ritmo, sul singolo world, dà la data del tempo al platino.
- **Ritardo**: (ritmo necessario ÷ ritmo reale)^0,7, sotto 1 se si è in anticipo. I world con una data d'esame si **sommano** (il tempo per studiare è uno solo): il ritmo necessario è la somma dei loro; senza data d'esame il tasso è neutro (1:1).
- **Riquadro dell'inflazione** in cima al Supermarket: il tasso di cambio; per ogni world con una data quanto manca al platino e quanto serve al giorno; la base (studio necessario su ore da sveglio, tempo libero che resta), il ritardo (ritmo pesato degli ultimi 5 giorni contro il necessario) e quanto sarebbe il tasso con più studio al giorno.
- **Tasso di cambio** del supermarket = **base × ritardo**, tra 0,5 e 10. La **base** è il tempo libero che il programma lascia: delle ore da sveglio (16, nei Settings) quelle che servono a studiare non sono libere, e in pari col programma lo studio di un giorno compra il tempo libero che resta. 12 ore di studio su 16 comprano 4 ore di svago (base 1:3); 8 su 16 la parità (1:1); con poco da studiare lo svago costa meno. Il **ritardo** la moltiplica: con 3 ore al giorno contro 12 è circa ×2,6 (tasso ~1:7,6), con 6 ore ×1,6, in pari ×1. Un programma oltre i tre quarti della giornata è segnalato come insostenibile. Dove si vedono i prezzi (Supermarket, start) il tasso si ricalcola ogni 30 secondi; il riquadro dell'inflazione mostra base, ritardo ed esempi di tasso con più studio.
- **Coins in run**: moltiplicate per la pressione, fino a ×1,5.
- Si può spegnere nei Settings e regolare il tasso a mano.

### 13.3 Fattori

- **Esame**: giorni mancanti, mole rimanente, difficoltà, CFU, voto obiettivo, tipo di prova, esami sovrapposti, conoscenza pregressa.
- **Stato del giorno**: energia e sonno (auto-valutazione a inizio run), ora del giorno, ore libere oggi.
- **Comportamento**: giorni consecutivi di studio, run abbandonate, morti per run, minuti medi per run.
- **Economia**: score accumulato e non speso, velocità di spesa.

---

## 14. Il Demiurgo

Il Demiurgo è l'agente che orchestra un world (o una partita rapida). Per ora è sempre **Claude Code**, invocato dall'app in modalità non interattiva (`claude -p`), con uscite in JSON validate da uno schema. Ogni chiamata gira in background e mai durante una stanza.

È un **orchestratore di sub-agenti**: ragiona con il modello forte nelle fasi di decisione (piano della libreria, programma, verifica) e distribuisce il lavoro di massa (classificare i file, indicizzare pagine ed esercizi) a sub-agenti veloci che girano in parallelo. È l'orchestratore stesso a dividere il lavoro in unità e a dare a ogni sub-agente istruzioni mirate; l'app controlla che ogni pagina e ogni file siano coperti e completa la distribuzione se manca qualcosa.

I sub-agenti sono processi `claude -p` separati, gestiti dall'app: ogni unità di lavoro salva il suo risultato, viene riprovata se fallisce e riprende da dove era rimasta se l'app viene chiusa. Gli agenti possono solo leggere (Read, Glob, Grep), e solo la cartella del materiale. Modelli e parallelismo si scelgono nei Settings (default: Opus per l'orchestratore, Sonnet per l'indicizzazione, Haiku per la ricognizione, 6 sub-agenti in parallelo).

**Limite di utilizzo.** Il Demiurgo usa l'account Claude dell'utente, che ha limiti di utilizzo. Quando una chiamata segnala il limite raggiunto (errore 429, "You've hit your session limit · resets 7pm"), non è un errore: il Demiurgo legge l'ora di reset dal messaggio, ferma tutti i sub-agenti e riprende da solo a reset avvenuto (se l'ora non si riconosce, riprova ogni 30 minuti). Le chiamate fallite per il limite non consumano tentativi. L'attesa è salvata su disco: se l'app viene chiusa, al riavvio il Demiurgo riprende l'attesa o il lavoro. L'interfaccia mostra "il Demiurgo riposa, riprende alle …". Il gioco non dipende mai dal limite: le run usano solo il world già costruito.

### 14.1 Cosa fa alla creazione

Lavora a passi. Ogni passo salva il suo risultato, così un'interruzione non costringe a ricominciare da capo.

1. **Inventario**: legge ogni file, ne riconosce il tipo (libro, dispensa, scheda, esame, soluzioni, formulario), abbina testi e soluzioni, riconosce duplicati e versioni diverse dello stesso documento.
2. **Obiettivi e capacità**: dal programma, dagli esami e dal libro ricava cosa lo studente deve saper fare (es. "calcolare il flusso di un campo attraverso una superficie con il teorema della divergenza"). Ogni pagina, esercizio e quesito viene collegato alle capacità che allena.
3. **Libreria ordinata**: costruisce in `worlds/<nome>/library/` una copia del materiale ordinata per argomento e tipo, con nomi uniformi (es. `esami/2023-06-21_scritto.pdf` e `esami/2023-06-21_scritto_soluzioni.pdf`).
4. **Indicizzazione e cernita**: mappa delle pagine, prerequisiti, indice di esercizi e prove (§3.2). I sub-agenti valutano ogni esercizio e ogni singolo quesito d'esame: se richiede teoria fuori scope viene escluso. Nella partita rapida lo scope è **solo la teoria caricata**; nei world è il programma del corso. I file di esercizi o d'esame che non contengono niente in scope vengono tolti dalla libreria (con il motivo).
5. **Trascrizione**: i sub-agenti riscrivono in LaTeX ogni esercizio in scope: testo comune, parti (vero/falso con risposta e spiegazione; aperte con soluzione e spiegazione), posizione dell'eventuale figura. Se la soluzione non c'è nel materiale la scrivono loro, ed è segnata. Un lotto può tornare incompleto senza errori (è successo: un sub-agente ha restituito 4 esercizi su 6): gli id mancanti si richiedono da soli, una volta (`<lotto>_mancanti`), e quelli che mancano ancora finiscono nel log e si fanno sul PDF originale. L'app le scrive in `items/testi.tex` e `items/soluzioni.tex`, un blocco per parte, senza compilarle: nelle stanze ogni parte si disegna dal suo blocco con le formule dell'app (vedi *Formule*). I world costruiti prima, che indicano i PDF compilati, usano il sorgente che sta accanto.
6. **Aggiunte e modifiche**: dove il materiale non basta o è poco chiaro, scrive materiale nuovo in LaTeX. Ogni aggiunta è etichettata **AGGIUNTO**, ogni intervento su materiale esistente **MODIFICATO**, sempre con il riferimento alla fonte.
   - **Plasmatura** (per ora solo nelle partite rapide di sola teoria): la teoria è divisa in blocchi di al più 5 pagine, ad argomenti interi quando ci stanno. Per ogni blocco un sub-agente con il modello forte legge le pagine, fa l'inventario di definizioni, formule, ipotesi, passaggi, esempi e figure, e scrive esercizi che li colpiscono uno per uno: vero/falso con trabocchetti costruiti sugli errori tipici, domande sul perché di un passaggio, esempi rifatti con dati nuovi, derivazioni ricostruite un passo alla volta, collegamenti con gli argomenti precedenti. Circa 3 domande per pagina (di più se la pagina è densa), ogni pagina e ogni capacità coperte. Ogni domanda resta nello scope (le pagine del blocco e quelle prima, con la notazione del testo) e la spiegazione dice dove rileggere. Poi un secondo sub-agente risolve tutto da capo, corregge risposte e soluzioni sbagliate, riscrive i vero/falso ambigui e toglie ciò che non si salva. Gli esercizi sono già nel formato delle trascrizioni (passo 5) e si fanno nell'app. Vale anche per un **libro di carta**, di cui non si hanno le pagine ma solo le foto dell'indice: i blocchi vanno per sezione, fino a 15 pagine stampate, e il sub-agente scrive esercizi sul contenuto delle sezioni come lo tratta un corso della materia, con la notazione delle schede o delle prove se ci sono; le spiegazioni rimandano a sezione e pagine stampate, senza citare equazioni, figure o esempi del libro. Il revisore controlla con le stesse regole. Dopo la revisione si controlla che ogni pagina del blocco abbia un esercizio e ogni capacità delle sue pagine sia allenata: ciò che resta scoperto si plasma e si rivede di nuovo, da solo, una volta (`<blocco>_mancanti`); se manca ancora, il log lo dice. Il lavoro resta in `demiurge/shape/`; se si aggiunge teoria, si plasmano solo le pagine nuove.
7. **Verifica e set essenziale**: controlla che ogni capacità sia coperta, segnala le lacune e sceglie il set essenziale per il platino (§3.7).

### 14.2 Regole sul materiale

- **Gli originali non si toccano mai.** La cartella da cui viene caricato il materiale resta com'è; il Demiurgo lavora su copie.
- **Niente viene cancellato.** Ciò che il Demiurgo ritiene superfluo o ripetuto viene escluso dalla libreria con il motivo scritto, e si può recuperare.
- Le modifiche sono sempre visibili: l'utente vede cosa è originale, cosa è aggiunto e cosa è modificato.

### 14.3 Compiti durante la vita del world

| Compito | Quando | Uscita |
|---|---|---|
| Costruzione del world | Una volta per corso | `world.json`, `library/` |
| Lotto di esercizi e prove adattate | Tra una run e l'altra | File LaTeX + soluzioni + metadati |
| Eventi a tema | Alla creazione del world | File dati degli eventi |
| Parametri dell'inflazione | A inizio run | Pochi numeri, limitati a intervalli ammessi |
| Boss finale | Quando si sblocca | La prova del Demiurgo (§5.5) |

Se il Demiurgo non risponde, l'app usa gli ultimi parametri validi e il materiale già in cache: una run si può sempre iniziare.

---

## 15. Architettura tecnica

- **C++20**, build con CMake, su macOS, Windows e Linux.
- **raylib** per finestra, animazioni e audio.
- **nlohmann/json** per stato, world e file dati.
- Le dipendenze C++ vengono scaricate da CMake a versione fissa (raylib 6.0, nlohmann/json 3.12.0, MicroTeX, tinyxml2 10.0.0): nessun gestore di pacchetti necessario.
- **Font** incluso nel progetto (Fira Sans, licenza OFL): stesso aspetto su ogni sistema.
- **TeX** per i PDF: TeX Live, MacTeX, BasicTeX o MiKTeX, con `pdflatex` e i pacchetti standalone, varwidth, amsmath, amsfonts, amscls, enumitem, geometry, graphics, pgf, ec. `latexmk` si usa se c'è e funziona (quello di MiKTeX senza Perl no), altrimenti `pdflatex`.
- **Formule**: il LaTeX che scrivono il Demiurgo e l'Enigmista (domande e soluzioni delle valutazioni, esercizi trascritti, matematica nei titoli degli argomenti, scritta tra dollari) si disegna dentro l'app con **MicroTeX** (licenza MIT, con tinyxml2), scaricato da CMake a versione fissa: impaginazione TeX vera, nei font Computer Modern, nel colore e alla dimensione del testo intorno. Le parole restano nel font dell'interfaccia sulla stessa linea di base; vanno bene formule in linea e a sé (`$...$`, `\[...\]`, `align*`, `cases`, matrici), `\textbf`, `\emph`, elenchi, a capo e paragrafi; `\tag` mette il numero a destra, anche riga per riga negli ambienti su più righe (`align`, `gather`); lo spazio dopo un a capo (`\\[2mm]`), che MicroTeX non conosce, si toglie. Valutazioni, trascrizioni e lotti di esercizi aggiunti non si compilano: TeX serve solo per le prove finali del Demiurgo e dell'Enigmista, che sono compiti da stampare. Una formula e la punteggiatura attaccata vanno a capo insieme. Le soluzioni: un foglio azzurro con la barra a sinistra e le etichette a pillola di styles.sty (palette classic). *Soluzione* in testa a sinistra e più sotto *Svolgimento*, titoli in grassetto senza pillola nel blu della barra, e nei vero/falso accanto una pillola lilla *Vero* o *Falso* (colori diversi dal verde e dal rosso degli esiti); l'idea chiave in una box gialla tenue con l'etichetta *In breve* nello stesso giallo; poi *Svolgimento*: la soluzione del materiale trascritta **1:1** (contenuto intatto; il Demiurgo cura solo la leggibilità: paragrafi, titoletti in grassetto anche dove il testo non li mette, formule a sé), con gli eventuali errori del testo segnalati in fondo in una box rossa tenue (*Errata corrige*) invece che corretti; in fondo *Vedi fonte* apre le pagine del PDF, parte per parte (le altre restano chiuse e la vista non si sposta). Se la soluzione l'ha scritta l'AI (nel materiale non c'era) accanto a Svolgimento c'è il flag *AI*. I world costruiti da ora hanno le trascrizioni 1:1 dalla costruzione (`ui.faithful`, `\errata{...}` nel blocco); per quelli di prima la trascrizione 1:1 si chiede a Claude da sé, in coda e una alla volta, appena si entra in una stanza con quegli esercizi, e resta in `items/originali/<esercizio>.json` insieme all'*In breve* scritto sulla soluzione trascritta (le vecchie soluzioni dell'AI di quegli esercizi non ci sono più: finché la trascrizione non è pronta la soluzione si legge nella fonte). *In breve* compatta, subito sotto il titolo. Le etichette delle box (*In breve*, *Errata corrige*) sono pillole come le testate di styles.sty (riempimento della palette, bordo e testo nel tono scuro) a cavallo del bordo in alto a sinistra; il testo comincia sotto. Nelle autocorrezioni **si autocorreggono solo le domande aperte a cui si è detto *la so***: un vero/falso senza risposta, un'aperta con *non la so* o senza risposta contano come sbagliati e non si cambiano (sotto la soluzione lo si dice). Nella sfida al Demiurgo, che si svolge su carta, ogni parte (anche i vero/falso) si corregge da sé con *GIUSTA* / *HO SBAGLIATO*: quelle non segnate giuste contano come sbagliate. Ogni foglio *Soluzione* parte **chiuso** (resta la testata, con la risposta dei vero/falso) e si apre e si richiude con un clic sulla testata (la freccia a destra), nelle stanze, nelle valutazioni e nello Storico; *APRI TUTTE* / *CHIUDI TUTTE* le apre o le chiude tutte insieme (e le nuove seguono). Il tasto *NASCONDI LE SOLUZIONI* mostra a colpo d'occhio tutti gli esercizi della stanza: per ogni parte la risposta data, quella giusta (nei vero/falso) e l'esito (spunta, croce o *da autocorreggere*); un clic su un esercizio lo riapre con la sua soluzione. Nelle autocorrezioni (stanze e valutazioni) e nello Storico, al posto dei tasti per rispondere c'è la riga *La tua risposta:* con la risposta in una pillola neutra (*Vero*/*Falso*, *La so*/*Non la so*; se non è stata data *Assente*, tenue e con il bordo tratteggiato) e accanto l'esito in una pillola pastello con una spunta o una croce (nei vero/falso giusto o sbagliato; nello Storico, per le aperte, azzeccata o no); la nota, se c'è, subito sotto in un riquadro. Il flag *AI*, piccolo e tenue, segna le soluzioni scritte dall'AI: parti senza soluzione nel materiale, esercizi AGGIUNTI e plasmati dall'Enigmista. La punteggiatura che chiude una formula a sé (o una formula in linea che va su una riga sua) entra nella formula, invece di finire da sola sulla riga dopo. Una formula a sé più larga dello spazio va a capo come si farebbe a mano: solo prima di una relazione (`=`, `<`, `\le`, `\Rightarrow`...) al livello più esterno, mai in mezzo a un termine, con le righe allineate sulla relazione come in `align*`. Solo se un pezzo tra due relazioni è da solo più largo della riga si rimpicciolisce (fino a metà). Un filo d'aria ai lati dell'eqbox resta sempre. Nelle formule a sé i limiti di `\lim`, `\max`, `\sup`... stanno sotto, come in TeX. **Notazione**: le regole di /convert (`data/demiurge/notation.md`, inserite con `{{NOTATION}}` in tutti i prompt che scrivono matematica): grandezze vettoriali in grassetto secondo il tipo (`\mathbf{x}`, `\boldsymbol{\gamma}`), norme con il pedice, argomenti tra parentesi, differenziali staccati; il contenuto non cambia, ma una formula scritta male nella fonte si riscrive chiara. L'app capisce anche le macro degli appunti (`\R`, `\N`, `\Z`, `\Q`, `\C`, `\norm`, `\abs`, `\vv`, `\bm`, `\rot`, `\diver`). Paragrafi: uno nuovo dove il testo apre un titoletto in grassetto, le altre frasi solo a capo. Le formule a sé in eqbox bianche; quelle in linea più larghe di metà riga su una riga loro, centrate, senza eqbox; un a capo dopo ogni frase. Spaziature come in styles.sty: le formule a sé staccate dal testo di ~0,75 em, le eqbox di ~0,55 em con margine interno ~0,64 em, i paragrafi di ~0,65 em, le frasi di ~0,36 em. Gli esiti (giusto, sbagliato, la so, azzeccata) sono pillole e tasti pastello con il testo scuro. Testi e soluzioni di esercizi e valutazioni stanno su **fogli**: schede color carta con inchiostro scuro, ben staccate dallo sfondo scuro dell'app (crema per testo comune e domande, con la lettera della parte in un tondo; azzurro per la soluzione, rientrata sotto la sua domanda, con l'intestazione dentro). Pulsanti e appunti restano sotto, nello stile dell'app. `STUDIFY_DEMO=mathcheck` interpreta in modo rigoroso ogni blocco dei world e dice quali formule non si leggono; `STUDIFY_DEMO=math` mostra un campione.
- **Visualizzazione PDF dentro l'app** con PDFium (il motore PDF di Chrome, licenza BSD), in binari precompilati scaricati da CMake per i sei sistemi supportati (macOS, Windows, Linux, x64 e ARM). Il rendering gira su un thread dedicato; le pagine sono nitide anche su schermi ad alta densità.
- **Tempo**: timestamp di sistema, non conteggio dei frame.
- **Niente stop**: finché l'app è aperta il computer non va in stop e lo schermo non si spegne da solo (IOKit su macOS, SetThreadExecutionState su Windows, systemd-inhibit su Linux). I tempi corrono sui timestamp: con il computer in stop un break finirebbe senza che l'allarme suoni, e la run andrebbe persa. Chiudere il coperchio del portatile lo manda comunque in stop.
- **Stile**: interfaccia minimale all'inizio; pixel art in un secondo momento.

### 15.1 Moduli

| Modulo | Responsabilità |
|---|---|
| `core` | Regole di gioco pure, senza grafica: run, stanze, cuori, score, economia. Testabile da solo |
| `gen` | Generazione procedurale da seed: mappa, stanze, drop |
| `world` | Caricamento del world, prerequisiti, progresso, platinamento |
| `ai` | Chiamate a Claude Code, cache, validazione delle risposte |
| `ui` | Schermate raylib, animazioni, suoni |
| `save` | Salvataggio a ogni evento, log delle sessioni |

### 15.2 Cartelle

```
Studify/
  DESIGN.md
  src/{core,gen,world,ai,ui,save}/
  data/            item, eventi, stanze speciali (file dati)
  assets/          suoni, font, sprite
  worlds/<nome>/
    library/       copia ordinata del materiale, con aggiunte e modifiche etichettate
    world.json
    generated/     LaTeX e PDF generati
    progress.json
  save/
    profile.json   score, token, megatoken, durate medie dei premi
    log.jsonl      ogni evento, con timestamp
```

### 15.3 Installazione

| Sistema | Installer | Avvio |
|---|---|---|
| macOS | `./install.sh` (Xcode CLT, CMake, Poppler, BasicTeX e pacchetti con tlmgr, Claude Code; Homebrew solo se serve) | `./play.sh` |
| Linux | `./install.sh` (apt, dnf o pacman: compilatore, CMake, header X11/OpenGL/ALSA, Poppler, TeX, Claude Code) | `./play.sh` |
| Windows | `install.bat` (winget: Git, CMake, Visual Studio Build Tools, Poppler, Claude Code; TeX Live dall'installer ufficiale o pacchetti di MiKTeX) | `play.bat` |

Gli installer controllano ogni requisito per quello che fa, non per come è stato installato: comandi nel PATH (più le cartelle standard di Homebrew, TeX Live, MiKTeX, npm e Claude Code), versione di CMake, header di sviluppo, file LaTeX trovati da `kpsewhich`, `pdftoppm` con JPEG. Installano solo ciò che manca (i pacchetti LaTeX uno per uno, con tlmgr, MiKTeX o il gestore della distribuzione), compilano il gioco e lanciano i test. Prima di toccare qualsiasi cosa mostrano cosa hanno trovato, cosa installerebbero e dove, e chiedono conferma. Annotano in `.installati` ciò che installano davvero. `update.sh`/`update.bat` aggiornano da GitHub (solo avanzamento, mettendo da parte le modifiche locali) e rilanciano l'installer; `uninstall.sh`/`uninstall.bat` chiedono cosa togliere e cosa tenere (cartella, gioco compilato, world, profilo, e dei programmi esterni solo quelli in `.installati`), riepilogano e chiedono conferma. Una CI su GitHub compila e testa sui tre sistemi a ogni push.

Fino alla V1 beta compresa il gioco si avvia con gli script `play`. La release vera avrà un'app installabile per ogni sistema (`.app` su macOS, installer su Windows, pacchetto su Linux).

### 15.4 Navigazione

- **Start**: Riprendi run (se ce n'è una aperta), Worlds, Partita rapida, Supermarket, Settings, Esci. Accanto, il profilo: cronometro totale, valute, sessione di svago in corso. In basso, cosa sta facendo il Demiurgo.
- **Worlds**: la lista dei world con il platinamento, e *Crea nuovo world* (nome della materia, cartella del materiale trascinata sulla finestra, data d'esame, voto obiettivo, CFU).
- **Dettaglio di un world**: platinamento per argomento, il riepilogo del Demiurgo, *Inizia run*, *Apri libreria*. Se il world è in costruzione: le fasi del Demiurgo, i sub-agenti al lavoro, il log, *Ferma* e *Riprendi*.
- **Partita rapida**: carica materiale per una run unica con checkpoint.
- **Settings**: volume, schermo intero (su macOS quello di sistema: l'app su un desktop suo, tra cui si passa scorrendo con le dita; su Windows e Linux una finestra senza bordi grande quanto il monitor, che si cambia anche con F11; l'impostazione segue sempre lo stato vero, anche quando lo si cambia con il tasto verde della finestra o con F11), comando di Claude Code con verifica, modelli e parallelismo del Demiurgo, tasso di cambio del supermarket.
- Durante una run, *Menu* torna allo start senza fermare i tempi.
- **Materiale**: nella creazione di world e partite rapide si sceglie una cartella o dei singoli file con la finestra di sistema (*Cartella...*, *File...*), oppure li si trascina sulla finestra.
- **Modalità debug** (Settings): *Cleared room* subito disponibile e tasti per far passare 1, 5 o 30 minuti della fase in corso, per provare il gioco senza aspettare; tasti per aggiungere coins alla run (+10, +50, +200) e score nel supermarket (+100, +1000). *Azzera run perse* (doppio clic) rimette a zero solo quel contatore del profilo.
- **Resetta progressi** (dettaglio di un world o di una partita rapida, doppio clic per confermare): si riparte dalla prima pagina senza ricostruire niente. Si azzerano pagine fatte, esiti degli esercizi, platino e la partita rapida salvata a un checkpoint; restano il materiale, tutto quello che il Demiurgo o l'Enigmista hanno scritto e la velocità personale (niente nuova calibrazione). Con una run in corso su quel world va prima abbandonata.
- **Titolo delle stanze**: in alto al centro, grande, con ai lati il simbolo del tipo (libri per la teoria, orologi per gli esercizi a tempo, cuori per quelli a vite) e l'etichetta HARDCORE se serve. Nella teoria, sopra il PDF, i tasti INIZIO e TRAGUARDO portano alla prima e all'ultima pagina della stanza.
- **Tastiera**: frecce o WASD. Negli esercizi sinistra/destra (A/D) cambiano esercizio e su/giù (W/S) scorrono; nei PDF sinistra/destra cambiano pagina e su/giù scorrono. Mai mentre si scrive in un campo.
- **Test delle stanze** (Settings, con la modalità debug): un menu che apre da solo ogni stanza e ogni nodo sul world aperto (teoria, stanza grande, esercizi a tempo e a vite, autocorrezione; i boss delle run, con l'autocorrezione classica (boss di fine piano a tempo e a vite, la sua autocorrezione, e l'Enigmista di fine run: la mappa dell'ultimo piano e la sua stanza), e a parte la **sfida al Demiurgo** (all'Enigmista nella partita rapida), la simulazione d'esame: la stanza della prova, la prova a 10 secondi dalla fine per sentire la sveglia, e la consegna dell'elaborato, con una prova finta fatta dai quesiti d'esame se quella vera non è ancora stata evocata; mappa, shop, tesoro aperto e chiuso, stanza segreta, sala giochi, diavolo, angel room, break room, schermate di stanza superata e di morte, e ogni evento), con le opzioni hardcore, Mappa e risorse abbondanti. Il test lavora su una copia: profilo, progresso e run non cambiano e non si salva niente; FINE TEST riporta tutto com'era.
- **Stanza di teoria**: a sinistra obiettivo, timer, *Cleared room*, emergenza e megatoken; a destra il PDF aperto alla prima pagina della stanza, con le pagine dell'obiettivo evidenziate e il *traguardo* sull'ultima. Scorrimento con rotella e tastiera (Pag su/giù, frecce, spazio), zoom dal 10% al 300% con i tasti + e -, Ctrl/Cmd e rotella o Ctrl/Cmd + più, meno e zero (anche sulla tastiera italiana e sul tastierino), sempre su valori tondi: passo di 5% fino al 50%, di 10% fino al 200%, di 25% oltre. Cliccando sulla percentuale la si scrive a mano (Invio applica, Esc annulla). Il tasto **1 PAGINA / 2 PAGINE** passa alla vista doppia, con due pagine affiancate (sinistra e destra cambiano coppia); la scelta vale per tutti i PDF e resta salvata.
- **Libreria**: dal dettaglio del world, tutti i file della libreria ordinata per ruolo, ognuno leggibile nell'app (*Apri fuori* lo apre con il lettore di sistema).

---

## 16. Roadmap

La prima tappa deve essere già usabile per studiare. La **V1 beta** contiene tutte le tappe in una prima versione giocabile, ed è quella che verrà provata su Windows tramite una repo GitHub privata.

1. ✅ **Usabile subito** (fatta, con le semplificazioni elencate nel README): stanze di teoria su un world con mappa delle pagine, cronometri, tempo nascosto, cuori e morte, score, fine run e abbandono, uscita di emergenza, timer tra le stanze, token e break con regola del break sforato, supermarket con sessioni cronometrate.
2. ✅ **Portabilità**: macOS, Windows, Linux, installer per sistema, dipendenze scaricate da CMake, font incluso, CI.
3. ✅ **Il Demiurgo**: orchestratore con sub-agenti paralleli, costruzione del world dai PDF, capacità, libreria ordinata, menu di start, worlds e settings. Primo world: Analisi Vettoriale.
4. ✅ **Partita rapida** con checkpoint.
5. ✅ **Mappa e run**: generazione da seed, bivi, break room, coins, shop interno, tesoro, item, batterie, pickup, sacchetti, casse e forzieri, victory lap.
6. **Esercizi e boss**: ✅ esercizi a tempo e a vite, modificatore hardcore, autocorrezione, boss di fine piano con i quesiti d'esame, PDF composti degli esercizi e delle soluzioni. ✅ Angel room, il Demiurgo e l'Enigmista come boss finali con prova generata in LaTeX. ✅ Lotti di esercizi AGGIUNTI per le lacune, su richiesta.
7. ✅ **Caos**: eventi, chiavi e bombe, secret room, mendicanti, azzardo, diavolo.
8. ✅ **Inflazione** (formula deterministica; i parametri calcolati dall'AI restano da fare): tasso di cambio e parametri calcolati dall'AI, tarati sui dati raccolti.

---

## 17. Punti aperti e valori da tarare

Proposte non ancora confermate:

- **Sblocco del Demiurgo**: tutte le lezioni e ogni capacità allenata almeno una volta (§3.7).
- **Coins**: 1 per stanza, più 1 ogni 8 minuti, 1 per risposta giusta, 6 per il boss.
- **Abbandono in partita rapida**: perde solo lo score del piano in corso e riparte dall'ultimo checkpoint (§4.7).

Valori di partenza da regolare giocando:

- Forma della curva di calo dei reward (per ora lineare)
- Fattore casuale del tempo nascosto (0,85–1,30)
- Percentuale di stanze battute (70-75%)
- Tetto degli esercizi a vite (1,5×)
- Frequenza ed effetti dell'hardcore (12% stanze, 20% boss; tempo ×0,7 o un cuore per errore; +50% score e +1 token)
- Frequenza delle break room (ogni 3-4 nodi)
- Nodi per piano
- Contenuto e prezzi di sacchetti, casse e forzieri
- Probabilità dei megatoken
