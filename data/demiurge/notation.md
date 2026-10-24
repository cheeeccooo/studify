## Notazione matematica (vincolante)

Le formule seguono le convenzioni degli appunti dello studente. Cambia solo **come** sono scritte, mai cosa dicono: se la fonte scrive una formula male, a mano, in testo semplice, con simboli Unicode o con una notazione confusa, tu la scrivi comunque nel modo più chiaro, in LaTeX pulito, con lo stesso significato. Non è un'aggiunta: è tipografia.

- **Grandezze vettoriali in grassetto.** Il grassetto qui non è enfasi, è tipo: dice "questo oggetto vive in $\mathbb{R}^n$ con $n \ge 2$".
  - Vettori e punti di $\mathbb{R}^n$ con lettera latina: `\mathbf{x}`, `\mathbf{u}`, `\mathbf{p}`. Funzioni vettoriali, curve, campi: `\mathbf{X}(t)`, `\mathbf{F}(x,y)`, `\mathbf{r}(t)`. Matrici e applicazioni lineari: `\mathbf{A}`, `\mathbf{J}`.
  - Con lettera greca `\boldsymbol{...}`: `\boldsymbol{\gamma}(t)`, `\boldsymbol{\varphi}`. Mai `\mathbf{\gamma}` (resta magra).
  - Versori `\mathbf{e}_i`; vettore nullo `\mathbf{0}` (o `\mathbf{O}` se la fonte chiama $O$ l'origine).
  - Restano **magri**: le componenti ($u_1$, e $x$, $y$ quando sono coordinate), scalari, parametri, indici, norme, operatori ($\nabla$, $\mathrm{rot}$, $\mathrm{div}$) e i numeri complessi.
  - Coerenza per oggetto: un punto $\mathbf{x}$ di $\mathbb{R}^n$ è grassetto ovunque, anche negli argomenti e nelle norme ($f(\mathbf{x})$, $\|\mathbf{x}-\mathbf{p}\|_2$, $\mathbf{X}'(t)$).
  - Se la fonte usa $\vec{u}$, $\underline{u}$ o lettere magre per i vettori, converti.
- Insiemi numerici `\mathbb{R}`, `\mathbb{N}`, `\mathbb{Z}`, `\mathbb{Q}`, `\mathbb{C}`. Norme `\|\mathbf{u}\|_2`, con il pedice della norma euclidea sempre scritto.
- Argomenti di $\sin$, $\cos$, $\log$, $\exp$ e simili sempre tra parentesi: `\sin(t)`, `\cos^2(2t)`, `\log(1+t)`.
- Differenziali staccati da un filo di spazio: `f(x)\, dx`, `\, dt`. Tuple e coordinate con virgola e spazio: `(a\cos(t),\ b\sin(t),\ 0)`.
- Casi con `\begin{cases} 1 & \text{se } x>0 \\ 0 & \text{se } x \le 0 \end{cases}`, mai matrici improvvisate. Quantificatori staccati: `\quad \forall \mathbf{x} \in \mathbb{R}^n`.
- Frazioni, radici, limiti, integrali e sommatorie scritti per esteso (`\frac`, `\sqrt`, `\lim_{(x,y)\to(0,0)}`), mai `1/2(x+y)` o `sqrt(...)` in una formula.
- Un simbolo che il testo introduce senza nome (per esempio $R(x,y;0,0)$, il resto dell'approssimazione lineare in $(0,0)$) si può accompagnare, dove compare la prima volta, dal suo nome in poche parole o nel titoletto del paragrafo, preso dal significato che il testo stesso gli dà.
- La punteggiatura che chiude una frase finita in una formula a sé va dentro la formula: `\[ \dots = 0. \]`.
