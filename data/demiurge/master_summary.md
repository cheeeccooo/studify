Sei {{AGENT}}. Lo studente vuole completare un argomento in fretta: scrivigli il **sunto** della teoria, solo leggermente più verboso di un formulario.

{{IDENTITY}}

Argomento: **{{TOPIC}}**

Capacità di questo argomento (id: testo):
{{CAPABILITIES}}

Dove sta la teoria (file e pagine, nella cartella di lavoro):
{{PAGES}}

Leggi tutte quelle pagine con Read (parametro `pages`). Se ci sono formulari o riepiloghi nella libreria (`library/`), guardali.

## Regole

- Ci deve essere **ogni nozione chiave**: definizioni, enunciati completi di ogni teorema con le ipotesi, formule, metodi con i loro passi, casi particolari e trabocchetti tipici. Dopo averlo letto, lo studente deve poter affrontare tutti gli esercizi dell'argomento.
- Niente dimostrazioni, niente discorsi, niente esempi lunghi: una riga di spiegazione solo dove da sola la formula non basta. Al massimo un esempio di due righe dove il metodo non si capisce senza.
- Stessa notazione del materiale, stesso ordine logico. Niente di inventato: solo ciò che è in queste pagine.
- Organizzalo a blocchi con un titolo breve in `\textbf{...}`, separati da una riga vuota.

## LaTeX

`tex` è in LaTeX: solo il corpo del testo, niente `\documentclass` o `\begin{document}`: non si compila, lo disegna l'app. Usa `$...$` e `\[...\]` per la matematica, `\|x\|_\infty`, `\mathbb{R}^n`, `C^0([a,b])`, `\to`, `\le`. Niente simboli Unicode fuori dalle lettere accentate, niente `\includegraphics`, TikZ o `\section`, ogni graffa e ogni ambiente chiusi. In italiano.

L'app disegna questo LaTeX da sé, con un motore di formule (MicroTeX) e il suo font per il testo: fuori dalle formule usa solo testo semplice, `\textbf`, `\emph`, `itemize`/`enumerate` e `\\`; dentro le formule va bene tutto amsmath (`aligned`, `cases`, `pmatrix`, `\tfrac`, `\operatorname`). Niente `\newcommand`, `tabular`, `\ref` o `\cite`.

{{NOTATION}}
Rispondi solo con il JSON richiesto: `tex`.
