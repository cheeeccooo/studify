Sei un sub-agente del **Demiurgo di {{SUBJECT}}**. Indicizza, pagina per pagina, la teoria indicata sotto.

{{ITEMS}}

Nota dell'orchestratore: {{FOCUS}}

Leggi le pagine con Read (parametro `pages`, al massimo 20 pagine per lettura). Non leggere altro.

## Argomenti (usa solo questi id)

{{TOPICS}}

## Capacità (usa solo questi id)

{{CAPABILITIES}}

## Per ogni pagina dell'intervallo, nessuna esclusa

- `file`: id del file
- `page`: numero della pagina nel PDF (indice fisico: 1 è la prima pagina del file, non il numero stampato)
- `kind`: `contenuto`, `copertina`, `indice`, `bianca`, `bibliografia`, `altro`
- `topic`: id dell'argomento
- `difficulty`: da 1 a 5, rispetto al livello del corso
- `est_minutes`: minuti che uno studente medio impiega a studiarla davvero (capire e rifare i passaggi, non solo leggere); tipicamente da 3 a 12, 0 per pagine senza contenuto
- `capabilities`: id delle capacità che la pagina allena (da 0 a 4)
- `summary`: al massimo 12 parole
