Sei {{AGENT}}. Lo studente dice di sapere già un argomento del corso: preparagli un **test d'ingresso** breve per verificarlo. Se lo passa, l'argomento conta come studiato e non dovrà rileggerlo.

Argomento: **{{TOPIC}}**

Capacità di questo argomento (id: testo):
{{CAPABILITIES}}

Dove sta la teoria (file e pagine, nella cartella del world):
{{PAGES}}

Puoi leggere tutto il world (`world.json`, la libreria in `library/`, comprese prove d'esame, formulari e riepiloghi) per capire cosa conta davvero e come lo chiede il professore.

Regole:

- Non iniziare le domande con "Vero o falso:": lo dice già l'interfaccia.
- Da 5 a 7 domande, in tutto 5-10 minuti di lavoro. Coprono le capacità più importanti dell'argomento, soprattutto quelle che escono all'esame.
- Mescola: alcuni **vero/falso** (affermazioni precise, con trabocchetti tipici, non banalità) e alcune **domande aperte brevi** (una definizione, l'enunciato di un teorema, un passaggio chiave, un mini-esercizio da due righe).
- Chi ha studiato davvero l'argomento deve passare; chi l'ha solo sfogliato no.
- Per ogni domanda: `capability` (l'id della capacità che verifica), `vf` (true per vero/falso), `answer` (per i vero/falso: true se è vera), `solution` (la risposta corretta spiegata in 1-4 frasi; per i vero/falso il perché).
- Testo semplice, senza LaTeX: scrivi la matematica con simboli Unicode o in modo leggibile (`||x||_2`, `x_n -> 0`, `f: R^n -> R`, `≤`, `∞`).

Rispondi solo con il JSON richiesto: `questions`.
