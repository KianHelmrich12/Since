// SPDX-License-Identifier: GPL-3.0-or-later
#include "display.h"

#include <Arduino.h>
// GxEPD2 verdeckt Adafruit_GFX::display() (ab Adafruit GFX 2.0 eine virtuelle Methode).
// Das betrifft nur den Fremd-Header; -Werror bleibt für unseren Code aktiv.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverloaded-virtual"
#include <GxEPD2_BW.h>
#pragma GCC diagnostic pop
#include <SPI.h>

#include <memory>
#include <new>

#include "board_ee04.h"
#include "render.h"

namespace display {
namespace {

using Panel = GxEPD2_750_GDEY075T7;  // 7,5″ 800×480, UC8179
GxEPD2_BW<Panel, Panel::HEIGHT>* g_epd = nullptr;

// initial = true: GxEPD2 löscht den Controller-RAM und macht den ersten Refresh voll
// (Einschalten). false: für den Teil-Refresh nach dem Deep Sleep; dann schreibt
// showPartial() das alte Bild selbst in den Controller.
void begin(bool initial = true) {
  if (g_epd != nullptr) return;
  SPI.begin(board::kEpdSck, board::kEpdMiso, board::kEpdMosi, board::kEpdCs);
  g_epd = new GxEPD2_BW<Panel, Panel::HEIGHT>(
      Panel(board::kEpdCs, board::kEpdDc, board::kEpdRst, board::kEpdBusy));
  g_epd->epd2.selectSPI(SPI, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  g_epd->init(0, initial);  // keine Debug-Ausgabe
  g_epd->setRotation(0);
}

}  // namespace

void show(const since::ScreenModel& m) {
  begin();
  g_epd->setFullWindow();
  g_epd->firstPage();
  do {
    render::draw(*g_epd, m);  // gleicher Code wie im Emulator
  } while (g_epd->nextPage());
  g_epd->hibernate();
}

// Teil-Refresh (GxEPD2_750_GDEY075T7: hasPartialUpdate und hasFastPartialUpdate, schnelle
// Wellenform aus dem OTP, differenziell: der Controller treibt nur Pixel, die sich zwischen
// „alt“ (RAM 0x10) und „neu“ (RAM 0x13) unterscheiden). Nach dem Deep Sleep sind beide RAMs
// leer (Panel in Hibernate, Versorgung aus), daher:
//   1. das Bild, das auf dem Panel steht (shown), über render::draw in einen Puffer rendern
//      und als „alt“ UND „neu“ komplett schreiben – außerhalb des Fensters gibt es dann
//      keinen Unterschied, dort ändert sich nichts,
//   2. das neue Modell im Teilfenster (x/w auf 8 px ausgerichtet) schreiben und refreshen.
// GxEPD2 1.6.9 refresht bei diesem Panel ohne 0x91-Partialmodus (usePartialUpdateWindow =
// false); Schritt 1 sorgt dafür, dass das trotzdem nur das Fenster verändert.
since::RefreshMode show(const since::ScreenModel& m, const since::RefreshDecision& d,
                        const since::ScreenModel& shown) {
  if (d.mode != since::RefreshMode::kPartial || d.window.empty()) {
    show(m);
    return since::RefreshMode::kFull;
  }
  // 48 KB für das alte Bild; ohne Speicher lieber voll zeichnen als Müll anzeigen.
  std::unique_ptr<GFXcanvas1> previous(new (std::nothrow) GFXcanvas1(Panel::WIDTH, Panel::HEIGHT));
  if (!previous || previous->getBuffer() == nullptr) {
    Serial.println("display: no memory for partial refresh, full refresh");
    show(m);
    return since::RefreshMode::kFull;
  }
  render::draw(*previous, shown);  // Bit 1 = weiß wie im GxEPD2-Puffer

  begin(false);
  g_epd->epd2.writeImageToPrevious(previous->getBuffer(), 0, 0, Panel::WIDTH, Panel::HEIGHT);
  g_epd->epd2.writeImage(previous->getBuffer(), 0, 0, Panel::WIDTH, Panel::HEIGHT);
  previous.reset();

  const since::Rect w = since::alignToController(d.window);
  g_epd->setPartialWindow(w.x, w.y, w.w, w.h);
  g_epd->firstPage();
  do {
    render::draw(*g_epd, m);  // gleicher Code wie im Emulator; GxEPD2 schneidet aufs Fenster zu
  } while (g_epd->nextPage());
  g_epd->hibernate();
  return since::RefreshMode::kPartial;
}

}  // namespace display
