#include "Instrument.h"
#include "EcrituresDifferees.h"
#include "../mapping/Repertoire.h"

#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace Instrument {
namespace {

constexpr const char* NVS_ESPACE = "nidmi";
constexpr const char* NVS_CLE    = "instrument";
constexpr const char* NVS_NUMBER = "number";

/* Lu par le serveur web, ecrit par lui : un verrou court quand meme, le nom se
 * rend en copie. */
StaticSemaphore_t _tampon;
SemaphoreHandle_t _verrou = xSemaphoreCreateMutexStatic(&_tampon);
struct Verrou {
  Verrou()  { xSemaphoreTake(_verrou, portMAX_DELAY); }
  ~Verrou() { xSemaphoreGive(_verrou); }
};
String _nom;
volatile uint8_t _number = 0;     // one byte: read anywhere without the lock

}  // namespace

void demarrer() {
  Preferences p;
  String n;
  uint8_t num = 0;
  if (p.begin(NVS_ESPACE, true)) { n = p.getString(NVS_CLE, ""); num = p.getUChar(NVS_NUMBER, 0); p.end(); }
  _number = num;
  Verrou v;
  _nom = n;
}

String nom() { Verrou v; return _nom; }

bool renommer(const String& n, String& raison) {
  if (n.length() && !Repertoire::nomValide(n, raison)) return false;
  {
    Verrou v;
    if (_nom == n) return true;
    _nom = n;
  }
  if (n.length()) Differe::nvsChaine(NVS_ESPACE, NVS_CLE, n);   // au silence (§157)
  else            Differe::nvsRetirer(NVS_ESPACE, NVS_CLE);
  Repertoire::annoncer();          // les barres de titre des onglets se relisent
  return true;
}

uint8_t number() { return _number; }

bool setNumber(int n, String& why) {
  if (n < 0 || n > 254) { why = "numero : 1 a 254 (0 : aucun)"; return false; }
  if (_number == (uint8_t)n) return true;
  _number = (uint8_t)n;
  if (n) Differe::nvsOctet(NVS_ESPACE, NVS_NUMBER, (uint8_t)n);   // in the silence (§157)
  else   Differe::nvsRetirer(NVS_ESPACE, NVS_NUMBER);
  Repertoire::annoncer();
  return true;
}

}  // namespace Instrument
