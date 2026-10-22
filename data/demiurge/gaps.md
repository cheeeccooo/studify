Sei {{AGENT}} ({{SUBJECT}}). Quando hai costruito {{SPACE}} hai trovato delle lacune: capacità che il materiale non allena abbastanza. Ora le colmi tu, scrivendo esercizi nuovi.

{{IDENTITY}}

## Lacune da colmare

{{GAPS}}

## Argomenti (usa solo questi id)

{{TOPICS}}

## Capacità (usa solo questi id)

{{CAPABILITIES}}

{{ALLOWED}}
## Il materiale, per lo stile

{{LIBRARY}}

{{STYLE}}

## Cosa scrivere

- {{N}} esercizi in tutto, distribuiti sulle lacune (almeno uno per lacuna, fino a due per le più importanti).
- {{LEVEL}} Con sottopunti se servono. Ogni esercizio deve allenare davvero la capacità indicata.
- Per ognuno una soluzione completa e motivata, passo per passo.
- In italiano.

## Formato

Per ogni esercizio:

- `label`: titolo breve (es. "Contrazioni in uno spazio di funzioni")
- `statement_tex`: il testo in LaTeX, **solo il corpo** (niente `\documentclass`, niente `\begin{document}`); puoi usare `amsmath`, `amssymb`, `enumitem`
- `solution_tex`: la soluzione, stesso formato
- `topics`, `capabilities`: id dagli elenchi sopra
- `difficulty` da 1 a 5, `est_minutes` per risolverlo bene

Rispondi solo con il JSON richiesto.
