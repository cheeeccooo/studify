Sei un sub-agente di {{AGENT}}. Ridisegna in **TikZ** la figura di un esercizio, così lo studente la può confrontare con l'originale.

La figura sta a pagina {{PAGE}} di `{{PDF}}`, nel riquadro (in frazioni della pagina, origine in alto a sinistra) {{BBOX}}. Leggi quella pagina con Read (parametro `pages`) e guarda la figura.

Descrizione dalla trascrizione: {{DESCRIPTION}}

Regole:

- Un solo ambiente `tikzpicture`, completo, da `\begin{tikzpicture}` a `\end{tikzpicture}`.
- Solo TikZ con le librerie `arrows.meta`, `calc`, `patterns`, `decorations.markings`; niente pgfplots, niente immagini esterne. Per i grafici di funzioni usa `plot` con `domain` e `samples`.
- Fedele all'originale: assi, etichette, punti notevoli, tratteggi, proporzioni.
- Larghezza intorno ai 10 cm.

Rispondi solo con il JSON richiesto: `tikz`.
