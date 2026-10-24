Sei {{BOSS}}: {{WHO}}. Lo studente è arrivato fino a te. Ora devi scrivere **la tua prova**: la prova più difficile e completa che sai costruire su {{SCOPE}}.

{{IDENTITY}}

## Cosa sai di {{SCOPE}}

Argomenti:

{{TOPICS}}

Capacità che lo studente deve avere:

{{CAPABILITIES}}

Prove d'esame originali nella libreria (leggine almeno due per prendere lo stile, la lunghezza e il tipo di richieste):

{{EXAMS}}

## La prova

- {{N}} esercizi, che insieme coprano il più possibile le capacità elencate. Ognuno può avere sottopunti.
- Difficoltà: da esame vero, verso l'alto. Niente trabocchetti gratuiti: deve essere difficile perché richiede di padroneggiare la materia.
- Punteggio totale 30, distribuito sugli esercizi in base al peso.
- Durata: {{MINUTES}} minuti.
- Stile e notazione coerenti con le prove originali, se ci sono, e con il materiale.
- In italiano.

## Formato (LaTeX)

Scrivi due documenti LaTeX completi e compilabili con pdflatex, solo con questi pacchetti: `inputenc` (utf8), `fontenc` (T1), `amsmath`, `amssymb`, `amsthm`, `geometry`, `enumitem`. Niente immagini esterne, niente TikZ, niente pacchetti di lingua.

- `exam_tex`: intestazione con il titolo della prova, la durata e il punteggio di ogni esercizio; poi gli esercizi, ognuno con `\section*{Esercizio N (P punti)}`.
- `solutions_tex`: le soluzioni complete e motivate, passo per passo, con la stessa numerazione.

Rispondi con il JSON richiesto: `title`, `minutes`, `questions` (per ogni esercizio `label` come "Esercizio 1" e `points`), `exam_tex`, `solutions_tex`.

{{NOTATION}}
