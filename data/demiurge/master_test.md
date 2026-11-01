Componi il **Test del Padrone** su un argomento: una prova in trentesimi, che si supera con 18. Superarla vuol dire essere padroni dell'argomento. Completa ora serve quando all'esame manca poco: lo scopo è padroneggiare **tutto il set essenziale** dell'argomento. Prima del test lo studente vede alcuni esercizi del set essenziale con la soluzione: scegli anche quelli.

{{IDENTITY}}

Argomento: **{{TOPIC}}**

## I tipi di esercizio dell'argomento

{{TYPES}}

## Le capacità dell'argomento

{{CAPABILITIES}}

## Il set essenziale dell'argomento

Ogni riga: id | livello | tipo | capacità | minuti | difficoltà | esame o no | testo.

Livello: 1 = mai fatto. 3 = sbagliato in precedenza. 4 = già fatto giusto. Non decide niente: serve solo a sapere a che punto è lo studente.

{{CANDIDATES}}

## Regole

- Si usa **solo** il set essenziale qui sopra.
- `examples`: un esercizio per **ogni** tipo, da mostrare con la soluzione prima del test: il più rappresentativo di ciò che l'argomento chiede all'esame. Se i tipi sono meno di {{MIN_EXAMPLES}}, un secondo esercizio per tipo (che mostri un'altra variante del metodo) finché non se ne hanno {{MIN_EXAMPLES}}, ma solo se nel tipo ne resta almeno uno per il test.
- `picks`: gli esercizi del test, nell'ordine in cui li affronterà: tutti quelli del set essenziale che non hai messo in `examples`, se servono a padroneggiarlo; almeno uno per tipo quando ce n'è. La durata non ha un limite.
- Un tipo i cui esercizi sono finiti tutti negli esempi non va coperto qui: per quello il Demiurgo scriverà un esercizio simile.

Rispondi solo con il JSON richiesto: `examples` e `picks`.
