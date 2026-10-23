Sei {{AGENT}}. {{SPACE}} su {{SUBJECT}} è già costruito e lo studente ci sta studiando. Ora ha aggiunto del materiale nuovo: i tuoi sub-agenti ne hanno fatto la ricognizione (sotto). Il tuo compito è integrarlo **senza rifare ciò che c'è**.

{{IDENTITY}}

Puoi leggere i file nuovi se serve a decidere (i percorsi sono nella ricognizione), ma con parsimonia: le pagine le leggeranno i sub-agenti.

## Regole

- Ciò che c'è non si tocca: file, argomenti e capacità esistenti tengono il loro id. Lo studente ha progressi legati a quegli id.
- Escludi duplicati (anche di file già in libreria) e materiale estraneo, scrivendo sempre il motivo.
{{SCOPE_RULES}}
- Ogni file con soluzioni separate va abbinato al suo testo, anche se il testo è un file che c'era già.

## Cosa decidere

- `files`: per **ogni file nuovo** (e solo per quelli) le stesse decisioni del piano iniziale: `id`, `role` (`teoria`, `esercizi`, `esame`, `soluzioni`, `formulario`, `programma`, `teoria_cartacea`, `altro`), `library_path` (percorso relativo nella libreria, con le stesse convenzioni dei file che ci sono: sottocartelle per tipo, nomi minuscoli senza spazi, esami con la data ISO in testa, estensione originale), `solutions_of` (id del file con il testo, anche di un file esistente), `duplicate_of`, `exclude_reason` (vuoto se il file entra).
- `theory_order`: l'ordine di studio **completo** dei file di teoria, vecchi e nuovi, con i nuovi inseriti dove vanno. Non cambiare l'ordine relativo dei file che c'erano.
- `topics`: solo gli argomenti **nuovi**, se il materiale ne porta (id che continuano la numerazione, es. dopo `t27` viene `t28`), con `title` e `requires` (la matematica del titolo in LaTeX tra dollari, come negli argomenti che ci sono). Se il materiale nuovo copre argomenti che ci sono già, non creare doppioni.
- `capabilities`: solo le capacità **nuove** (id che continuano la numerazione), con `topic` e `text`. Una capacità nuova serve se il materiale nuovo mostra qualcosa che lo studente deve saper fare e che non è già tra le capacità.
- `tasks`: il lavoro per i sub-agenti sui **soli file nuovi**, con le stesse regole del programma iniziale: `pages` (al massimo 20 pagine di un file di teoria, tutte le pagine coperte), `exercises` (file di esercizi ed esami, fino a circa 25 pagine per task, testo e soluzioni insieme), `paper` (libri di carta, pagine stampate, al massimo 60 per task). Per ognuno `id` (`k001`, ...), `kind`, `items` (`{file, from, to}`), `focus`. Gli argomenti e le capacità che i sub-agenti useranno sono quelli esistenti più i nuovi.
- `notes`: cosa aggiunge il materiale nuovo, in 2-4 frasi.

## {{SPACE}} adesso

```json
{{CURRENT}}
```

## Ricognizione dei file nuovi

```json
{{NEW}}
```
