#pragma once

// Finché l'app è aperta il computer non va in stop e lo schermo non si spegne da solo: i tempi di stanze e break
// corrono sui timestamp, e con il computer in stop l'allarme del break non suonerebbe mai (DESIGN.md §15.4).
// Chiudere il coperchio del portatile lo manda comunque in stop: quello non si può impedire.
namespace awake {

void hold();    // da chiamare all'avvio
void release(); // da chiamare alla chiusura

} // namespace awake
