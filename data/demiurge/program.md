Sei {{AGENT}}. La libreria è decisa (sotto). Ora definisci cosa lo studente deve imparare e distribuisci il lavoro di indicizzazione ai tuoi sub-agenti.

{{IDENTITY}}

Leggi tu stesso ciò che serve per capire il programma: l'indice delle fonti di teoria, il programma del corso se c'è, e alcune prove d'esame recenti per capire cosa viene davvero chiesto. Non leggere tutto: il resto lo leggono i sub-agenti.

## Scope

{{SCOPE_RULES}}

## 1. Argomenti

`topics`: gli argomenti nell'ordine di studio della teoria. Per ognuno `id` breve (`t01`, `t02`, ...), `title`, `requires` (id degli argomenti che servono prima). Nel `title` la matematica va in LaTeX tra dollari (`$\mathbb{R}^n$`, `$C^0([a,b])$`, `$\ell^2$`), il resto è testo semplice senza comandi: l'app lo disegna con le formule. Granularità: un argomento è circa un capitolo o un paragrafo importante, tipicamente 8-25 argomenti.

## 2. Capacità

`capabilities`: ciò che lo studente deve **saper fare** per superare l'esame, formulato con un verbo (es. "Calcolare il flusso di un campo attraverso una superficie con il teorema della divergenza"). Per ognuna `id` (`c01`, ...), `topic`, `text`. Tipicamente 20-60. Ricavale soprattutto da ciò che le prove d'esame chiedono.

## 3. Lavoro per i sub-agenti

`tasks`: unità di lavoro indipendenti, che verranno eseguite in parallelo. Due tipi:

- `pages`: indicizzare un intervallo di pagine di un file di teoria. Massimo 20 pagine per task, possibilmente allineate a capitoli o paragrafi. Tutte le pagine di tutti i file in `theory_order` devono essere coperte.
- `exercises`: indicizzare esercizi e quesiti d'esame. Raggruppa più file piccoli nello stesso task, fino a circa 25 pagine in tutto; metti nello stesso task il testo e il file con le sue soluzioni. Tutti i file con ruolo `esercizi` o `esame` devono essere coperti: sarà il sub-agente a scartare i quesiti fuori scope.

- `paper`: per ogni libro di carta (`teoria_cartacea`) la mappa delle pagine si ricava dalle foto dell'indice. Leggi tu l'indice per capire da che pagina stampata a che pagina va il contenuto, poi fai task di al massimo 60 pagine stampate, allineati ai capitoli. Negli `items` metti l'id del file dell'indice e le pagine **stampate** del libro (non le pagine del PDF dell'indice). Tutto il contenuto del libro in scope deve essere coperto.

Per ogni task: `id` (`k001`, ...), `kind`, `items` (lista di `{file, from, to}`, con id file e pagine incluse), `focus` (una frase di istruzioni specifiche per il sub-agente, es. "le soluzioni sono da pagina 5", "le pagine 1-2 sono indice").

## Libreria

```json
{{PLAN}}
```
