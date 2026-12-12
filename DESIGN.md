# Studify — Design

App personale di aiuto allo studio che trasforma lo studio in un roguelike alla *The Binding of Isaac*: ogni sessione è una run casuale fatta di stanze, con cuori, oggetti, mappa a bivi e premi reali da riscattare fuori dalla run. Questo documento è la specifica delle regole: ciò che c'è scritto qui è ciò che il gioco fa. Come si installa e come è organizzato il codice è nel [README](README.md).

- **Utente**: uno solo, con ADHD, giocatore di roguelike. L'app non verrà pubblicata.
- **Piattaforme**: macOS, Windows, Linux.
- **AI**: Claude Code, nel ruolo del Demiurgo (§14). Nessuna AI locale.
- **Requisiti esterni**: TeX (per le prove d'esame da stampare) e Claude Code.

## 1. Principi

1. **L'AI lavora fuori dalla run.** Costruisce il world e prepara il materiale in anticipo; durante una stanza non si aspetta mai una risposta dell'AI.
2. **La run è deterministica dato il seed.** Mappa, stanze, tempi nascosti e drop derivano da un seed mostrato a schermo.
3. **Niente ansia da countdown.** Il tempo limite è nascosto; i premi reali non hanno durata fissa.
4. **Nessuna regola premia la velocità pura.** Si viene puniti per la lentezza eccessiva, non premiati per aver corso.
5. **L'azzardo non tocca mai lo score.** Si rischiano solo risorse interne alla run.
6. **Contenuti nei dati, non nel codice.** Item, eventi e premi del supermarket sono file in `data/`.

## 2. Valute e risorse

| Risorsa | Dove si ottiene | Dove si usa | Persistenza |
|---|---|---|---|
| **Score** | Stanze e boss (minuti di studio) | Supermarket, fuori dalla run | Incassato solo a run finita |
| **Coins** | Stanze, eventi, azzardo | Shop interno, mendicanti, azzardo | Solo dentro la run |
| **Token** | Uno ogni 30 minuti di studio, uno per boss, shop, eventi, contenitori, supermarket | Break room, patti col diavolo | Persistente |
| **Megatoken** | Forzieri, drop raro, sfida al Demiurgo vinta | Break da 30 minuti in qualsiasi momento | Persistente |
| **Batterie** | Ricompense, shop interno | Ricaricano l'item attivo | Solo dentro la run |
| **Cuori** | Inizio run, pickup, cure | Si perdono con ritardi ed errori | Solo dentro la run |
| **Chiavi, bombe** | Pickup | Eventi e tesori chiusi | Solo dentro la run |

**1 token = 10 minuti di break, 1 megatoken = 30 minuti.** Sono gli unici valori che l'inflazione non tocca.

## 3. World

Un world è un corso con il suo esame. Lo costruisce il Demiurgo (§14) una volta, dal materiale fornito tutto insieme: libri, dispense, slide, programma, eserciziari, prove d'esame, soluzioni, foto delle pagine di carta; più i dati dell'esame (data, CFU, voto obiettivo, tipo di prova). Per poco materiale o un capitolo solo c'è la partita rapida (§4.6), che non crea un world.

### 3.1 Cosa contiene

- **Mappa delle pagine**: per ogni pagina di teoria l'argomento, la difficoltà, i minuti stimati e le capacità che insegna.
- **Argomenti** con i loro prerequisiti.
- **Capacità**: cosa lo studente deve saper fare (es. "calcolare il flusso di un campo con il teorema della divergenza"). Ogni pagina, esercizio e quesito è collegato alle capacità che allena.
- **Esercizi e quesiti d'esame**, trascritti in LaTeX (§3.2), con fonte, argomenti richiesti, capacità, difficoltà, minuti stimati. I quesiti d'esame hanno `kind` `quesito_esame`.
- **Libreria**: la copia ordinata del materiale per argomento e ruolo (teoria, esercizi, esami, soluzioni, formulari, programma), con un nome breve per ogni file (`Esonero 1 - 15/11/2016 - Lanzara, Vernole`, `Scheda 4 - Montefusco`).
- **Set essenziale** e **riepilogo** del Demiurgo (§3.5).

Lo scope è il programma del corso (nella partita rapida la teoria caricata): esercizi e quesiti fuori scope vengono esclusi alla costruzione con il motivo, e non contano per niente.

### 3.2 Esercizi trascritti

Ogni esercizio in scope è trascritto in LaTeX: un testo comune e delle parti, vero/falso (con risposta e spiegazione) o aperte (con soluzione e spiegazione), più la posizione dell'eventuale figura. La soluzione del materiale è trascritta **1:1** (contenuto intatto; il Demiurgo cura solo la leggibilità: paragrafi, titoletti, formule a sé) e gli errori del testo originale finiscono in un'*Errata corrige* invece di essere corretti; se nel materiale la soluzione non c'è la scrive il Demiurgo, e si vede (flag *AI*). Un *In breve* dice l'idea chiave. Nelle stanze ogni parte si disegna dal suo blocco con le formule dell'app (§15.2); le trascrizioni non si compilano mai.

Gli esercizi non trascritti (world costruiti prima delle trascrizioni) si fanno sul PDF delle pagine originali, composto dall'app (§5.2).

### 3.3 Obiettivi page-wise

Gli obiettivi di teoria sono del tipo **"arriva a pagina X"**, non "fai N pagine". La teoria è lineare: una stanza di teoria riparte sempre dalla prima pagina non ancora fatta. Le pagine degli argomenti già segnati o superati (§3.6) si saltano.

### 3.4 Stime che si correggono

I minuti stimati per pagina li dà il Demiurgo leggendola (tipicamente 3-12). Sono un punto di partenza: l'app li corregge con i tempi reali.

- **Velocità di lettura**: ogni stanza di teoria finita registra il rapporto *minuti reali ÷ minuti stimati* e gli argomenti delle sue pagine (le ultime 30 stanze). La velocità generale è la media geometrica di questi rapporti, con le stanze recenti che pesano di più (ognuna il 75% della successiva) e quelle brevissime meno.
- **Fattore dell'argomento**: quanto si è andati più piano (o più veloci) della velocità generale sulle pagine di un argomento. È prudente finché le stanze sull'argomento sono poche (pesa come una stanza alla velocità generale).
- **Esercizi**: una velocità a parte (minuti reali ÷ stimati, media mobile), e una per l'**autocorrezione** (tempo usato ÷ tempo concesso; parte da 0,5).
- **Quanto conta una stanza** per queste velocità lo decide lo studente con uno switch (§5.9).
- Nel dettaglio del world ogni argomento mostra i suoi tempi alla velocità attuale (es. `9'/pag 16'/es`).

### 3.5 Platino e Dead God

Un world (o una partita rapida) ha due traguardi, con due barre separate:

- **Platino**: la teoria e il **set essenziale** di esercizi e quesiti degli argomenti ancora nelle run, che il Demiurgo sceglie in verifica (ogni capacità allenata da 1-2 elementi, difficoltà variata, quesiti d'esame rappresentativi; di solito il 20-35%) e che l'app completa quando ci sono i tipi (§14.1): prima almeno un esercizio per ogni tipo, scelto tra quelli che coprono più capacità ancora scoperte, poi almeno uno per ogni capacità rimasta scoperta, più la sfida al Demiurgo vinta (§6). Tutti i diamanti (§3.6) sono il platino, tranne la sfida. Nei world senza set essenziale conta ogni capacità allenata (un esercizio giusto che la allena; se nessuno la allena, basta la teoria).
- **Dead God**: l'unico traguardo che conta i non essenziali: ogni pagina, esercizio e quesito in scope, anche degli argomenti tolti dalle run, più la sfida vinta.

Per la teoria contano le pagine lette. Il materiale AGGIUNTO dall'AI non conta per nessuna barra.

**Quanto manca** (al platino; nel riquadro Progressi con accanto "tra N giorni, il gg/mm", rosso se dopo l'esame; per esteso in Stats): le ore, in una barra con un colore per parte (teoria, esercizi con la loro autocorrezione, prova finale); quanti piani di run mancano circa (un piano sono ~170 minuti di stanze più l'autocorrezione); quanto studiare al giorno, in ore e in piani, per arrivarci prima dell'esame; e quando ci si arriva al ritmo di adesso (§13.1), confrontato con la data d'esame. Usa le velocità misurate, non le stime grezze: la teoria che resta alla velocità dell'argomento; il set essenziale non ancora giusto alla velocità sugli esercizi più la sua autocorrezione, moltiplicato per i tentativi attesi (1 diviso la padronanza media delle sue capacità già provate, tra 0,35 e 1); la durata della prova finale se è già scritta. Finché le stanze di calibrazione non sono fatte lo dice: la stima è ancora grezza.

### 3.6 Il modello delle conoscenze

L'app sa, argomento per argomento e capacità per capacità, cosa lo studente sa e quanto bene, e adatta ciò che viene dopo.

- **Barre di un argomento**: *teoria* (pagine lette), *esercizi* (il suo set essenziale fatto giusto) e *tutto*. Le barre, e il platino, **non scendono**: un esercizio fatto giusto una volta resta contato anche se poi si sbaglia (l'ultimo esito serve solo al ripasso a intervalli e alla scelta degli esercizi); scendono solo eliminando stanze o ritoccando a mano. Un esercizio appartiene a un argomento solo, quello del suo **tipo** (§14.1); i world non ancora aggiornati usano il più avanzato tra i prerequisiti che allena. **Stelline**, piccole e a triangolo: una con una barra (teoria o esercizi) al 100%, due con tutto al 100%; la **terza**: passate 24 ore dalla seconda stellina, basta completare un *Ripassa teoria* (RIPASSATA su tutte le pagine, anche in più volte) e superare un *Ripassa esercizi*; i ripassi di prima contano per RIPASSATA ma non per la stellina, e il pannello dice da quando valgono. Con tre stelline si sblocca **Sfida il Padrone**: superarlo trasforma le stelline in un **diamante**, che resta. Superare il Test del Padrone da *Completa ora* dà una **corona** accanto all'icona, con o senza stelline; il diamante resta ottenibile e la toglie. Tutto si rifà dalle schede: ogni scheda di sessione dice se è un ripasso e su che argomento, e quella del Padrone se viene da Sfida il Padrone.
- **Stato di un argomento**: *studiato* nelle stanze di teoria (almeno l'**80%** delle sue pagine, con i prerequisiti studiati); *Padrone*: vale come studiato, e con lo switch spento (è così che parte) l'argomento esce dalle run e dal platino, non dal Dead God; *da ripassare* (sotto).
- **Test del Padrone**: una simulazione d'esame in trentesimi, fuori dalle run, come l'Enigmista, senza limite di durata (quella degli esercizi scelti), si supera con 18. Lo compone il Padrone, un'entità del Demiurgo che misura soltanto, e lavora **solo sul set essenziale** dell'argomento: è quello che va padroneggiato quando all'esame manca poco. Sceglie gli esempi da mostrare con la soluzione (uno per tipo, il più rappresentativo; con meno di 4 tipi un secondo per tipo, se nel tipo ne resta uno per il test) e il test, con il resto del set essenziale, almeno un esercizio per tipo. Come sono andati prima non conta: mostrarli non cambia il loro stato. Un tipo i cui esercizi essenziali sono finiti tutti negli esempi lo copre il Demiurgo, scrivendo in sottofondo un esercizio simile, con dati diversi (AGGIUNTO, non conta per le barre). L'app tiene solo gli esercizi che esistono e aggiunge il preferito per ogni tipo che manca. Superarlo rende Padroni; gli esercizi giusti valgono per le barre, i non essenziali per il Dead God. Score: i minuti, con il bonus dell'Enigmista se promossi. Si può rifare anche da Padroni, ogni volta con un test nuovo. Si affronta con **Sfida il Padrone** (un tasto suo, attivo con la terza stellina; superato vale il diamante) o con Completa ora (vale la corona). A Tutto 100% la *Run su argomento* si oscura: non c'è più niente da platinare.
- **Completa ora**: per chi l'argomento lo sa già. Tre schede, SUNTO, ESERCIZI e TEST, con CONTINUA in fondo per andare avanti e le schede già viste per tornare indietro: il **sunto** della teoria scritto dal Demiurgo, poco più verboso di un formulario; **gli esercizi del set essenziale**, uno per tipo, con la soluzione, scelti dal Padrone insieme al test e visibili appena scelti, che non contano come fatti; il **Test del Padrone**. Sunto, esempi e test si preparano in sottofondo mentre si legge. Restano in `worlds/<nome>/master/<argomento>/`, con la schermata a cui si è arrivati: si riprende da lì. Il sunto e gli esercizi mostrati non contano come studio; non cambiano le barre. Superato il test, il tasto diventa **CONSULTA SUNTO**: sunto ed esercizi mostrati, da rileggere, senza test.
- **Sessioni di studio**: dal pannello di un argomento (barre, poi la tabella con minuti a pagina, a esercizio e quanto manca, effettivi e con la distrazione), fuori dalle run e senza i blocchi dei prerequisiti. *Studia argomento*: le pagine non lette, un cronometro e un tasto per segnare ogni pagina letta, sbiadito finché non si è segnata la precedente; solo quelle segnate contano. *Studia argomento* sparisce quando tutte le pagine sono lette. *Ripassa teoria* c'è sempre (spento finché non si è letta una pagina): le pagine già lette, ognuna con RIPASSATA ? che segnata dice quante volte la si è ripassata (RIPASSATA 1, 2...); non conta per la velocità di lettura. È l'unico modo di rileggere: le stanze di teoria delle run non passano mai su pagine già lette. *Esercitati*: il prossimo esercizio essenziale, con l'autocorrezione; a set essenziale finito diventa *Ripassa esercizi* (i non essenziali, poi quelli scritti dal Demiurgo; finiti, ne scrive altri; le barre non cambiano). Alla fine si dice quanto ci si è distratti, da 0 a 5 con i mezzi pallini: **score** = minuti reali, al più il doppio della stima, con il 10% in meno ogni mezzo pallino. Niente cuori, token, coins o drop. La distrazione si salva nella scheda e non tocca le velocità: restano loro a mostrare la distrazione nel tempo. Si può uscire senza salvare, e chiudere l'app non costa niente: i tempi si fermano.
- **Padronanza** di ogni capacità: media mobile degli esiti degli esercizi (ogni esito pesa il 40%; parte da 0,5, "non si sa"). Di ogni esercizio restano tentativi, giusti di fila e ultima volta.
- **Scelta degli esercizi** per una stanza (solo quelli sbloccati: tutti gli argomenti richiesti studiati), in ordine di priorità: *ripasso a intervalli* (uno sbagliato torna dopo un giorno, prima dei nuovi; uno giusto dopo 3, 7, 21, 60 giorni); *peso d'esame* (quanto le sue capacità escono nelle prove del professore); *debolezza* (prima le capacità dove si va peggio); *difficoltà adatta* alla padronanza; lo stile d'esame (quesiti ed esercizi AGGIUNTI) pesa un po' di più.
- **Rete di sicurezza**: se gli esercizi di un argomento studiato vanno male (almeno 3 tentativi, padronanza sotto 0,4), l'argomento diventa *da ripassare* (una R accanto al titolo) e lo studente viene avvisato: si rilegge con *Ripassa teoria*. Finito il ripasso le capacità dell'argomento ripartono da capo.
- **Esercizi che mancano**: se un argomento appena studiato non ha esercizi che si possano fare adesso, a fine stanza il Demiurgo ne scrive (una volta per argomento, al più 3 argomenti per volta) usando solo argomenti già studiati. **Lacune automatiche**: se una capacità che esce all'esame resta debole e non ha più esercizi nuovi, il Demiurgo ne scrive in stile esame da solo, al più una volta al giorno. In entrambi i casi il world si ricarica anche a run aperta, e gli esercizi, etichettati AGGIUNTO, escono nelle stanze successive. Dal dettaglio del world *Colma le lacune* fa lo stesso a richiesta, sulle lacune trovate in verifica (fino a 8 esercizi per lotto).

### 3.7 Storico e registro delle stanze

Ogni stanza completata, di ogni tipo, è una **scheda** in `worlds/<nome>/history/`: run, pagine lette, esito di ogni esercizio, tempi, stima, quanto conta per le velocità, score e token. I progressi e le velocità si rifanno dalle schede con la stessa funzione che li aggiorna durante il gioco, quindi non si scrivono mai a mano e non possono divergere.

- **Eliminare**: di una run si eliminano una o più stanze, dallo Storico o da *Gestisci run*, oppure la run intera, solo da *Gestisci run*. Le schede vanno nel cestino e il registro le ignora: spariscono pagine, esiti, padronanza, velocità, tempo studiato, score e token di quelle stanze. Dello score e dei token incassati dalla run si toglie la parte della stanza; lo score può andare sotto zero se è già stato speso. Non si elimina niente della run in corso.
- **Cestino** (in *Gestisci run*, §15): due schede, *Run* (le run eliminate) e *Stanze singole* (raggruppate per run; non ci sono quelle di una run eliminata per intero). Se si eliminano tutte le stanze di una run, la run diventa eliminata e si recupera solo intera. Recuperare rimette tutto. *Elimina per sempre* e *Svuota il cestino* (con conferma) tolgono schede, allegati e righe del log, senza tracce.
- **Ritocchi a mano** (Monitoraggio > Progressi): valgono sopra le schede finché una stanza non rifà quella pagina o quell'esercizio.

Dal dettaglio del world lo Storico ha tre schede. *Teoria*: le stanze di teoria delle run e le sessioni di studio, ognuna con il tempo reale rispetto a quello stimato, la distrazione, la velocità di lettura usata per la stima e quella dopo, e quanto conta per le velocità (si cambia anche da qui). *Esercizi*: tutti gli esercizi del world; per argomento o per fonte, in ogni gruppo prima il set essenziale, poi gli altri sbiaditi, poi quelli scritti dall'AI; *Solo set essenziale* lascia solo quelli. Ogni esercizio mostra i suoi tentativi, dal più recente: se ne sceglie uno e lo si rivede con le risposte date, e da lì si elimina la stanza. Cliccare il nome di un esercizio in un esame lo apre qui. *Esami*, divisi in BOSS (fine piano), PADRONE, ENIGMISTA (fine run e partita rapida) e DEMIURGO (la sfida, più la prova già scritta e non ancora fatta). In ogni scheda, e in ogni categoria degli esami, le voci si ordinano **per data** (raggruppate per giornata, dalla più recente, la prima aperta), **per argomento** (quello della sessione o del ripasso, delle pagine o della maggior parte degli esercizi; le prove finali sono su tutti) o **per fonte**. Ogni scheda si rivede sui fogli, come nella stanza. Eliminare la prova pronta fa scrivere una prova nuova alla prossima evocazione.

### 3.8 Materiale di carta

- **Cosa fotografare**: l'indice del libro; tutte le pagine di esercizi, e delle soluzioni se ci sono; formulari e riepiloghi. Il resto si dà come sempre. Niente "pagine campione": la densità di una pagina non segue nessuna regola.
- Le foto (jpg, png, heic) si classificano (indice, esercizi, soluzioni, formulario, riepilogo, teoria, esame, appunti), si raggruppano per libro e tipo in ordine di pagina stampata e diventano un PDF per gruppo. Da lì sono materiale come gli altri.
- **Teoria sul libro**: dall'indice il Demiurgo ricava la mappa delle pagine stampate. Le stanze di teoria dicono "Leggi sul libro fino a pagina N"; il resto non cambia. I primi tempi vengono dal numero di pagine e dalla difficoltà dell'argomento, poi la calibrazione li adatta.
- Gli esercizi dalle foto si trascrivono come quelli dei PDF; dove mancano le soluzioni le scrive il Demiurgo. In verifica segnala come lacuna anche lo *stile* (capacità d'esame allenate solo da esercizi da libro diversi da come le chiede il professore).

## 4. Run

Una run è una sessione di studio su un world, casuale come una partita di Isaac: non si sa in anticipo a che pagina si arriverà o quanti esercizi si faranno.

### 4.1 Struttura e seed

- La run è fatta di **piani**; ogni piano è una mappa a nodi che termina con un boss. Il numero di piani lo sceglie il giocatore (1-4, con la stima delle ore: circa 2,6 per piano). Dopo l'ultimo boss la run è finita e lo score viene incassato.
- Ogni run ha un **seed** (mostrato a schermo) da cui derivano mappa, tipi di stanza, fattori casuali dei tempi nascosti e drop. Il contenuto dipende anche dal progresso nel world: lo stesso seed non ripete le stesse pagine.

### 4.2 Mappa

Mappa a nodi con bivi, nello stile di *Slay the Spire*: si vede il percorso e si sceglie dove andare.

| Nodo | Contenuto |
|---|---|
| **Nemico** | Stanza di studio (§5); il tipo si scopre entrando, a meno di avere la Mappa |
| **Boss** | Prova d'esame sullo scope studiato (§5.5) |
| **Break room** | Unico posto dove spendere token (§8) |
| **Shop** | Item, pickup, batterie, token, score e contenitori in cambio di coins (§9.5) |
| **Tesoro** | Scelta di un item |
| **Bedroom** | Un letto, da usare una volta: un sonno gratis di 5 minuti (una pausa: Pace eterna la raddoppia) o un token. Dal terzo strato, con la frequenza della sala giochi; vale quanto un evento nei bivi |
| **Evento** | Scena con scelte (§11.1) |
| **Sala giochi** | Azzardo e mendicanti (§11.3) |
| **Diavolo** | Patti (§10.3) |
| **Angel room** | Non è sulla mappa: può apparire dopo il boss, secondo i danni presi nel piano (§10.4) |
| **Secret room** | Non è sulla mappa: la porta si apre da certi eventi (§10.5) |

Ogni piano ha 10 strati da sinistra a destra: una sola stanza di partenza (di calibrazione, §5.8), 2 o 3 **strade** che non si toccano fino alla break room finale, poi il boss. Dentro una strada ci può essere un **rombo** (un bivio che si richiude dopo 2-3 nodi). Chi sceglie la strada facile non può raggiungere i premi di quella difficile.

- **Ogni strada costa e vale qualcosa.** Costo: lo studio (stanza 1, stanza grande 2). Valore: tesoro 2; shop, diavolo e sala giochi 1,5; evento e break room 1; stanza grande 3 (è un'élite, §5.6); stanza normale 0,5. A ogni bivio le alternative che chiedono lo stesso studio valgono uguale (scarto al più 0,5) e non sono la stessa cosa; se una chiede più studio dà almeno 0,75 di valore in più per ogni stanza in più.
- **Su ogni percorso**: 5 o 6 stanze nemico, al più l'equivalente di 8 stanze normali (le grandi contano doppio), una break room almeno ogni 3 stanze, un solo shop; niente due pause, due tesori o due sale giochi di fila. L'ultimo nodo di ogni strada, prima della break room comune, è il suo premio (tesoro, shop, evento, sala giochi, diavolo). In ogni piano c'è almeno uno shop.
- **I piani crescono.** Il primo: 2 strade, nessun rombo, niente diavolo, poche élite e poco hardcore. Poi 2-3 strade e un rombo, dal quarto piano 3 strade e 2 rombi; tesori, sale giochi, diavoli, élite e hardcore aumentano di piano in piano. Nella partita rapida il conto continua sui piani aggiunti.
- I tipi si sistemano con una ricerca locale dal seed che toglie le violazioni di queste regole; i test controllano che non ne restino.
- **Tipo di una stanza nemico**: con teoria ed esercizi disponibili, metà teoria, un quarto esercizi a tempo, un quarto a vite. Il boss è a tempo o a vite alla pari (l'Enigmista di fine run sempre a tempo).
- **Sfida il Demiurgo, le due prove**: il tasto chiede quale prova affrontare, con le stesse regole e lo stesso premio. *Prova del Demiurgo*: la scrive lui (se è già pronta si comincia subito). *Prova reale*: uno scritto vero della libreria, dal più recente tra quelli non ancora fatti (fatti tutti, si ricomincia); si conta dallo Storico, quindi eliminando una sfida quella prova torna disponibile. Valgono solo gli scritti interi, con ogni quesito trascritto e con la soluzione: niente esoneri né compiti con un esercizio mancante. Si mostrano i testi dei quesiti, non il PDF originale, che spesso ha le soluzioni nelle stesse pagine. La durata la sceglie lo studente: parte da 2:30 e si cambia a passi di 15 minuti, da 30 minuti a 5 ore. I punti vengono dai PDF e stanno in `prove_reali.json` nel world, che segna anche i compiti a cui manca un esercizio (quelli non si propongono): se il compito non li riporta, 30 divisi come per l'Enigmista. Un compito da più di 30 punti ha il voto nei punti stessi, fino a 30; gli altri in proporzione. Il file si scrive a parte perché il Demiurgo può riscrivere `world.json`; un world nuovo non lo ha, finché non si rifà la passata sui suoi PDF.
- **Run rapida**: dal tasto accanto a *Inizia run* si scelgono le stanze con uno slider, da 1 a 10. Il percorso è dritto, senza boss, con una break room ogni 3 stanze (mai in fondo), e la run finisce con l'ultima stanza o con il materiale; niente victory lap. Il materiale è quello di una run normale di tutto il world, con gli stessi switch e gli stessi premi.
- **La distrazione**: alla fine di ogni stanza (teoria, lettura, esercizi dopo l'autocorrezione, boss, Enigmista, sessioni, Test del Padrone; non la sfida al Demiurgo) si chiede quanto ci si è distratti, da 0 a 5 pallini a mezzi, prima dei premi e con il tempo fermo. I pallini partono sbiaditi su una previsione (a metà tra la distrazione media e il tempo rispetto alla stima effettiva; nelle prime 3 risposte solo la media); si conferma solo con un clic. Ogni mezzo pallino è il 9% del tempo: a 5 pallini il 90%. Le velocità si calcolano sul **tempo effettivo** (netto), e la stanza pesa di meno quanto più ci si è distratti. Una stanza completata ha richiesto almeno metà della stima effettiva: se il netto scende sotto, si usa quel minimo e la stanza non sposta le velocità. Le stanze di prima valgono 0 pallini, e ogni stanza si può correggere da Rates.
- **Non ho studiato davvero**: compare a 5 pallini (non nelle prove con un voto). Non si salva niente: pagine ed esercizi restano com'erano anche se svolti, niente premi né velocità, e la stanza non compare in Storico, Rates e Gestisci run. Resta il tempo, tutto distrazione.
- **Due tempi per ogni previsione**: il tempo effettivo e, più tenue, quello mantenendo la **distrazione media** (pesata sui minuti, sugli ultimi 5 giorni come il ritmo). La data "tra N giorni" e l'inflazione usano il secondo, le prove d'esame restano un tempo concesso. Il tempo da battere segue la stima con la distrazione, così distrarsi non costa cuori in più; le stanze hardcore usano il più stretto tra la stima effettiva e quella con la distrazione meno il 30%. In Stats: tempo nel world, studio effettivo, tempo a distrarsi.
- **Gli switch della run**, sulla mappa, l'uno esclude l'altro; restano nei salvataggi e nel victory lap. Il tipo di una stanza si decide entrandoci, quindi un cambio vale da subito per tutte le stanze dopo (quella in corso resta com'è, e la fila di stanze della run su argomento si rifà). I nodi non dicono niente, se non si ha la Mappa. Con uno dei due **non escono esami**: né boss con gli esercizi né Enigmista; i piani e le run si chiudono con un **boss di teoria** (di lettura, se la teoria è finita), con i premi di un boss.
- **Solo teoria**: niente esercizi; finita la teoria finisce la run. Senza teoria da leggere non si accende.
- **Esercizi in sola lettura**: le stanze di esercizi diventano **Lettura esercizi**: gli esercizi uno sotto l'altro con le soluzioni già aperte, come nel sunto di Completa ora, e un tasto per andare avanti, senza autocorrezione. Mai fatto, giusto e sbagliato non cambiano, né barre o platino: resta solo il segno *letto*, che lo Storico mostra sugli esercizi mai provati e che fa scegliere prima quelli non letti. Il tempo conta come studio, con score e token come una stanza di teoria. La stima è un quarto dei minuti dell'esercizio per la **velocità di lettura esercizi**, misurata a parte, con CONTA, POCO o NO, senza toccare le altre. Finiti la teoria e gli esercizi ancora da fare, tutti letti, la run finisce.
- **Hardcore** (§5.7): un modificatore estratto alla generazione, dal 7% del primo piano al 18% delle stanze nemico (boss dal 12% al 30%).
- **Icone**: stanza nemico = teschio (più grande se grande), boss = teschio con le corna, shop = $, evento = ?, break room = falò, diavolo, scrigno, dado. Una stanza hardcore rivelata ha una corona di spuntoni; se il tipo è rivelato, sotto il nodo c'è scritto "teoria", "a tempo" o "a vite" e il teschio ha negli occhi due libri, due orologi o due cuori.

### 4.3 Fine run, victory lap, abbandono

- **Run finita**: lo score della run viene incassato.
- **Victory lap**: a run finita si può ripartire subito **tenendo oggetti, coins e pickup**. Ogni lap alza la difficoltà: obiettivi più grandi del 15% per lap e margine di tempo più stretto.
- **Abbandono**: a metà run **si perde tutto** lo score della run, compresa la parte bloccata (§7), e i token guadagnati e non spesi. Contano solo le stanze completate: il tempo di quella in corso non è studio. In **modalità debug** la run si scarta: non conta come persa e tornano progressi, velocità, tempo studiato e storico di quando è partita.
- **Uscita prima di cominciare**: finché nessun nodo è stato scelto, al posto di *Abbandona* c'è *Esci dalla run*: la run si chiude come se non fosse partita, senza contare come persa. Non vale per i victory lap né per la sfida al Demiurgo.

### 4.4 Uscita di emergenza

- Pausa gratuita che congela tutti i timer, per **5 minuti**: allo scadere suona l'allarme (§4.5).
- Al più **3 di fila** senza una stanza completata in mezzo; il tasto dice quante ne restano e a 0/3 si spegne. Una stanza completata le ricarica.
- **Extra app**: con l'app chiusa o caduta, il computer spento, in stop, con il coperchio chiuso o lo schermo spento o bloccato, **tutti i timer e i cronometri sono fermi** (stanza, tra le stanze, break, uscita di emergenza, autocorrezione, allarme) e corre solo il timer **extra app**, che si somma per tutta la run: a **5 minuti in tutto** la run è persa (nella partita rapida, il piano; il piano riprovato riparte da zero). Non usa le uscite di emergenza. Comincia all'ultimo segno di vita dell'app (salvato ogni 5 secondi); al ritorno un avviso dice «Ti rimangono m:ss fuori dall'app», anche sopra i serpenti. Sotto i serpenti resta fermo tutto: i tempi dell'allarme, la frase aperta con le lettere già scritte, il conto del volume. Sotto i 10 secondi non conta. Su macOS lo schermo spento o bloccato si riconosce anche se il sistema tiene l'app in vita; altrove vale il salto nel tempo al risveglio.
- **Al ritorno tutto riprende com'era**: la run e ciò che si stava facendo nella stanza (pagina del PDF, esercizio aperto, risposte, appunti, autocorrezione già segnata).

### 4.5 Tempo tra le stanze e allarme

Tra una stanza e l'altra ci sono **5 minuti** per decidere che percorso prendere, dall'uscita dalla stanza all'ingresso nella successiva o all'inizio di un break: sulla mappa c'è solo il conto alla rovescia.

Un timer che scade (tra le stanze, break, uscita di emergenza) **non toglie niente**: né score, né cuori, né la run. Fa partire l'**allarme**:

- **Subito**: un suono fortissimo e fastidioso, in loop, al massimo qualunque sia il volume scelto nei Settings. Nel primo minuto c'è solo lui e il gioco si usa: andare avanti (entrare in una stanza, tornare dal break, riprendere dall'emergenza) lo fa tacere.
- **Volume tolto**: se l'app vede il volume di sistema muto o a zero parte un conto di **5 secondi**, che va avanti finché il volume non torna; a zero la run è persa. Rimesso il volume, la volta dopo riparte da 5.
- **Dopo 1 minuto** arrivano i **serpenti**: entrano dai bordi, si muovono in diagonale ondeggiando e intrecciandosi, e in pochi secondi coprono tutto lo schermo con un disegno psichedelico luminosissimo. Sotto non si può fare altro. Uno di loro trascina la scritta **«cliccami»**: cliccata, chiede di scrivere *Ho finito il Brainrotting* (maiuscole e minuscole contano); le lettere si accendono man mano, un errore le fa lampeggiare tutte di rosso e si ricomincia. Finita la frase l'allarme è spento.
- **Dopo un tempo a caso tra 1 e 5 minuti dai serpenti** compare **«sei ancora qui? premi il tasto X»** (una lettera o una cifra a caso): piccola e bianca, compare piano, resta nitida, scompare piano e ricompare subito in un altro punto, senza pause. Il tasto giusto spegne l'allarme; uno sbagliato la fa vibrare e al **terzo errore la run è persa**; passati **30 secondi** dalla comparsa senza il tasto giusto, anche. Mentre si scrive la frase la scritta aspetta; la frase senza un tasto per 5 secondi sparisce e torna «cliccami».
- **Spento l'allarme** si torna dov'era, con **1 minuto** per andare avanti (un avviso in alto lo conta): tra le stanze entrare in una stanza, nel break tornare allo studio, nell'emergenza riprendere. Scaduto anche quello, la run è persa.

### 4.6 Partita rapida

Per quando il materiale è poco o si vuole fare un solo capitolo senza creare un world.

- Si carica il materiale; l'Enigmista (§14) lo elabora come per un world, senza dati d'esame e senza world permanente. Si può dare una **data obiettivo** (entro quando finirla): con la data pesa sull'inflazione come un world con l'esame.
- È **un'unica grande run** che va avanti finché c'è materiale. **Checkpoint a fine piano**: lo score del piano viene incassato, i token passano al profilo e si può salvare e uscire; alla ripresa si riparte dal piano successivo con oggetti e cuori del checkpoint. Abbandonare a metà piano perde solo lo score di quel piano.
- Il boss finale è **l'Enigmista** (§6), come nelle run dei world, ma su un piano tutto suo: finito il materiale (tutta la teoria letta e ogni esercizio fatto giusto almeno una volta), la run porta a lui con un checkpoint, ed è l'ultima stanza. Superarlo (18) vale il platino della partita rapida; bocciati, la prossima partita va dritta da lui. Non c'è una sfida a parte come quella al Demiurgo.
- **Run su argomento**: dal pannello di un argomento di un world, una partita rapida con ciò che serve per platinarlo e niente altro: le sue pagine non lette e i suoi esercizi essenziali non ancora giusti, senza i blocchi dei prerequisiti. Non chiama mai il Demiurgo, quindi funziona senza Claude Code. Dura finché c'è materiale, con i checkpoint a ogni piano, e si può salvare e riprendere da lì. Ogni esercizio esce una volta per run: quelli sbagliati tornano nella prossima. La **mappa** è una fila di stanze quanto il materiale che resta (con le velocità di adesso): la prima normale; poi, se restano almeno 45 minuti e degli esercizi, un **boss** (un boss normale: dà barre e score, non il titolo di Padrone, e chiude il piano), dopo il boss un'altra normale e si ripete; se non basta per un boss, un'ultima normale. Poco materiale: una stanza sola. La mappa si rifà dopo ogni stanza e a ogni piano ripreso, con il materiale vero; dopo la terza stanza, e ogni tre, c'è una **break room**, se vengono altre stanze. Se restano solo pagine non ci sono boss. A barra Tutto piena la Run su argomento si oscura.
- **Sola teoria**: se il materiale non ha esercizi in scope, l'Enigmista **plasma** lui esercizi e domande di comprensione su misura per le pagine (§14.1). Contano per il platino e il Dead God e hanno l'etichetta ENIGMISTA.

## 5. Stanze di studio

Ogni stanza inizia entrando e finisce con **Cleared room** (o la conferma delle risposte), disponibile dopo il primo minuto. Al clear partono i coriandoli, la fanfara e il riepilogo (§9).

### 5.1 Teoria

- Obiettivo "arriva a pagina X" (§3.3), nel PDF dentro l'app o sul libro di carta. Nel PDF dentro l'app i collegamenti funzionano: quelli interni (l'indice, i rimandi) portano al punto giusto e TORNA riporta dov'eri; fuori dal documento si aprono solo pagine web e posta, nel browser.
- Timer nascosto (§5.8). Score: i minuti reali.
- A sinistra obiettivo, cronometro, *Cleared room*, uscite; a destra il PDF alla prima pagina della stanza, con le pagine dell'obiettivo in una cornice dorata sottile, l'etichetta INIZIO in alto sulla prima e FINE in basso sull'ultima, e i tasti INIZIO (la prima pagina in cima) e FINE (la fine dell'obiettivo a metà vista).

### 5.2 Esercizi a tempo

- Gli esercizi si fanno **nell'app**, sulla trascrizione: testo comune e parti, un esercizio alla volta. Le parti vero/falso hanno i tasti **Vero** e **Falso**; le aperte si svolgono sul quaderno, e nell'app si dice **La so** o **Non la so**, volendo con un appunto. *Vai al capitolo* apre accanto la teoria dell'esercizio (anche a tutto schermo): la colonna di sinistra sparisce ed esercizio e teoria si dividono tutta la larghezza; un tasto per ognuno dei suoi argomenti porta all'inizio di quell'argomento (i tasti si stringono e vanno a capo per starci tutti). Se l'esercizio ha un grafico, *Genera grafico* mostra il ritaglio dell'originale accanto al disegno rifatto in TikZ dall'AI.
- Se gli esercizi non sono trascritti, l'app compone un PDF con le loro pagine originali, e un secondo con le soluzioni.
- La stanza si riempie con i minuti che ci mette lo studente (stima per la velocità sugli esercizi): chi è più lento fa meno esercizi. Timer nascosto e cuori come nella teoria.
- Score: i minuti reali. **Bonus**: metà dei minuti, in proporzione alle parti azzeccate (anche degli esercizi non giusti del tutto).

### 5.3 Esercizi a vite

- **Nessun timer.** Ogni esercizio sbagliato costa mezzo cuore (un cuore intero se hardcore), alla conferma dell'autocorrezione.
- Score: minuti ÷ esercizi, incassati **per ogni esercizio giusto**; oltre 1,5 × il tempo stimato i minuti non contano più. Senza errori, bonus del 50%.

### 5.4 Autocorrezione

**Conferma risposte** ferma il tempo e apre la correzione. I vero/falso si correggono da soli. Delle aperte si autocorreggono sulla soluzione **solo quelle a cui si è detto *La so***: un vero/falso senza risposta, un'aperta con *Non la so* o senza risposta contano come sbagliati e non si cambiano. Un esercizio è giusto se tutte le sue parti lo sono. Sul PDF si segna giusto o sbagliato per esercizio.

- Serve a **capire** le soluzioni, non a correre: c'è un tempo largo, senza conto alla rovescia ("ancora ~20 min"): 5 minuti per orientarsi più, per ogni esercizio, 5 minuti per ogni vero/falso e 8 per ogni aperta (almeno 5), o 12 se si correggono le pagine originali. Oltre, lo score della stanza cala piano, al massimo di un quarto (al triplo del tempo). Non costa cuori.
- **Conta come studio**: i cronometri continuano per il tempo che di solito serve a correggere (tempo largo × velocità di correzione × 1,25), poi si fermano e la colonna lo dice. Le pause non contano.
- Anche in autocorrezione ci si può fermare (uscite, megatoken, pranzo e cena): il tempo per correggere resta fermo.
- I fogli delle soluzioni e la vista a colpo d'occhio sono descritti in §15.2.

### 5.5 Boss di fine piano

- Prova d'esame sullo scope studiato: i quesiti d'esame del world, scelti come gli esercizi.
- **A tempo** o **a vite** alla pari, e a volte hardcore. Bonus di score del 25%, cassa più probabile.
- Con danni nella stanza del boss l'angel room non appare (§10.4).
- **L'Enigmista di fine run**: nelle run da due piani in su il boss dell'ultimo piano (nella partita rapida, il boss del piano finale) è una **simulazione d'esame** dentro l'app, sempre a tempo. Il tempo della consegna si vede dall'inizio; si può consegnare prima; allo scadere suona la sveglia e non si risponde più. L'autocorrezione dà un **voto in trentesimi**: 30 punti divisi tra i quesiti in proporzione al tempo stimato, e di ogni quesito vale la parte azzeccata. **Bocciati** (sotto il 18): niente token, coins, drop o bonus; restano i minuti di studio, che vanno ai token successivi. **Promossi**, i premi salgono con il voto: i token del boss da 1 (18) a 3 (30), coins e probabilità di contenitori e megatoken da metà (18) a una volta e mezzo (30), il bonus di score dal 25% al 100% dei minuti; con 30 la cassa è assicurata. Il riepilogo dice PROMOSSO, BOCCIATO o 30 E LODE, con il voto; suono allegro se promossi, triste se bocciati.

### 5.6 Taglia

Le stanze nemico sono **normali** (15-25 minuti) o **grandi** (30-45; il boss 45-60). La stanza grande è un'**élite**: dà una cassa in più, e sulla mappa lo dice.

### 5.7 Hardcore

Un modificatore casuale su stanze nemico e boss (§4.2):

- **Teoria ed esercizi a tempo**: il tempo nascosto è il 30% più corto.
- **Esercizi a vite**: ogni errore costa un cuore intero.
- **Premio**: +50% dello score della stanza.
- Entrando, accanto al titolo compare l'etichetta rossa **HARDCORE** (passandoci sopra si leggono le regole). Sulla mappa si vede con la Mappa o dopo l'evento della planimetria.

### 5.8 Tempo nascosto

Il giocatore vede il tempo trascorso ma **non il limite**:

```
tempo nascosto = minuti stimati dell'obiettivo × velocità personale (§3.4) × fattore casuale dal seed (0,95 – 1,40)
```

In media il 17% in più della stima, così il tempo si batte in circa 3 stanze su 4. Le prime 3 stanze di teoria di ogni world sono di **calibrazione**: 1,4 volte la stima, e lo dicono. Hardcore lo accorcia del 30%, l'Occhio del diavolo lo allunga del 15%, ogni victory lap lo stringe del 5% (fino al 20%). Il limite si rivela al primo mezzo cuore perso (o con la Clessidra e l'Occhio del diavolo); al Cleared room si vede sempre qual era.

### 5.9 Quanto conta una stanza

Uno switch accanto al cartellino della stanza (o nella barra in alto, se la finestra è stretta), anche in autocorrezione e di nuovo nel riepilogo di fine stanza, dice quanto la stanza conta per le velocità personali (§3.4): CONTA (per intero), POCO (15%), NO (niente). Ripassa teoria parte da NO: si legge di corsa. Dal riepilogo la scelta si cambia a posteriori e le velocità si ricalcolano. Il tempo studiato conta sempre, per score, cronometri e ritmo.

## 6. Il boss finale: la sfida al Demiurgo

Il boss finale di un world è **il Demiurgo di quella materia**: l'AI che ha costruito il world si presenta in persona, e batterlo significa essere più bravi di lei in quella materia. È l'ultimo passo per il platino, e si può riaffrontare. La partita rapida non ce l'ha: il suo boss finale è l'Enigmista, dentro la run.

- **Non è una run**: è una simulazione d'esame a parte, di una stanza sola, senza cuori, coins, chiavi, bombe o oggetti (la barra mostra solo score, token, megatoken e i cronometri). Si lancia dal dettaglio del world con **SFIDA IL DEMIURGO** (icona: l'occhio dell'architetto in un triangolo d'oro; l'Enigmista è un giullare mascherato, verde).
- **Sblocco**: all'**80%** del platino; prima il tasto c'è, spento, con la percentuale che manca.
- **Evocazione**: il primo SFIDA fa scrivere al Demiurgo la sua prova in LaTeX (5 esercizi, 30 punti, 150 minuti) con le soluzioni complete, ispirandosi alle prove originali della libreria. L'app la compila con TeX; se non compila, il Demiurgo corregge il proprio LaTeX leggendo il log (fino a due volte). La prova resta in `worlds/<nome>/boss/`. Finché non è stata evocata, il debug usa una **prova finta** con i quesiti del world.
- **La prova**: il tempo che resta, grande, con una barra; gli esercizi con i loro punti; accanto la prova, nel PDF o nell'interfaccia dell'app (tasto APP | PDF). Si può consegnare prima (CONSEGNA ORA); allo scadere suona la sveglia e la prova si consegna da sola.
- **Consegna**: lo studente svolge la prova sul quaderno, poi fotografa o scansiona i fogli e li carica (foto o PDF, dalla finestra di sistema o trascinandoli). Il Demiurgo **corregge l'elaborato** come un docente severo ma giusto, con le sue soluzioni: punti per esercizio (anche mezzi), un commento per ognuno e un giudizio finale; un elaborato che non c'entra vale 0. Il voto è la somma dei punti. Si può ricaricare l'elaborato se una foto era illeggibile. A chi corregge arrivano solo i quesiti usati, non le pagine delle fonti. Gli elaborati restano in `boss/consegne/`.
- **Da soli**: senza Claude Code (o a scelta, CORREGGO DA SOLO) ci si corregge esercizio per esercizio: nell'app ogni parte con GIUSTA / HO SBAGLIATO (quelle non segnate giuste contano come sbagliate), sul PDF i punti di ogni quesito a mezzi punti. Il voto si vede man mano; da qui si torna alla consegna con *< CONSEGNA*.
- **Vittoria**: voto almeno pari al voto obiettivo del world (18 se non indicato). Vinta: platino, score doppio sui minuti della prova, 5 token e un megatoken. Persa: restano i minuti di studio. Alla fine compare **HAI VINTO!** o **HAI PERSO!**, con un jingle allegro e i coriandoli, o un trombone triste.

## 7. Cuori e morte

- Si parte con **3 cuori**, in mezzi cuori. Il massimo sale con gli item e scende con i patti col diavolo.
- **Si perdono**: nelle stanze a tempo mezzo cuore ogni volta che passa un intervallo pari al tempo nascosto (a 1×, 2×, 3×...); negli esercizi a vite per ogni esercizio sbagliato; in eventi, azzardo e patti secondo la scelta. Il ritardo costa solo cuori, mai score.
- **Morte**, a zero cuori: si perde **metà dello score non bloccato** della run; l'altra metà viene **bloccata** e non si dimezza più; i cuori tornano pieni, oggetti e coins restano, la run continua. Esempio: 80 di score → morte → 40 persi, 40 bloccati; poi +60 → morte → 30 persi, 30 bloccati. La parte bloccata non è al sicuro dall'abbandono.

## 8. Break

### 8.1 Break room

- I token si spendono **solo** nelle break room della mappa, uno per break room (2 con il Doppio espresso); con la Tessera del bar il break si compra con 25 coins.
- 1 token = 10 minuti (15 con l'Amaca). Parte un timer; alla scadenza suona l'allarme (§4.5).
- Il break non dà punti e non conta nei cronometri. Finito il break si torna nella break room, da cui si esce (ESCI) o si guarda la mappa (GUARDA LA MAPPA); il token si spende una volta sola. La break room si può anche lasciare senza break.

**Si esce quando si vuole.** Le stanze che non sono di studio (shop, tesoro, evento, sala giochi, diavolo, break room, bedroom, angel room, secret room) si chiudono solo con **ESCI**, mentre il timer tra le stanze corre. Nel tesoro, nell'angel room e nella secret room, presa una carta, le altre carte si spengono; nell'evento l'esito resta a schermo.

**Lucchetti.** Dal secondo piano shop e tesoro sono chiusi da una chiave; la sala giochi, sempre, da due; la bedroom da due bombe. Si arriva al nodo e si sceglie: **APRI** o **PASSA OLTRE**, che lascia il nodo senza entrare (senza chiavi la mappa non blocca mai). Quello che c'è dentro si decide solo aprendo, e gli item mai visti non contano come usciti. Sulla mappa i nodi chiusi hanno un lucchetto per ogni chiave e una bomba per ogni bomba.

### 8.2 Megatoken

Raro: forzieri, drop (§9.4), sfida al Demiurgo vinta. Vale **30 minuti** e si usa **in qualsiasi momento**, anche dentro una stanza: congela il tempo nascosto e apre un break.

### 8.3 Pranzo e cena

Due pause gratuite di **50 minuti**, il **pranzo** e la **cena**, che si usano ovunque come il megatoken, ma ciascuna solo dentro la sua finestra e una volta al giorno di calendario. Di base il pranzo va dalle **11:00 alle 16:00** e la cena dalle **19:00 alle 22:00**; fuori dalle finestre non si mangia, e un pasto la cui finestra è passata non si recupera. Le finestre si cambiano nelle impostazioni, a passi di mezz'ora: ognuna finisce dopo il suo inizio e la cena comincia dopo la fine del pranzo.

Dentro una finestra il tasto dice il pasto ("PRANZO: 50 MIN") e chiede conferma; fuori è spento e dice quando si apre il prossimo pasto ("CENA DALLE 19:00", "PRANZO DOMANI DALLE 11:00").

### 8.4 Break sforato

Alla scadenza del break suona l'allarme (§4.5): non si perde niente, ma non smette finché non si torna allo studio.

## 9. Score e ricompense

### 9.1 Score

| Stanza | Score |
|---|---|
| Teoria | Minuti reali |
| Esercizi a tempo | Minuti reali + bonus per le parti azzeccate |
| Esercizi a vite | (minuti ÷ esercizi) × esercizi giusti, con tetto a 1,5 × la stima; +50% senza errori |
| Boss | Come sopra, +25% |
| Hardcore | +50% dello score della stanza |
| Enigmista | Bonus dal 25% al 100% secondo il voto; niente se bocciati |
| Sessione di studio (§3.6) | Minuti reali, al più il doppio della stima, con il bonus concentrazione; si incassa subito |
| Bonus concentrazione (ogni stanza) | +20% dei minuti a 0 pallini di distrazione, +10% a mezzo pallino; da 1 pallino in su niente, e nessuna penalità |

Lo score si accumula durante la run e si incassa **solo se la run viene finita** (o a ogni checkpoint della partita rapida). Iniziare un victory lap incassa la run precedente.

### 9.2 Token

I token vengono dal tempo di studio: ogni stanza aggiunge i suoi minuti (al massimo il doppio della stima) a un salvadanaio della run, che dà un token ogni **30 minuti**. Il boss ne dà uno in più (3 con lo Zoccolo caprino); il Salvadanaio uno ogni 4 stanze. Per il resto i token si comprano nello shop o si trovano: eventi, contenitori. I token di una run si spendono subito nelle sue break room; a fine run passano al profilo.

### 9.3 Coins e drop

- **Coins** per stanza: 1, più 1 ogni 8 minuti, 0 o 1 a caso, 1 per esercizio giusto, 6 per il boss; ×1,5 con la Calamita, ×2 con il Corno; × il moltiplicatore dell'inflazione (§13). Non nella sfida al Demiurgo.
- **Drop** a fine stanza: un pickup (cuore, chiave, bomba o batteria) nel 18% delle stanze; un sacchetto nel 6% (boss 35%); una cassa nel 3% (boss 25%; sicura per le élite e con 30 e lode); un forziere nello 0,4% (boss 4%); un megatoken nell'1% (stanze grandi 3%, boss 6%). Il Quadrifoglio alza contenitori e megatoken. Per l'Enigmista tutto è scalato dal voto (§5.5).

### 9.4 Contenitori

| Contenitore | Contenuto |
|---|---|
| **Sacchetto** | 2-3 pickup (coins, cuori, chiavi, bombe, batterie) |
| **Cassa** | 3-4 pickup; un token nel 15%, 5-10 score nel 50%, un item nel 30% (45% col Quadrifoglio) |
| **Forziere** | Un megatoken, un item raro, 15-30 coins, un token, 10-20 score nel 50% |

I contenuti si estraggono dal seed della run.

### 9.5 Shop interno

Un nodo della mappa, si paga in coins. Vende 2 item, un cuore (10), una chiave o una bomba (9), una batteria se si ha un item attivo (14), un token (20; nel 30% degli shop due), 10 score (30), un sacchetto (16), a volte una cassa (40) e raramente un forziere (110); -15% con la Tessera sconto. Le coins restano scarse perché ogni acquisto sia una scelta.

## 10. Item

Gli item valgono per la run in corso e per i suoi victory lap. Le definizioni (nome, descrizione, prezzo, rarità, pool) stanno in `data/items.json`; l'effetto di un item nuovo va scritto nel codice.

### 10.1 Attivi

Uno slot, due con lo **Zaino**, ognuno con la sua carica; ogni stanza finita li ricarica tutti, una batteria ricarica il primo non pieno. Un attivo nuovo con gli slot pieni chiede quale sostituire: comprato o scelto (shop, tesoro, diavolo) lo si chiede prima di pagare, e annullando non si paga; ricevuto senza sceglierlo (cassa, forziere, mendicante) aspetta la scelta, e si può lasciare lì: è perso, ma conta come già uscito.

| Item | Effetto |
|---|---|
| Clessidra | Rivela il tempo da battere della stanza in corso |
| Dado | Nei primi 3 minuti rigenera il contenuto della stanza |
| Orologio rotto | Congela il tempo nascosto per 3 minuti |

### 10.2 Passivi

| Item | Effetto |
|---|---|
| Mappa | Le stanze mostrano se sono teoria, esercizi a tempo o a vite, e se sono hardcore |
| Scudo | Il primo mezzo cuore perso in ogni piano non conta |
| Salvadanaio | Un token in più ogni 4 stanze |
| Tessera sconto | Shop a -15% |
| Tessera del bar | Nelle break room si può comprare un break con le coins |
| Doppio espresso | Nelle break room si possono spendere 2 token |
| Amaca | Ogni token speso vale 15 minuti invece di 10 |
| Calamita | +50% coins dalle stanze |
| Pagnotta | Un cuore in più, e lo riempie |
| Zaino | Due item attivi invece di uno |
| Bussola | Attivo, carica 1: sulla mappa rivela tipo e hardcore delle stanze dei prossimi due strati |
| Gomma | Attivo, carica 3: nell'autocorrezione di una stanza a vite un errore non costa cuori |
| Piede di porco | Attivo, carica 2: apre senza chiavi uno shop, un tesoro o una sala giochi chiusi, o paga una chiave o una bomba in un evento |
| Campanello | Attivo, carica 2: nello shop la merce non venduta si rinnova |
| Cuffie antirumore | Il bonus concentrazione raddoppia: +40% a 0 pallini, +20% a mezzo pallino |
| Camomilla | Una stanza chiusa a 0 pallini di distrazione cura mezzo cuore |
| Cuscino | Un break nella break room, o un sonno nella bedroom, cura mezzo cuore |
| Lente | I tesori offrono 4 item invece di 3 |
| Mazzo di chiavi | Shop e tesori si aprono senza chiave; la sala giochi con una sola |
| Abaco | A fine piano una coin ogni 10 che si hanno, al più 5 |
| Caricabatterie | Gli attivi con carica si ricaricano con una stanza in meno (almeno una) |
| Rosario | I mendicanti regalano l'item due donazioni prima, almeno dopo una |

### 10.3 Diavolo

Un nodo della mappa (mai nel primo piano, mai nei primi strati, al più uno per piano). Offre tre item del **suo pool**. Ogni patto costa **un cuore massimo** per il resto della run (con il cuore che conteneva) **oppure 5 token** del profilo; ogni carta ha i due tasti, e quello che non si può pagare è spento. Un patto in cuori che lascerebbe meno di un cuore massimo non si può fare (i cuori in prestito di King crimson non contano).

| Item | Effetto |
|---|---|
| Patto di sangue | +30% score da ogni stanza |
| Corno dell'abbondanza | Coins raddoppiate dalle stanze |
| Occhio del diavolo | Il tempo da battere è sempre visibile, e ce n'è il 15% in più |
| Sigillo infernale | La prima morte della run non dimezza lo score |
| Zoccolo caprino | I boss danno 2 token in più |
| Blood thirst | Attivo, senza carica: ogni uso costa mezzo cuore (un prezzo: niente Scudo, non è un danno, mai l'ultimo) e aggiunge 5 minuti al **tempo del sangue**, che ferma tutti gli altri tempi (tempo nascosto, tra le stanze, break, autocorrezione, emergenza, allarme); in stanza e in autocorrezione conta come studio. Si usa ovunque nella run |
| False redemption | Attivo, una volta per piano: dentro un nodo, riporta a prima di entrarci, e tutto quello che ci si è fatto si cancella (cuori, coins, chiavi, bombe, item, token del profilo). Restano il tempo che corre, gli item già usciti e lo studio vero, come stanza interrotta senza premi. Non sull'Enigmista |
| King crimson | Attivo, una volta per piano: tre cuori massimi in più, pieni, fino alla fine del piano; finito il boss se ne vanno, con quello che contenevano |
| Teschio d'oro | A ogni morte una cassa, che resta anche se Golden requiem annulla la morte |
| Anello del patto | In ogni stanza del diavolo il primo patto è gratis |
| Fiamma eterna | Gli attivi con carica si ricaricano sempre dopo una sola stanza |

### 10.4 Angel room

Può apparire dopo il boss, secondo i mezzi cuori persi davvero nel piano (in stanze, eventi, sala giochi, esplosioni):

| Danni nel piano | Angel room |
|---|---|
| Nessuno | sempre |
| Fuori dalla stanza del boss | 50% (62,5% con il Quadrifoglio) |
| Nella stanza del boss | mai |

Non contano come danno i colpi assorbiti (Scudo, Piuma, Holy mantle) né i cuori massimi ceduti al diavolo.

Offre **due scelte** (tre con More options), e se ne prende una; l'altra si spegne e si esce con ESCI. Le scelte sono item del suo pool o ricompense (100 score o 3 token al 45%, un megatoken al 10%), estratte quando la stanza compare:
- **pool**: i passivi Aureola, Piuma e Holy mantle; gli attivi Eucarestia, Golden requiem e Redenzione (rara: pesa un decimo);
- un item **obbliga** se non lo si ha ed è un passivo, o un attivo mai proposto in un'angel room: finché uno obbliga, almeno una scelta è un item, e metà delle volte lo sono tutte; se nessuno obbliga, metà delle volte sono due ricompense diverse, se no un item rimasto e una ricompensa;
- **Pace eterna** è una delle scelte nel 3% delle angel room, se non la si ha: un tiro a parte, che la regola dei già usciti non forza mai.

| Item | Effetto |
|---|---|
| Aureola | Cura mezzo cuore dopo ogni stanza nemico |
| Piuma | Il primo mezzo cuore perso in ogni boss non conta |
| Holy mantle | Il primo colpo preso in ogni nodo non conta, anche da un cuore intero; viene prima di Piuma e Scudo, e non para i prezzi (il mendicante del sangue) |
| Eucarestia | Attivo, carica 3: cura mezzo cuore, ovunque nella run |
| Golden requiem | Attivo, carica 4, dentro il nodo: i mezzi cuori persi lì tornano e lasciano il conto del piano (un boss torna senza danni); una morte nel nodo si annulla, con lo score sbloccato, le morti e il Sigillo di prima, e lo score guadagnato dopo resta |
| Redenzione | Attivo, carica 6: in una stanza incassa subito il tempo già studiato (score dei minuti, minuti verso il token, studio nei cronometri) e la fa ripartire come appena entrati, con lo stesso contenuto, senza misurare le velocità; un break riparte intero. Non nelle simulazioni d'esame |
| Pace eterna | Ogni pausa dura il doppio, pasti compresi |

### 10.5 Secret room

Non è sulla mappa: certi esiti degli eventi aprono una porta, e con **ENTRA** si passa nella secret room, nello stesso nodo; si esce con ESCI. Il contenuto si estrae entrando:

| Contenuto | Probabilità |
|---|---|
| Un item del suo pool (la scelta tra due con More options) | 25% |
| Una cassa | 25% |
| Niente: la stanza è vuota | 20% |
| 1 chiave, 1 bomba o 5 coins | 10% ciascuno |

Se nel pool non resta niente da proporre, l'item diventa una cassa. I suoi item escono solo qui (e da Void e dalla statua della secret), con la regola dei già usciti; ogni item estratto dal pool è **Esc key** nel 2% dei casi, se non la si ha: un tiro a parte, mai forzato.

| Item | Effetto |
|---|---|
| D6 | Attivo, carica 6: nello shop, nel tesoro, dal diavolo, nell'angel room e nella secret room, ogni item in offerta e non preso diventa un altro dello stesso pool; nello shop il prezzo segue l'item nuovo. Le altre carte restano, Pace eterna pure |
| Quadrifoglio | Ogni esito buono è 1,25 volte più probabile, preso dagli esiti di danno e dal niente nelle stesse proporzioni: contenitori e megatoken, sala giochi, esiti degli eventi che danno qualcosa senza danni, esplosioni e statue, Void, l'angel room con danni fuori dal boss (62,5%) |
| More options | Una scelta in più: tesoro, shop (un item), diavolo, angel room (tre scelte), secret room (l'item diventa la scelta tra due) |
| Void | Attivo, carica 6: nelle stesse stanze del D6 assorbe tutte le carte da prendere, senza pagarle (gli item contano come usciti e non si hanno), e le trasforma in un premio secondo i punti |
| Esc key | Attivo, una volta sola: tra le stanze o in break, dopo una conferma, chiude la run come vinta (score bloccato sbloccato, victory lap possibile); le stanze e i boss non fatti non danno niente |

**Void.** Punti: item di rarità 1, 2, 3 e 4 valgono 2, 3, 4 e 6; chiave, bomba, batteria, cuore, sacchetto, token e coins 1; le 100 score e i 3 token dell'angelo, e il megatoken, 3; cassa 2, forziere 4. Il premio:

| Esito | 1-4 | 5-8 | 9-13 | 14-15 | 16 e più |
|---|---|---|---|---|---|
| coins | 50%, 5-15 | 30%, 10-30 | 20%, 20-40 | 15%, 25-45 | 5%, 30-50 |
| una cassa | 30% | 25% | 10% | 5% | — |
| token | 15%, 1 | 20%, 1 | 20%, 2 | 20%, 2 | 5%, 3 |
| un forziere | — | 10% | 15% | 15% | 5% |
| un item del tesoro mai uscito (se no una cassa) | 5% | 10% | 20% | 15% | 5% |
| un megatoken | — | 5% | 10% | 10% | 5% |
| un item dell'angelo mai uscito (se resta solo Pace eterna è lei; se no un forziere) | — | — | 5% | 20% | 75% |

## 11. Eventi, pickup e azzardo

### 11.1 Eventi

Intermezzi tra le stanze, nello stile di *Mewgenics*: una scena a testo e alcune scelte, a volte con un costo (chiavi, bombe, coins) ed esiti con probabilità, guadagni, danno, la planimetria del piano o la porta di una **secret room** (§10.5), in cui si entra con ENTRA. Stanno in `data/events.json`; nella stessa run un evento non si ripete finché non sono stati visti tutti.

### 11.2 Pickup

Cuori (curano), chiavi (eventi e tesori chiusi), bombe (eventi), batterie (ricaricano l'item attivo).

### 11.3 Sala giochi

Si gioca quante volte si vuole mentre il timer tra le stanze corre. Gli esiti sono estratti dal seed; le animazioni sono spettacolo. Si puntano **solo coins e cuori**, mai score o token; uscire a metà di una giocata la fa perdere.

- **Slot machine** (5 coins): tre ciliegie 9 coins, tre campane un sacchetto, tre chiavi o tre bombe una chiave o una bomba, 777 una cassa.
- **Il pollo** (tipo Crossy Road): si puntano 1, 3, 5 o 10 coins e il pollo attraversa otto corsie una alla volta. Il rischio sale a ogni corsia (dal 10% al 27,5%) e con lui il moltiplicatore (da 1,06× a 5,10×, con il 5% al banco). Si incassa quando si vuole.
- **L'aereo** (tipo Aviator): il moltiplicatore cresce col tempo (×2 dopo circa 8 secondi) finché l'aereo non vola via, in un punto estratto con il 4% al banco (P(oltre x) = 0,96/x). Bisogna incassare prima.
- **Roulette** europea (0-36): fiches da 1, 3, 5 o 10 su numeri (35 a 1), dozzine (2 a 1), rosso/nero, pari/dispari, 1-18/19-36 (1 a 1); lo 0 fa perdere le chance semplici. Le fiches restano sul tavolo da un giro all'altro finché non si tolgono.
- **Roulette russa**: un colpo in sei camere, il tamburo gira una volta sola. Ogni colpo a vuoto alza il moltiplicatore (da 1,14× a 5,70×, 5% al banco); il BANG fa perdere la puntata e **un cuore intero**: con l'ultimo si muore.
- Quattro **mendicanti**, sempre presenti. Ognuno regala un item dopo un numero di donazioni da 1 a 20 che non si sa (i valori centrali sono i più probabili, 1 e 20 i più rari), poi se ne va:

  | Mendicante | Donazione | A ogni donazione |
  |---|---|---|
  | Mendicante | 5 coins | 25% una moneta |
  | Del sangue | mezzo cuore, anche l'ultimo | coins, un sacchetto o una cassa |
  | Delle chiavi | 1 chiave | 30% un sacchetto, 15% una cassa |
  | Delle bombe | 1 bomba | 35% 3-7 coins, 20% una chiave, 10% un sacchetto |

### 11.4 Le bombe (segreto)

Nessun testo lo spiega: la bomba della barra in alto si prende, si trascina e si lascia su un bersaglio, che si illumina; mentre la si trascina gli altri tasti sono spenti, e lasciata fuori da un bersaglio torna al suo posto. Ogni esplosione consuma una bomba (l'idolo del diavolo due: con una sola non succede niente) e l'esito si estrae dal seed della run, del nodo e del bersaglio. I danni sono colpi (Holy mantle, Scudo, morte, angel room); il Quadrifoglio rende più probabili gli esiti buoni. Per il resto del nodo i giochi esplosi sono fuori servizio (OUT OF SERVICE, e una giocata in corso è persa), al posto dei mendicanti resta un cratere, il letto è bruciato, la statua è in macerie.

| Bersaglio | Premio | Danno | Niente |
|---|---|---|---|
| Slot machine | 12% 10-25 coins · 3% una cassa | 15% mezzo cuore | 70% |
| Il pollo | 15% pollo arrosto: cura un cuore | 10% mezzo cuore | 75% |
| L'aereo | 10% 8-20 coins · 4% una cassa | 15% mezzo cuore | 71% |
| Roulette | 12% 8-20 coins | 12% mezzo cuore | 76% |
| Roulette russa | 10% 2 bombe | 25% un cuore intero | 65% |
| Mendicante | 6% il suo item · 14% 4-10 coins | 15% mezzo cuore | 65% |
| Del sangue | 6% il suo item · 10% cura un cuore | 20% mezzo cuore | 64% |
| Delle chiavi | 6% il suo item · 14% 2 chiavi | 15% mezzo cuore | 65% |
| Delle bombe | 6% il suo item · 20% 3 bombe | 30% un cuore intero | 44% |
| Letto, prima di usarlo | 5% un megatoken · 10% 3-8 coins | 15% mezzo cuore | 70% |
| Letto, già usato | 5% un megatoken · 10% 3-8 coins | 15% mezzo cuore · 10% *curse of restless* | 60% |

A vita piena le cure diventano 3-8 coins.

**Le statue.** Ogni stanza che non è di studio ne ha una, accanto all'intestazione, e si fa esplodere una volta. Un item da una statua è sempre mai uscito nel suo pool; se sono usciti tutti, una cassa.

| Stanza | Statua | Esplosione |
|---|---|---|
| Angel room | Angelo di marmo | 30% 1-50 coins · 15% cura tutta la vita · 10% un megatoken · 5% un item dell'angelo (se resta solo Pace eterna, è lei) · 15% un cuore intero · 10% *rush* · 5% *penitence* · 10% niente. Prima di scegliere le scelte spariscono, ma rende di più: coins 25-50, esiti buoni al doppio (30%, 20%, 10%), il resto in proporzione |
| Shop | Gatto della fortuna | 30% 5-30 coins · 10% merce nuova · 5% tutto a metà prezzo · 15% prezzi +50% · 10% mezzo cuore · 5% *famine* · 25% niente |
| Tesoro | Drago di pietra | 20% 5-20 coins · 15% una chiave · 5% un item del tesoro in più · 15% un cuore intero · 5% *rush* · 40% niente |
| Evento | Sfinge | 15% una chiave o una bomba · 10% la planimetria · 5% la porta della secret room · 15% mezzo cuore · 5% *penitence* · 5% *famine* · 5% *blindness* · 40% niente |
| Sala giochi | Dea bendata | 20% 10-40 coins · 5% una cassa · 2% un forziere · 15% metà delle coins perse · 10% mezzo cuore · 5% *blindness* · 43% niente |
| Diavolo (2 bombe) | Idolo di ossidiana | 15% un item del diavolo, gratis · 10% 5 token · 10% +1 cuore massimo · 5% 2 megatoken · 20% un cuore massimo in meno · 15% due cuori interi · 10% *penitence* · 10% *rush* · 5% niente |
| Break room | Il Pensatore | 15% un token · 3% un megatoken · 15% 3-10 coins · 10% mezzo cuore · 10% *restless* · 47% niente |
| Bedroom | Morfeo | 10% un token · 10% un sonno gratis · 10% cura un cuore · 10% mezzo cuore · 10% *restless* · 50% niente |
| Secret room | Il Custode | 25% 5-20 coins · 10% 2 bombe · 5% un item della secret · 10% mezzo cuore · 5% un cuore intero · 10% *blindness* · 35% niente |

### 11.5 Maledizioni

Si prendono dalle statue e dal letto già usato (§11.4) e colpiscono **il piano successivo**; una presa all'ultimo piano si perde. Due uguali non si sommano. Si vedono sotto i cuori e sulla mappa, con il nome e l'effetto al passaggio del mouse; quelle per il prossimo piano sono più scure.

| Maledizione | Effetto |
|---|---|
| Curse of rush | Il tempo nascosto delle stanze del piano è il 25% più corto, boss compreso; si somma all'hardcore |
| Curse of penitence | Il piano è una linea retta di 5 o 6 stanze nemico, con una break room a metà e quella di sempre prima del boss |
| Curse of restless | Ogni pausa dura la metà (break, bar, megatoken, sonno), pranzo e cena no; con Pace eterna le due si annullano |
| Curse of famine | Pranzo e cena non si possono usare; la finestra non si sposta, quindi un pasto può andare perso |
| Curse of blindness | Gli item non ancora presi sono un punto interrogativo (icona "?", nome "???", niente descrizione); restano prezzo e cornice del pool; la scelta dello slot di un attivo lo rivela |

## 12. Supermarket

Il meta shop. Si usa **fuori dalle run** e si paga in score. I premi stanno in `data/meta_shop.json`: token (10 minuti di break), sessioni di svago senza timer (una run di Isaac, un boss di Silksong: durata libera, per il prezzo contano almeno 45 minuti) e video di durata fissa (10, 20, 30, 60 minuti). Quando una sessione finisce si preme un tasto e l'app salva il tempo speso davvero. In cima il contatore delle **stelline** e dei **diamanti** di tutti i world (un diamante vale anche le sue tre stelline): si vendono a tre per volta, 3 stelline un token e 3 diamanti un megatoken; le icone degli argomenti restano.

**Prezzo = durata media reale del premio × tasso di cambio.** La durata media viene dalle sessioni registrate; il tasso di cambio (minuti di studio per minuto di svago) è l'inflazione.

## 13. Inflazione

L'inflazione adatta il costo dello svago al ritardo sull'esame. Non tocca mai il valore del token né la regola dello score, e si può spegnere nei Settings regolando il tasso a mano.

### 13.1 Ritmo e ritardo

- **Materiale che manca**: lo stesso conto di quanto manca al platino (§3.5), per ogni world con una data d'esame. **Ritmo necessario**: quello che manca diviso i giorni all'esame.
- **Ritmo reale**, uno per ogni world: minuti di studio su quel world (stanze, anche interrotte da una morte, autocorrezione, sessioni di studio e Test del Padrone: ciò che fa avanzare le barre) degli **ultimi 5 giorni, pesati con continuità** (un minuto studiato adesso pesa 5, uno di 5 giorni fa 0): il ritmo cambia ora dopo ora, non a scatti. Chi ha cominciato da poco conta solo i giorni da allora; chi parte da zero non viene schiacciato: mai meno di 20 minuti al giorno.
- **Ritardo** di un world = (ritmo necessario ÷ ritmo reale)^0,7, sotto 1 se si è in anticipo. Quello complessivo è la **media dei world, pesata** sul ritmo necessario di ciascuno: quanto manca da fare, in quanto tempo. Studiare su un world abbassa solo il suo ritardo.

### 13.2 Cosa cambia

- **Tasso di cambio** del supermarket = **base × ritardo**, tra 0,5 e 10. La **base** è il tempo libero che il programma lascia: delle ore da sveglio (16, nei Settings) quelle che servono a studiare non sono libere, e in pari col programma lo studio di un giorno compra il tempo libero che resta: 12 ore su 16 comprano 4 ore di svago (base 3), 8 su 16 la parità. Un programma oltre i tre quarti della giornata è segnalato come insostenibile. Senza date d'esame il tasso è 1:1.
- **Coins in run**: moltiplicate per il ritardo, fino a ×1,5.
- Dove si vedono i prezzi (Supermarket, start) il tasso si ricalcola ogni 30 secondi. In cima al Supermarket un riquadro chiuso mostra solo il tasso attuale; un clic lo apre su tre parti: perché questo tasso (programma × ritardo, con il limite tra 0,5 e 10), gli esami (per ogni world quanto manca, quanto serve e quanto si studia al giorno, il ritardo e il peso) e quanto scende studiando di più.

## 14. Il Demiurgo

Il Demiurgo è l'agente che costruisce e mantiene un world; nella partita rapida si chiama **l'Enigmista** e sa di esserlo (ogni suo prompt comincia con `data/demiurge/identity_enigmista.md`: lavora su una parte di un corso, non la giudica rispetto al corso intero, non c'è un esame da preparare). È sempre **Claude Code**, invocato dall'app in modo non interattivo (`claude -p`) con uscite JSON validate da uno schema (`data/demiurge/schemas.json`); i prompt sono i file di `data/demiurge/`, con le regole di notazione (`notation.md`) inserite in tutti quelli che scrivono matematica. Ogni chiamata gira in sottofondo, mai durante una stanza, e viene registrata in `worlds/<nome>/demiurge/calls/`.

È un **orchestratore di sub-agenti**: ragiona con il modello forte nelle fasi di decisione e distribuisce il lavoro di massa a sub-agenti veloci in parallelo, ognuno con istruzioni mirate; l'app controlla che ogni pagina e ogni file siano coperti e completa ciò che manca. I sub-agenti sono processi `claude -p` separati: ogni unità di lavoro salva il suo risultato, viene riprovata se fallisce e riprende da dove era se l'app viene chiusa. Possono solo leggere, e solo la cartella del materiale. Modelli e parallelismo si scelgono nei Settings (default: Opus per l'orchestratore, Sonnet per l'indicizzazione, Haiku per la ricognizione, 6 sub-agenti).

**Limite di utilizzo.** Quando una chiamata segnala il limite dell'account raggiunto, non è un errore: il Demiurgo legge l'ora di reset dal messaggio, ferma i sub-agenti e riprende da solo a reset avvenuto (se l'ora non si riconosce, riprova ogni 30 minuti). L'attesa è salvata su disco e sopravvive alla chiusura dell'app; l'interfaccia dice "riposa, riprende alle …". Le run non dipendono mai dal limite: usano il world già costruito.

### 14.1 Le fasi della costruzione

Ogni fase salva il suo risultato: un'interruzione non costringe a ricominciare.

1. **Ricognizione**: i sub-agenti classificano ogni file (libro, dispensa, scheda, esame, soluzioni, formulario, programma, foto) a lotti di 8.
2. **Piano**: l'orchestratore abbina testi e soluzioni, riconosce duplicati e versioni, progetta la libreria ordinata (`worlds/<nome>/library/`, nomi uniformi) e il nome breve di ogni fonte. Le foto delle pagine di carta diventano PDF (§3.8).
3. **Programma**: dal programma, dagli esami e dal libro ricava argomenti, prerequisiti e capacità.
4. **Indicizzazione**: mappa delle pagine (al più 20 pagine per sub-agente) e indice di esercizi e quesiti (al più 25 pagine o 4 file per sub-agente), con la cernita di ciò che è fuori scope.
5. **Trascrizione** degli esercizi in scope (§3.2). Un lotto può tornare incompleto senza errori: gli id mancanti si richiedono una volta, e quelli che mancano ancora finiscono nel log e si fanno sul PDF originale.
6. **Plasmatura** (solo partite rapide di sola teoria): la teoria è divisa in blocchi di al più 5 pagine (15 pagine stampate, per sezione, per un libro di carta). Per ogni blocco un sub-agente con il modello forte fa l'inventario di definizioni, formule, passaggi, esempi e figure e scrive esercizi che li colpiscono uno per uno: vero/falso con trabocchetti sugli errori tipici, domande sul perché di un passaggio, esempi rifatti con dati nuovi, derivazioni ricostruite, collegamenti con gli argomenti precedenti; circa 3 domande per pagina, ogni pagina e ogni capacità coperte, la spiegazione dice dove rileggere. Un secondo sub-agente risolve tutto da capo, corregge, riscrive i vero/falso ambigui e toglie ciò che non si salva; ciò che resta scoperto si plasma di nuovo una volta.
7. **Verifica**: controlla che ogni capacità sia coperta, segnala le lacune (anche di stile, §3.8), sceglie il set essenziale e scrive il riepilogo del world.
8. **Assemblaggio** di `world.json`.

**Tipi degli esercizi**, l'ultima fase: a lotti, i sub-agenti danno a ogni esercizio l'argomento che allena davvero e il nome breve del suo tipo (il metodo o la domanda ricorrente); se un argomento ha più di 8 nomi, il modello forte li riunisce. Il lavoro resta in `demiurge/types.json`: si riprende da lì e dopo un altro assemblaggio servono solo gli esercizi nuovi. Se non riesce il world resta buono: si riprova da Monitoraggio > Progressi.

### 14.2 Regole sul materiale

- **Gli originali non si toccano mai**: la cartella del materiale resta com'è, il Demiurgo lavora su copie.
- **Niente viene cancellato**: ciò che è escluso dalla libreria lo è con il motivo scritto.
- Tutto ciò che l'AI scrive è etichettato: AGGIUNTO (esercizi per le lacune), ENIGMISTA (plasmati), il flag *AI* sulle soluzioni che nel materiale non c'erano.

### 14.3 Durante la vita del world

| Compito | Quando |
|---|---|
| Modifiche dalle impostazioni del world (esame, nome, materiale da aggiungere) | Il Demiurgo integra i file nuovi senza toccare ciò che c'è e i progressi, poi rifà la verifica |
| Esercizi per le lacune (§3.6) | A richiesta, a fine stanza per gli argomenti senza esercizi, una volta al giorno per le capacità deboli |
| Sunto e Test del Padrone (§3.6) | A richiesta, da un argomento |
| Trascrizione 1:1 delle soluzioni dei world di prima | Da sé, in coda e una alla volta, appena si entra in una stanza con quegli esercizi; intanto la soluzione si legge nella fonte |
| Grafici degli esercizi | A richiesta, dalla stanza |
| La prova finale e la sua correzione (§6) | Alla prima sfida, e a ogni consegna |

Se Claude Code non c'è, tutto ciò che il world ha già si gioca lo stesso: manca solo ciò che l'AI scriverebbe.

## 15. Interfaccia

### 15.1 Schermate

- **Start**: Riprendi run (se c'è), Worlds, Partita rapida, Supermarket, Monitoraggio, Settings, Esci; accanto il riquadro **Oggi** (§15.4) e il profilo (cronometro totale, valute, sessione di svago in corso); in basso cosa sta facendo il Demiurgo e se Claude Code manca.
- **Worlds** e **Partita rapida**: le schede con il platino, *Crea nuovo world* (nome, materiale scelto con la finestra di sistema o trascinato, data d'esame, voto obiettivo, CFU), MODIFICA, x per eliminare (con conferma). Una partita rapida si modifica allo stesso modo, ma ha una **data obiettivo** (entro quando finirla, che non conta per l'inflazione) al posto dell'esame: nome, data obiettivo e materiale da aggiungere, che integra l'Enigmista.
- **Dettaglio del world**: in alto il riquadro *Progressi* (barra del platino, quanto manca con di cosa è fatto e "tra N giorni, il gg/mm" al ritmo di adesso, tempo studiato e prossima pagina da leggere); sotto *Argomenti*, con lo switch Tutto / Teoria / Esercizi per la barra di ogni riga (clic per aprire l'argomento), e il riquadro del Demiurgo (modifiche, lacune, riepilogo); in fondo *Inizia run* con la scelta dei piani, la sfida al Demiurgo, *Libreria* (tutti i file, leggibili nell'app). In alto *Stats*, *Storico* e *Resetta progressi* (doppio clic: si riparte dalla prima pagina senza ricostruire niente; restano materiale, ciò che il Demiurgo ha scritto e le velocità; le schede delle stanze si tolgono). Se il world è in costruzione: le fasi, il log, *Ferma* e *Riprendi*.
- **Stats**: dal dettaglio del world, platino e Dead God con le loro voci, quanto manca e quanto studiare al giorno, tutte le velocità e il ritmo; *Glossario* spiega ogni numero: come si calcola e cosa cambia.
- **Run**: in alto cuori, score, token, megatoken, coins, i cronometri totale e della run; il cartellino della stanza con il simbolo del tipo (libri, orologi, cuori) e l'eventuale HARDCORE; *Menu* torna allo start senza fermare i tempi.
- **Settings**: volume, schermo intero, comando di Claude Code con verifica, modelli e parallelismo del Demiurgo, ore da sveglio (il tasso di cambio non si sceglie: lo fa sempre l'inflazione, §13), la modalità debug con il tasto *Debug* (sotto), *Resetta tutto* (doppio clic; non si recupera).
- **Schermo intero**: su macOS quello di sistema (un desktop suo, si passa scorrendo con le dita, lo cambia anche il tasto verde); su Windows e Linux una finestra senza bordi grande quanto il monitor, che si cambia con F11. L'impostazione segue sempre lo stato vero.
- **Finestre di sistema** (materiale, elaborato): su macOS il pannello nativo, modale; altrove si aprono in sottofondo, a schermo intero lo schermo intero si toglie finché sono aperte, e si chiudono da sole con l'app.
- **Tastiera**: Invio conferma, Esc torna indietro; frecce o WASD: negli esercizi sinistra/destra cambiano esercizio e su/giù scorrono, nei PDF cambiano pagina e scorrono. Mai mentre si scrive in un campo.
- **PDF**: scorrimento con rotella e tastiera, zoom dal 10% al 300% (tasti + e -, Ctrl/Cmd e rotella, percentuale scrivibile), vista a una o due pagine, salvata.
- **Cronometri**: totale, run e stanza scattano nello stesso istante; i conti alla rovescia arrotondano per eccesso. Suonano quando scadono: un rintocco per il tempo da battere superato, la fine della prova, la fine della stima e del tempo per correggere; l'allarme (§4.5) per il tempo tra le stanze, il break e l'uscita di emergenza.
- **Non si va in stop**: finché l'app è aperta il computer non va in stop e lo schermo non si spegne (i tempi corrono sui timestamp: con il computer in stop un break finirebbe senza allarme). Chiudere il coperchio lo manda comunque in stop.
- **Debug** (nei Settings): lo switch della modalità debug e, alla sua destra, il tasto *Debug*, spento finché la modalità è spenta; apre una schermata con i test delle stanze e l'azzeramento delle run perse.
- **Monitoraggio** (dal menu, sotto Supermarket): Rates, Gestisci run e Progressi, qui sotto.
- **Rates** (da Monitoraggio), per ogni world: quanto manca; le velocità di lettura, sugli esercizi e di autocorrezione; il ritmo, la pressione, il tasso di cambio e il fattore di ogni argomento. Sono tutti calcolati dalle stanze fatte e non si scrivono a mano. A destra, in schede come lo Storico, tutto ciò che li fa, con in cima a ogni scheda il suo **grafico**: il rapporto reale / stima stanza per stanza, dalla più vecchia, con la stima e la velocità di adesso tratteggiate (sbiadite le stanze che contano poco o niente; per gli esercizi anche il tempo di correzione usato / concesso), e per lo studio al giorno le barre dei minuti di ogni giornata; passando con il mouse si legge il dettaglio. Le schede: *Lettura* (stanze di teoria, ripassi e sessioni), *Esercizi* (stanze di esercizi, boss, sessioni, Test del Padrone, con la correzione usata e concessa), *Lettura esercizi* (le stanze in sola lettura) e *Studio al giorno* (lo studio degli ultimi 5 giorni con il suo peso), ognuna raggruppata per giornata. Ogni stanza è detta come nello Storico (che stanza, che pagine o quanti esercizi, reale e stima) e si sceglie solo quanto conta, CONTA, POCO o NO: su NO resta nell'elenco e non conta.
- **Gestisci run** (da Monitoraggio): in alto WORLD o PARTITE RAPIDE, poi quale; per ognuno tutte le run che il log ricorda, in schede per tipo (Run, Run su argomento, Studia argomento, Ripasso teoria, Esercitati, Ripasso esercizi, Padrone e, per i world, Demiurgo: le sessioni sono una voce sola nel log e si dividono per tipo; nelle partite rapide la sfida all'Enigmista sta con le run), raggruppate per giornata come nello Storico, con data, esito, stanze (anche loro per giornata) e tempo di studio; un clic mostra le stanze di quella run, da spuntare ed eliminare, o si elimina la run intera. Il tasto **Cestino** apre ciò che è stato eliminato (§3.7).
- **Progressi** (da Monitoraggio), per ogni world e argomento: ogni pagina letta o no, ogni esercizio giusto, sbagliato o mai provato, Padrone e switch delle run, sfida vinta, e il tasto che fa assegnare i tipi al Demiurgo. Con una run in corso su quel world si può solo guardare.
- **Eliminare vuol dire eliminare**: di una chat, un world, una run scartata o ciò che si toglie dal cestino non restano file, cartelle vuote, righe del log né conversazioni di Claude Code in `~/.claude/projects`, e *Resetta tutto* non fa copie.
- **Modalità debug**: *Cleared room* subito disponibile, un interruttore accanto a *Sfida il Demiurgo* che la sblocca a qualsiasi percentuale del platino, tasti per far passare 1, 5 o 30 minuti della fase in corso, coins alla run e score nel supermarket, e il **menu dei test**: apre da solo ogni stanza, nodo e schermata sul world aperto (teoria, esercizi, autocorrezione, boss, Enigmista, sfida al Demiurgo con prova finta e consegna, mappa, shop, tesoro, segreta, sala giochi, diavolo, angel, break, riepilogo, morte, eventi), con le opzioni hardcore, Mappa e risorse abbondanti. Il test lavora su una copia: non si salva niente, FINE TEST rimette tutto com'era. In modalità debug run, run su argomento, partite rapide, sessioni, ripassi, Test del Padrone e sfida al Demiurgo funzionano normalmente; alla fine una finestra chiede **SALVA** o **NON SALVARE**. Non salvando non ne resta niente: profilo e progressi tornano a com'erano alla partenza, e si tolgono le righe del log, le schede, i fogli delle stanze, le consegne corrette con le loro conversazioni e la partita salvata. Un victory lap continua la stessa domanda.

- **Icone al posto delle scritte**: ogni item, pickup, contenitore, evento e mendicante ha la sua icona disegnata dall'app (niente file), che si muove un po' da ferma (la sabbia della clessidra scende, il gatto muove la coda; niente che lampeggi). Nella run:
  - la **barra in alto** mostra score, token, megatoken, coins, chiavi e bombe come icona e numero; cosa sono lo dice un suggerimento passando con il mouse;
  - l'**inventario** in basso è una fila di icone (l'attivo è un tasto con le tacche della carica), con nome ed effetto al passaggio del mouse;
  - **shop**, **tesoro**, **diavolo**, **angel room** e **sala giochi** sono carte con l'icona in alto e il nome sotto; nello shop e in sala giochi la descrizione compare solo al passaggio del mouse, nei tesori e dal diavolo (dove si sceglie un item) resta scritta. I prezzi sono il numero con la moneta, il token o il cuore;
  - gli **eventi** hanno la loro figura accanto al racconto, e il costo di ogni scelta è in icone dentro il tasto;
  - **ciò che si prende** salta fuori e vola al suo posto (la barra in alto, o l'inventario per gli item); il bottino di una stanza, di un evento, della slot o di un mendicante è una fila di icone che entrano una dopo l'altra, con la quantità e il nome al passaggio del mouse.
- **Poche spiegazioni**: dove una cosa si capisce da sé non c'è una riga che la spiega (break room, break, uscita di emergenza, checkpoint, shop, tesoro, diavolo, angel room, sala giochi, mappa); il dettaglio sta nei suggerimenti al passaggio del mouse.

### 15.2 Formule e fogli

Il LaTeX scritto dal Demiurgo (esercizi, soluzioni, sunti, titoli degli argomenti) si disegna nell'app con **MicroTeX**: impaginazione TeX nei font Computer Modern, nel colore e alla dimensione del testo intorno; le parole restano nel font dell'interfaccia sulla stessa linea di base. Vanno bene formule in linea e a sé, `align`, `cases`, matrici, `\tag`, `\textbf`, `\emph`, elenchi, paragrafi e le macro degli appunti (`\R`, `\norm`, `\vv`...). Una formula a sé più larga dello spazio va a capo solo prima di una relazione (`=`, `\le`, `\Rightarrow`...) al livello più esterno, allineata come in `align*`; una formula che non si interpreta resta come sorgente. `STUDIFY_DEMO=mathcheck` dice quali formule dei world non si leggono.

Testi e soluzioni stanno su **fogli** color carta, staccati dallo sfondo scuro: crema per il testo comune e le domande (la lettera della parte in un tondo), azzurro con una barra a sinistra per le soluzioni. Il foglio di una soluzione è ordinato: la risposta del vero/falso in una pillola, *In breve*, lo *Svolgimento* (la trascrizione 1:1, con *Errata corrige* in fondo se serve e il flag *AI* se l'ha scritta l'AI), *Vedi fonte* che apre le pagine del PDF del materiale. Ogni soluzione parte **chiusa** (resta la testata) e si apre con un clic; *APRI TUTTE* / *CHIUDI TUTTE* le cambia tutte. In autocorrezione, al posto dei tasti c'è *La tua risposta* in una pillola (*Vero*, *Falso*, *La so*, *Non la so*, o *Assente*) con accanto l'esito, e la nota se c'è; *NASCONDI LE SOLUZIONI* mostra a colpo d'occhio tutti gli esercizi con risposta data, risposta giusta ed esito, e un clic su uno lo riapre con la soluzione.

### 15.3 La chat con il Demiurgo

Una linguetta **CHAT** sul bordo destro (in una striscia sua: le schermate si stringono a sinistra per lasciarle posto) apre una finestra laterale sopra qualunque schermata, senza fermare niente: lì si parla con il Demiurgo (Claude Code, con gli stessi permessi di sola lettura dei suoi agenti). Se un world è aperto può leggerne i file: `world.json`, la libreria, le trascrizioni, il progresso. Risponde in italiano, con le formule disegnate come nel resto dell'app.

- **Guida, non risolve**: di norma non dà la soluzione ma aiuta ad arrivarci, in poche righe (l'idea che manca, un indizio, dov'è l'errore), e lascia il passo dopo allo studente. Quando la risposta è un indizio, sotto compare il tasto **SPIEGAZIONE COMPLETA**: premuto, il Demiurgo spiega per esteso, con lo svolgimento intero. Il tasto sta solo sotto l'ultima risposta. Durante una prova (Enigmista, sfida al Demiurgo, Test del Padrone) chiarisce il testo e basta.
- **Sa cosa hai davanti**: ogni domanda parte con dove si trova lo studente in quel momento: la schermata, la run, la stanza con le pagine da leggere e quella aperta nel lettore, l'esercizio aperto con il suo testo e le risposte già date (vero/falso, appunti, autocorrezione), l'argomento aperto. Così risponde riferendosi direttamente a quello.

- **Screenshot**: il tasto SCREENSHOT scurisce lo schermo e si disegna un riquadro trascinando, come Shift+Cmd+4 su macOS. Lasciato il mouse il riquadro resta: si sposta trascinandolo e si ridimensiona dai bordi e dagli angoli, come una finestra. All'angolo in alto a destra la **spunta** (o Invio) lo ritaglia e lo allega alla domanda in preparazione, la **croce** (o Esc) annulla. Si può ripetere: gli allegati si accumulano sotto il campo della domanda, ognuno con la croce per toglierlo, e partono tutti con INVIA. I ritagli sono PNG in `save/chat/<chat>/`, che Claude legge con Read.
- **Miniature**: un clic su uno screenshot (nella domanda o nei messaggi) lo apre in grande dentro l'app; un clic o Esc lo chiude. Ogni screenshot ha un nome mai usato prima nella chat, così la miniatura è sempre quella giusta.
- **Chat e storico**: in una chat vuota il campo della domanda sta al centro della finestra, senza spiegazioni; con il primo messaggio scende in fondo. NUOVA CHAT ne apre una vuota; STORICO elenca quelle salvate (prima domanda, data, messaggi, modello), un clic le riapre ed ELIMINA (con conferma) le toglie con i loro allegati. Ogni chat è un file `save/chat/<data>.json` con i messaggi e la sessione di Claude Code che ne tiene la memoria; se la sessione non si riprende più, la conversazione finora va nel prompt.
- **Modello**: il tasto in alto passa da **Sonnet 5.5** (default, veloce) a **Opus 5.5** (più forte, più lento) e viceversa, anche a metà chat; la scelta resta con la chat.
- Mentre il Demiurgo scrive, ANNULLA ferma la risposta. **Invio** invia, **Shift+Invio** va a capo. Mandata una domanda la conversazione scorre in fondo e ci resta finché non si scorre su a mano. Con il mouse sulla finestra la schermata sotto non reagisce; la finestra si chiude con la x o con la linguetta.

### 15.4 Riepilogo

Cosa si è studiato, su tutti i world insieme. Viene dalle schede delle stanze (§3.7: tempo, autocorrezione, distrazione dichiarata, argomenti, esiti) e dal registro (run finite, svago, stanze chiuse da una run persa); una scheda tolta dallo Storico non c'è più nemmeno qui.

- **Nel menu**, sempre aperto, il riquadro **Oggi**: quanto si è studiato, quanto è effettivo e quanto distrazione, la divisione tra teoria, esercizi e correzione, le stanze fatte, e le barre degli ultimi 7 giorni. Un clic apre la pagina.
- **La pagina**: in alto GIORNO, SETTIMANA, MESE, ANNO, TOTALE, e le frecce (anche da tastiera) per andare ai periodi prima; la settimana comincia di lunedì.
  - A sinistra i numeri del periodo: studio, effettivo, distrazione (e la sua percentuale), media al giorno; dove è andato il tempo (teoria, esercizi, lettura esercizi, prove, autocorrezione, stanze interrotte, stanze non studiate davvero); stanze e sessioni, pagine lette, esercizi giusti sul totale, score guadagnato, run completate e perse, svago.
  - A destra i grafici: lo **studio** in barre impilate per voce (ora per ora in una giornata, giorno per giorno in una settimana o in un mese, mese per mese in un anno e da sempre, anno per anno oltre i tre anni) e la **distrazione** allo stesso passo; una stanza a cavallo di due ore o di due giorni si divide in proporzione. Passando con il mouse su una barra si legge il dettaglio.
  - **Di cosa**: ogni world con il suo tempo e, sotto, i suoi argomenti dal più studiato (la teoria per le quote della stanza, gli esercizi divisi tra i loro argomenti).

- **La serie**: i giorni di fila con almeno **10 minuti** di studio (le stanze «non studiate davvero» non contano). Finché oggi non è fatto la serie resta quella fino a ieri, in arancione, con l'avviso; un giorno saltato la azzera. Sta nel menu, in un riquadro suo sopra Oggi: l'emblema del traguardo, i giorni di fila e il record, niente altro (non dice qual è il prossimo traguardo né quanto manca). Un clic apre la scala dei traguardi.
  - **Traguardi**, ognuno con il suo emblema animato: Brace (0), Scintilla (1), Fiammella (3), Fuoco (7), Falò (14), Incendio (30), Cometa (60), Sole (100), Supernova (365).
  - **La festa**: tornando al menu con la serie cresciuta, l'emblema entra rimbalzando, il numero sale da quello di prima, un anello si allarga, coriandoli. Passando un traguardo dura di più: il vecchio emblema trema, un lampo, e rinasce il nuovo con «NUOVO TRAGUARDO», più coriandoli e la fanfara (da Incendio in su quella della run completata). Sotto, la scala di tutti i traguardi con quelli raggiunti accesi. Un clic la chiude. I traguardi mai raggiunti sono un mistero: «???» e un punto interrogativo, senza nome, emblema né giorni; quello nuovo si svela al lampo. In modalità debug si vedono tutti.

## 16. Punti aperti e valori da tarare

Idee del design non ancora fatte: eventi a tema sulla materia scritti dal Demiurgo; parametri dell'inflazione calcolati dall'AI (energia, ore libere, comportamento); un tasto "esercizio sbagliato" che scarta un esercizio dal pool; le collezioni (item scoperti, stanze segrete) nel Dead God; un'app installabile al posto degli script `play`.

Valori di partenza da regolare giocando: il fattore casuale del tempo nascosto (0,95-1,40, battuto in circa 3 stanze su 4); la curva di calo dei reward (lineare); il tetto degli esercizi a vite (1,5×); frequenza ed effetti dell'hardcore; la frequenza delle break room; contenuto e prezzi dei contenitori; le probabilità dei megatoken; le coins per stanza.
