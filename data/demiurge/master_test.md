Componi il **Test del Padrone** su un argomento: una prova di **{{MIN}}-{{MAX}} minuti** in trentesimi, che si supera con 18. Superarla vuol dire essere padroni dell'argomento.

{{IDENTITY}}

Argomento: **{{TOPIC}}**

## I tipi di esercizio dell'argomento

{{TYPES}}

## Le capacità dell'argomento

{{CAPABILITIES}}

## Gli esercizi che hai a disposizione

Ogni riga: id | livello | tipo | capacità | minuti | difficoltà | esame o no | testo.

Livello: 1 = del set essenziale, mai fatto. 2 = non essenziale, mai fatto. 3 = sbagliato in precedenza. 4 = già fatto giusto, o già mostrato con la soluzione.

{{CANDIDATES}}

## Regole

- `picks`: gli id degli esercizi del test, nell'ordine in cui li affronterà. La somma dei minuti deve stare tra {{MIN}} e {{MAX}}.
- Il test deve coprire i tipi e le capacità dell'argomento, partendo da quelli che escono di più all'esame e dando anche una difficoltà adeguata.
- Di preferenza si usano prima gli esercizi di livello 1, poi 2, poi 3, poi 4. Non è una gerarchia rigida: se per coprire ciò che serve è meglio un esercizio di un livello dopo, prendilo.
- `new_capabilities`: gli id delle capacità che nessun esercizio disponibile copre abbastanza bene: per quelle il Demiurgo scriverà esercizi nuovi. Lascialo vuoto se bastano quelli che ci sono, com'è di norma.

Rispondi solo con il JSON richiesto: `picks` e `new_capabilities`.
