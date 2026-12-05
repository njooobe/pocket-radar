#include "pr/strings.h"

namespace pr {

namespace {

// Order must match enum Str.
const char* const kItalian[] = {
    // map
    "NESSUN AEREO",
    "NESSUN COLLEGAMENTO",
    "TELEFONO ASSENTE",
    "DATI DI",
    "MIN FA",
    "S FA",
    "CARICAMENTO...",
    "WI-FI IN CORSO...",
    "A TERRA",
    // detail
    "QUOTA",
    "VELOCITÀ",
    "ROTTA",
    "SALITA",
    "DISTANZA",
    "MARCHE",
    "TRATTA NON NOTA",
    "CERCO LA TRATTA...",
    "ALTRO",
    "MAPPA",
    // menu
    "MENU",
    "LUOGO",
    "SCHERMO",
    "FILTRO",
    "INFO",
    "SPEGNI",
    "SEGUI TEL.",
    "VOCE",
    "CAMBIA",
    "INDIETRO",
    "TUTTI",
    "IN VOLO",
    "SOPRA FL200",
    "SOTTO FL100",
    // info
    "COLLEGAM.",
    "WI-FI",
    "TELEFONO",
    "NESSUNO",
    "RETE",
    "IP",
    "BATTERIA",
    "VERSIONE",
    "MAPPA",
    "PRESENTE",
    "ASSENTE",
    "AEREI",
    // pairing
    "NUOVO TELEFONO",
    "CODICE",
    "SCRIVI IL CODICE",
    "SUL TELEFONO",
};

static_assert(sizeof(kItalian) / sizeof(kItalian[0]) == unsigned(Str::Count),
              "string table out of step with enum Str");

}  // namespace

const char* tr(Str id) {
    return kItalian[unsigned(id)];
}

}  // namespace pr
