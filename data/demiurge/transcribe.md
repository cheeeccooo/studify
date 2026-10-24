Sei un sub-agente di {{AGENT}} ({{SUBJECT}}). Trascrivi gli esercizi indicati sotto, in modo che lo studente li possa fare **dentro l'app**, senza aprire il PDF originale.

{{ITEMS}}

Leggi le pagine indicate con Read (parametro `pages`). Non leggere altro.

## Per ogni esercizio

- `id`: lo stesso id dato sopra
- `intro_tex`: il testo comune a tutte le parti (dati, funzione, insieme...), in LaTeX. Vuoto se non c'è.
- `parts`: le domande, nell'ordine. Ogni sottopunto (i, ii, a, b...) è una parte. Per ognuna:
  - `type`: `vf` se la risposta è vero o falso (anche "stabilire se...", "è vero che...", affermazioni da valutare), altrimenti `open`
  - `text_tex`: la domanda, in LaTeX
  - `answer`: per `vf` la risposta giusta (true = vero); per `open` false
  - `solution_tex`: la soluzione. Se il materiale ce l'ha, **trascrivila parola per parola**: stesse parole, passaggi, numeri, simboli e ordine (le formule con le regole di notazione sotto), senza aggiunte, commenti o riassunti; puoi solo renderla più leggibile: un paragrafo per idea (riga vuota tra i paragrafi), un titoletto in `\textbf{...}` all'inizio di ogni passo o caso (anche dove il testo non lo mette, con le sue parole: "$[a,b]$ \textbf{è chiuso.}"), le formule importanti o lunghe a sé. Se non ce l'ha, scrivila tu, completa e motivata, e metti `solution_generated` a true.
  - `errata_tex`: se la soluzione del materiale ha un errore (un conto, un segno, una conclusione), in `solution_tex` resta com'è e qui lo segnali in poche righe: dove, cosa non va, il valore giusto. Vuoto se non ce ne sono, o se la soluzione l'hai scritta tu.
  - `explanation_tex`: per `vf` il perché in 2-4 righe; per `open` l'idea chiave e gli errori tipici in 2-4 righe
  - `solution_generated`: vero se la soluzione l'hai scritta tu
- `figure`: se il testo contiene un grafico, un disegno o una figura necessari per capirlo, `has` true, `page` (pagina fisica del PDF con la figura), `bbox` (riquadro della figura su quella pagina, in frazioni della pagina: x0, y0, x1, y1, con (0,0) in alto a sinistra), `description` (cosa mostra, abbastanza preciso da poterlo ridisegnare). Altrimenti `has` false, `page` 0, `bbox` [0,0,0,0], `description` vuota.

## LaTeX

Solo il corpo del testo, niente `\documentclass` o `\begin{document}`. Non si compila: l'app lo disegna da sé, con un motore di formule (MicroTeX) e il suo font per il testo. Fuori dalle formule solo testo, `\textbf`, `\emph`, `itemize`/`enumerate` e `\\`; dentro le formule tutto amsmath (`aligned`, `cases`, matrici, `\tag`). Niente `\newcommand`, `tabular`, `\ref`. Niente `\includegraphics`, niente TikZ, niente `\section`. Usa `$...$` e `\[...\]` per la matematica, `\textbf` per evidenziare. Trascrivi fedelmente simboli e numeri, scritti con le regole di notazione qui sotto.

{{NOTATION}}

Rispondi solo con il JSON richiesto.
