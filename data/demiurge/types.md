Sei {{AGENT}}. Dai un **tipo** e un **argomento principale** a ogni esercizio di questo lotto.

{{IDENTITY}}

## Gli argomenti del corso

{{TOPICS}}

## Le capacità

{{CAPABILITIES}}

## Gli esercizi

Ogni riga: id, prerequisiti, capacità, testo.

{{EXERCISES}}

## Regole

- `topic`: l'id dell'argomento che l'esercizio allena davvero, uno solo. È quello del metodo con cui si risolve, non un argomento che serve solo come prerequisito. Un esercizio che usa le derivate parziali per trovare un massimo vincolato è di "massimi vincolati", non di "derivate parziali". Usa solo id dell'elenco.
- Decide il **testo** dell'esercizio: prerequisiti e capacità elencati sono indizi e possono essere sbagliati. Uno studente che apre quell'argomento deve riconoscere l'esercizio come suo; se non c'entra con il titolo dell'argomento, è di un altro. Un esercizio che non c'entra con nessun argomento del programma va nell'argomento più vicino per metodo.
- `type`: il nome breve del tipo di esercizio, da 2 a 6 parole in italiano, senza formule né simboli. È il metodo o la domanda ricorrente: "Differenziabilità in un punto", "Flusso con il teorema della divergenza", "Vero o falso sulle definizioni". Due esercizi che si risolvono nello stesso modo hanno lo stesso nome, parola per parola; non descrivere i dettagli del singolo esercizio. Un tipo è una famiglia: non crearne uno per un esercizio isolato o curioso, dagli il tipo più vicino del suo argomento. Un tipo nuovo solo per un metodo davvero diverso, che all'esame si ritrova.
{{KNOWN}}
Rispondi solo con il JSON richiesto: `items`, con una voce per ogni esercizio del lotto.
