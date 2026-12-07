// SPDX-License-Identifier: GPL-3.0-or-later
// Rendering des Bildschirm-Modells auf das 7,5″-E-Paper (800×480, UC8179, GxEPD2).
#pragma once

#include "refresh.h"
#include "screen.h"

namespace display {

// Zeichnet das Modell (Vollbild-Refresh) und legt das Panel danach in Hibernate.
// Erwartet eingeschaltete Versorgung (hw::railOn()).
void show(const since::ScreenModel& m);

// Zeichnet nach der Entscheidung von since::decideRefresh: FULL wie show(m), PARTIAL als
// Teil-Refresh im Fenster d.window. shown ist das Modell, das gerade auf dem Panel steht
// (since::RefreshState::shown); es wird als „altes Bild“ in den Controller geschrieben.
// Gibt den tatsächlich ausgeführten Modus zurück (PARTIAL fällt bei Speichermangel auf FULL
// zurück), damit der Aufrufer den richtigen Zustand merkt.
since::RefreshMode show(const since::ScreenModel& m, const since::RefreshDecision& d,
                        const since::ScreenModel& shown);

}  // namespace display
