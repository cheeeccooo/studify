Componi il **Test del Padrone** su un argomento: una prova in trentesimi, che si supera con 18. Superarla vuol dire essere padroni dell'argomento. Prima del test lo studente vede un esercizio per tipo con la soluzione: scegli anche quelli.

{{IDENTITY}}

Argomento: **{{TOPIC}}**

## I tipi di esercizio dell'argomento

{{TYPES}}

## Le capacità dell'argomento

{{CAPABILITIES}}

## Gli esercizi che hai a disposizione

Ogni riga: id | livello | tipo | capacità | minuti | difficoltà | esame o no | testo.

Livello: 1 = del set essenziale, mai fatto. 2 = non essenziale, mai fatto. 3 = sbagliato in precedenza. 4 = già fatto giusto.

{{CANDIDATES}}

## Regole

- `examples`: un esercizio per **ogni** tipo dell'argomento, da mostrare con la soluzione prima del test; se i tipi sono meno di {{MIN_EXAMPLES}}, un secondo esercizio per tipo (diverso dal primo, che mostri un'altra variante del metodo) finché non se ne hanno {{MIN_EXAMPLES}}, se ci sono. Scegli per ogni tipo l'esercizio più rappresentativo di ciò che l'argomento chiede all'esame: deve far vedere il metodo che servirà nel test, non un caso marginale. Di preferenza non essenziali.
- `picks`: gli id degli esercizi del test, nell'ordine in cui li affronterà. Ci deve essere **almeno un esercizio per ogni tipo** dell'argomento; aggiungine altri se servono a coprire le capacità o a dare una difficoltà da esame. La durata non ha un limite: è la somma dei minuti degli esercizi scelti, quella che serve e non di più.
- Gli esercizi del test sono diversi da quelli mostrati in `examples`; solo se un tipo ha un esercizio solo, quello va in entrambi.
- Di preferenza nel test si usano prima gli esercizi di livello 1, poi 2, poi 3, poi 4. Non è una gerarchia rigida: se per coprire ciò che serve è meglio un esercizio di un livello dopo, prendilo.
- `new_capabilities`: gli id delle capacità che nessun esercizio disponibile copre abbastanza bene: per quelle il Demiurgo scriverà esercizi nuovi. Lascialo vuoto se bastano quelli che ci sono, com'è di norma.

Rispondi solo con il JSON richiesto: `examples`, `picks` e `new_capabilities`.
