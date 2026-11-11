#pragma once

// Il volume di sistema, per l'allarme (DESIGN.md §4.5): se viene tolto, l'app se ne accorge. Finché si guarda, un
// thread lo chiede al sistema qualche volta al secondo: CoreAudio su macOS, l'endpoint audio su Windows, pactl (o
// amixer) su Linux.
namespace sysvol {

void watch(bool on); // comincia o smette di guardare
// 1: muto o volume a zero; 0: si sente; -1: non si sa (nessuna uscita, comandi mancanti) o non si sta guardando
int muted();

} // namespace sysvol
