#pragma once

// Kleine Bruecke zu Android-Funktionen (Java in ChessActivity). Auf dem PC tun die Funktionen nichts
// bzw. geben false zurueck – der Aufrufer waehlt dann den PC-Weg.

#include <string>

namespace chess::ui::android {

bool available();                                              // laeuft die App auf Android?
void vibrate(int ms);                                          // kurzes Ruckeln (Zug, Schach, ...)
bool shareText(const std::string& subject, const std::string& text);  // "Teilen"-Menue von Android

}  // namespace chess::ui::android
