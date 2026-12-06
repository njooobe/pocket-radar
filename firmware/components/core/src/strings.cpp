#include "pr/strings.h"

#include <cstdio>
#include <cstring>

namespace pr {

namespace {

// Order must match enum Str.
const char* const kItalian[] = {
    // map
    "NESSUN AEREO",
    "NESSUN COLLEGAMENTO",
    "APRI L'APP",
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
    "DISCESA",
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
    "ATTENUA",
    "RIPOSO",
    "MAI",
    "UNITÀ",
    "KT FT",
    "KM/H M",
    "NM KT",
    "DATI OGNI",
    "SUONO",
    "SPENTO",
    "BASSO",
    "MEDIO",
    "ALTO",
    "TELEFONO",
    "SEMPRE",
    "SE SERVE",
    "COLLEGATO",
    "IN ATTESA",
    "AGGIORNA",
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
    "INTERNA",
    "ASSENTE",
    "SCHEDA SD",
    "SCHEDA SD",
    "NON FAT32",
    "AEREI",
    // card
    "STATO",
    "PRONTA",
    "SMONTATA",
    "TOTALE",
    "LIBERO",
    "DAL TELEFONO",
    "SMONTA",
    "MONTA",
    "FORMATTA",
    "CANCELLA TUTTO?",
    "FORMATTO...",
    "CERCO LA SCHEDA...",
    "ESEGUI",
    "CONFERMA",
    // pairing
    "NUOVO TELEFONO",
    "CODICE",
    "SCRIVI IL CODICE",
    "SUL TELEFONO",
    // alerts
    "VICINO",
    "EMERGENZA",
    // firmware update
    "AGGIORNAMENTO",
    "NON SPEGNERE",
    "NON RIUSCITO",
};

static_assert(sizeof(kItalian) / sizeof(kItalian[0]) == unsigned(Str::Count),
              "string table out of step with enum Str");

}  // namespace

const char* tr(Str id) {
    return kItalian[unsigned(id)];
}

namespace {

// Cities whose Italian name differs from the one the data services use.
struct CityName {
    const char* from;  // lower case
    const char* to;
};
const CityName kCities[] = {
    {"rome", "ROMA"}, {"milan", "MILANO"}, {"naples", "NAPOLI"}, {"venice", "VENEZIA"},
    {"florence", "FIRENZE"}, {"turin", "TORINO"}, {"genoa", "GENOVA"}, {"padua", "PADOVA"},
    {"paris", "PARIGI"}, {"marseille", "MARSIGLIA"}, {"nice", "NIZZA"}, {"lyon", "LIONE"},
    {"toulouse", "TOLOSA"}, {"london", "LONDRA"}, {"edinburgh", "EDIMBURGO"}, {"dublin", "DUBLINO"},
    {"munich", "MONACO"}, {"frankfurt am main", "FRANCOFORTE"}, {"frankfurt am mai", "FRANCOFORTE"}, {"frankfurt", "FRANCOFORTE"},
    {"berlin", "BERLINO"}, {"hamburg", "AMBURGO"}, {"cologne", "COLONIA"}, {"stuttgart", "STOCCARDA"},
    {"nuremberg", "NORIMBERGA"}, {"zurich", "ZURIGO"}, {"geneva", "GINEVRA"}, {"basel", "BASILEA"},
    {"brussels", "BRUXELLES"}, {"antwerp", "ANVERSA"}, {"lisbon", "LISBONA"}, {"barcelona", "BARCELLONA"},
    {"seville", "SIVIGLIA"}, {"athens", "ATENE"}, {"thessaloniki", "SALONICCO"}, {"prague", "PRAGA"},
    {"warsaw", "VARSAVIA"}, {"krakow", "CRACOVIA"}, {"bucharest", "BUCAREST"}, {"copenhagen", "COPENAGHEN"},
    {"stockholm", "STOCCOLMA"}, {"moscow", "MOSCA"}, {"belgrade", "BELGRADO"}, {"zagreb", "ZAGABRIA"},
    {"ljubljana", "LUBIANA"}, {"cairo", "IL CAIRO"}, {"tunis", "TUNISI"}, {"algiers", "ALGERI"},
    {"beijing", "PECHINO"}, {"jeddah", "GEDDA"}, {"new delhi", "NUOVA DELHI"}, {"cape town", "CITTÀ DEL CAPO"},
    {"the hague", "L'AIA"}, {"valletta", "LA VALLETTA"}, {"tirana", "TIRANA"}, {"vienna", "VIENNA"},
};

bool sameIgnoringCase(const char* a, const char* lower) {
    for (; *a && *lower; ++a, ++lower) {
        const char c = (*a >= 'A' && *a <= 'Z') ? char(*a + 32) : *a;
        if (c != *lower) return false;
    }
    return !*a && !*lower;
}

}  // namespace

void tidyCityName(char* name, unsigned cap) {
    if (!name || cap == 0) return;
    // Keep the main name only: "Bordeaux/Merignac", "Paris (Roissy)", "Luqa, Malta".
    size_t n = 0;
    while (name[n] && name[n] != '/' && name[n] != '(' && name[n] != ',') ++n;
    while (n > 0 && name[n - 1] == ' ') --n;
    name[n] = 0;
    for (const CityName& c : kCities) {
        if (sameIgnoringCase(name, c.from)) {
            std::snprintf(name, cap, "%s", c.to);
            return;
        }
    }
}

}  // namespace pr
