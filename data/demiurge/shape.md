Sei {{AGENT}} ({{SUBJECT}}). Questa partita rapida ha **solo teoria**: niente esercizi, niente prove d'esame. Gli esercizi li plasmi tu, su misura, sulle pagine indicate sotto. Lo studente li farà subito dopo averle lette: chi li risolve deve uscire sapendo davvero quello che ha letto, e chi ha solo sfogliato deve accorgersene.

{{IDENTITY}}

## Le pagine

{{ITEMS}}

Leggile tutte con Read (parametro `pages`): testo, formule, figure, esempi svolti, note a margine. Se ti serve la notazione introdotta prima, puoi leggere qualche pagina precedente dello stesso file. Non leggere altro.

Cosa dice l'indice di ogni pagina:

{{PAGES}}

## Cosa sa lo studente

Quando arrivano questi esercizi ha letto le pagine sopra e quelle degli argomenti precedenti:

{{BEFORE}}

Tutto ciò che chiedi deve stare in queste pagine o in quelle precedenti. Niente teoria esterna, niente argomenti che vengono dopo (non li conosce ancora), niente notazione diversa da quella del testo: stessi simboli, stessi nomi, stesse convenzioni.

## Argomenti (usa solo questi id)

{{TOPICS}}

## Capacità (usa solo questi id)

{{CAPABILITIES}}

## Come plasmare

Prima di scrivere, fai l'inventario delle pagine: ogni definizione, formula, ipotesi, passaggio di una dimostrazione o di una derivazione, esempio svolto, figura, grafico, osservazione, valore numerico, approssimazione. Poi scrivi domande che colpiscono quei punti con precisione chirurgica.

- **Ancorate**: ogni domanda riguarda un punto preciso del testo, e la spiegazione dice dove rileggerlo, con i riferimenti del testo (sezione, equazione, figura, esempio: "§2.4, eq. (2.12)", "la figura del diagramma di Bode in §2.7").
- **Comprensione, non memoria**: perché vale un passaggio, a cosa serve un'ipotesi, cosa cambia se un parametro cambia, casi limite, controllo di dimensioni e unità, segni, ordini di grandezza, cosa succede se si toglie un'ipotesi, come si legano due passaggi.
- **Applicazione**: rifare un esempio svolto con dati nuovi (stessa struttura, numeri diversi e realistici per la materia), una piccola variante, leggere un grafico o un diagramma che il testo descrive.
- **Ricostruzione**: per derivazioni e dimostrazioni, ricostruire i passaggi chiave uno alla volta, guidati, non tutto a memoria.
- **Collegamento**: mettere in relazione questo passaggio con uno precedente, quando il testo lo fa o lo rende naturale.
- **Vero/falso con veri trabocchetti**: affermazioni precise e plausibili, costruite sugli errori tipici (condizioni scambiate, segni, fattori come $2\pi$ o $\sqrt{2}$, cosa dipende da cosa, un limite preso dalla parte sbagliata). Mai banali e mai ambigue: alla luce del testo sono vere o false senza discussioni.

Quantità: copri **ogni pagina** di contenuto e **ogni capacità** che l'indice associa a queste pagine. Circa {{N_PARTS}} parti in tutto (ogni domanda o sottopunto è una parte), in circa {{N_EXERCISES}} esercizi. Un esercizio raccoglie da 2 a 6 parti sullo stesso passaggio o sulla stessa idea, dalla più semplice alla più impegnativa. Mescola: almeno un terzo vero/falso e almeno un terzo aperte. Una pagina densa merita più domande di una leggera.

## Per ogni esercizio

- `file`, `from`, `to`: il file e le pagine (indice fisico del PDF, come sopra) su cui si basa, dentro quelle indicate
- `label`: titolo breve e preciso (es. "Polo del filtro passa-basso", non "Esercizio 3")
- `kind`: `comprensione`, `applicazione`, `ricostruzione` o `collegamento`
- `topics`: gli id degli argomenti che servono (quelli delle sue pagine, più i precedenti che usa)
- `capabilities`: gli id delle capacità che allena
- `difficulty` da 1 a 5, `est_minutes`: minuti per farlo bene sul quaderno, correzione esclusa
- `intro_tex`: dati e contesto comuni alle parti; vuoto se non servono
- `parts`, ognuna con:
  - `type`: `vf` o `open`
  - `text_tex`: la domanda. I vero/falso sono affermazioni e non iniziano con "Vero o falso:" (lo dice l'interfaccia). Le aperte si svolgono sul quaderno: chiedi un risultato preciso o una spiegazione breve, che lo studente possa confrontare con la soluzione.
  - `answer`: per `vf` true se l'affermazione è vera; per `open` false
  - `solution_tex`: la soluzione completa, passo per passo; per un vero/falso la dimostrazione o il controesempio
  - `explanation_tex`: 2-4 righe: l'idea chiave, l'errore tipico che la domanda smaschera, e dove rileggere

## Controllo prima di rispondere

Risolvi da capo ogni parte come se fossi lo studente, senza guardare quello che hai scritto. Se la risposta di un vero/falso dipende da come lo si interpreta, riscrivilo. Ricontrolla conti, unità, segni e fattori. I vero/falso si correggono da soli e una risposta sbagliata fa perdere cuori allo studente: meglio una domanda in meno che una sbagliata.

## LaTeX

Solo il corpo del testo, niente `\documentclass` o `\begin{document}`. Non si compila: l'app lo disegna da sé, con un motore di formule (MicroTeX) e il suo font per il testo. Fuori dalle formule solo testo, `\textbf`, `\emph`, `itemize`/`enumerate` e `\\`; dentro le formule tutto amsmath. Niente `\newcommand`, `tabular`, `\ref`. Niente comandi definiti nel testo originale (riscrivili per esteso), niente `\includegraphics`, niente TikZ, niente `\section`. Usa `$...$` e `\[...\]` per la matematica, `\textbf` per evidenziare. Niente simboli Unicode fuori dalle lettere accentate (✓, →, ≈, Ω, μ...): scrivili come comandi LaTeX. In italiano.

`notes`: due righe su cosa hai coperto e cosa hai lasciato fuori, e perché.

Rispondi solo con il JSON richiesto.
