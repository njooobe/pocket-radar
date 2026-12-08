#include "pr/strings.h"

#include <cstddef>

namespace pr {

namespace {

// Order must match enum Str.
const char* const kEnglish[] = {
    // map
    "NO AIRCRAFT",
    "NO CONNECTION",
    "OPEN THE APP",
    "DATA FROM",
    "MIN AGO",
    "S AGO",
    "LOADING...",
    "JOINING WI-FI...",
    "ON GROUND",
    // detail
    "ALTITUDE",
    "SPEED",
    "TRACK",
    "CLIMB",
    "DESCENT",
    "DISTANCE",
    "REGISTRATION",
    "ROUTE UNKNOWN",
    "FINDING ROUTE...",
    "PAGE",
    "MAP",
    // the page about its route
    "FLOWN",
    "TO GO",
    "TIME LEFT",
    "ARRIVAL",
    // the aircraft's own page
    "KIND",
    "SEAPLANE",
    "AMPHIBIAN",
    "HELICOPTER",
    "GYROCOPTER",
    "TILTROTOR",
    "ENGINES",
    "JET",
    "TURBOPROP",
    "TURBINE",
    "PISTON",
    "ELECTRIC",
    "ELECTRIC",
    "ROCKET",
    "NONE",
    "WEIGHT",
    "LIGHT",
    "MEDIUM",
    "HEAVY",
    "SUPER",
    "ADDRESS",
    "TYPE NOT KNOWN",
    // menu
    "MENU",
    "PLACE",
    "SCREEN",
    "FILTER",
    "INFO",
    "POWER OFF",
    "DIM",
    "SLEEP",
    "AUTO OFF",
    "TRAILS",
    "SELECTED",
    "ALL",
    "RADAR",
    "MAP",
    "RUNWAYS",
    "OFF",
    "ON",
    "APPROACH",
    "RELIEF",
    "SHADED",
    "TINTED",
    "NEVER",
    "UNITS",
    "KT FT",
    "KM/H M",
    "NM KT",
    "DATA EVERY",
    "SOUND",
    "OFF",
    "LOW",
    "MEDIUM",
    "HIGH",
    "PHONE",
    "ALWAYS",
    "WHEN NEEDED",
    "CONNECTED",
    "WAITING",
    "UPDATE",
    "FOLLOW PHONE",
    "ITEM",
    "CHANGE",
    "BACK",
    "ALL",
    "AIRBORNE",
    "ABOVE FL200",
    "BELOW FL100",
    "LANGUAGE",
    "MOVE MAP",
    "SAVE PLACE",
    "MOVED",
    "PLACE SAVED",
    "ALREADY 6 PLACES",
    "TURN",
    "GO",
    // info
    "LINK",
    "WI-FI",
    "PHONE",
    "NONE",
    "NETWORK",
    "IP",
    "BATTERY",
    "VERSION",
    "MAP",
    "MAP \xC2\xA9 OPENSTREETMAP",
    "AIRCRAFT",
    "BUILT-IN",
    "MISSING",
    "SD CARD",
    "SD CARD",
    "NOT FAT32",
    "AIRCRAFT",
    // card
    "STATUS",
    "READY",
    "EJECTED",
    "TOTAL",
    "FREE",
    "FROM PHONE",
    "FROM WI-FI",
    "EJECT",
    "MOUNT",
    "FORMAT",
    "ERASE ALL?",
    "FORMATTING...",
    "FINDING CARD...",
    "DOWNLOAD DATA",
    "DOWNLOADING...",
    "DATA UPDATED",
    "DOWNLOAD FAILED",
    "DATA",
    "CHECKING...",
    "UP TO DATE",
    "NEW",
    "NO ANSWER",
    "FAILED",
    "OF",
    "DO IT",
    "CONFIRM",
    // pairing
    "NEW PHONE",
    "CODE",
    "TYPE THE CODE",
    "ON THE PHONE",
    // alerts
    "OVERHEAD",
    "EMERGENCY",
    "ANY KEY: CLOSE",
    // firmware update
    "UPDATING",
    "DON'T SWITCH OFF",
    "FAILED",
};

const char* const kItalian[] = {
    // map
    "NESSUN AEREO",
    "NON COLLEGATO",
    "APRI L'APP",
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
    "PAGINA",
    "MAPPA",
    // the page about its route
    "PERCORSI",
    "MANCANO",
    "TEMPO",
    "ARRIVO",
    // the aircraft's own page
    "TIPO",
    "IDROVOLANTE",
    "ANFIBIO",
    "ELICOTTERO",
    "AUTOGIRO",
    "CONVERTIPLANO",
    "MOTORI",
    "JET",
    "TURBOELICA",
    "A TURBINA",
    "A PISTONI",
    "ELETTRICO",
    "ELETTRICI",
    "A RAZZO",
    "NESSUNO",
    "PESO",
    "LEGGERO",
    "MEDIO",
    "PESANTE",
    "SUPER",
    "INDIRIZZO",
    "TIPO NON NOTO",
    // menu
    "MENU",
    "LUOGO",
    "SCHERMO",
    "FILTRO",
    "INFO",
    "SPEGNI",
    "ATTENUA",
    "RIPOSO",
    "SPEGNI DOPO",
    "TRACCE",
    "SELEZIONATO",
    "TUTTI",
    "RADAR",
    "MAPPA",
    "PISTE",
    "NO",
    "SÌ",
    "AVVICINAMENTO",
    "RILIEVO",
    "OMBRE",
    "TINTE",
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
    "LINGUA",
    "SPOSTA MAPPA",
    "SALVA LUOGO",
    "SPOSTATO",
    "LUOGO SALVATO",
    "GIÀ 6 LUOGHI",
    "GIRA",
    "VAI",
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
    "MAP \xC2\xA9 OPENSTREETMAP",  // as in English: with MAPPA the line would touch the edges
    "AEREI",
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
    "DAL WI-FI",
    "SMONTA",
    "MONTA",
    "FORMATTA",
    "CANCELLA TUTTO?",
    "FORMATTO...",
    "CERCO LA SCHEDA...",
    "SCARICA DATI",
    "SCARICO...",
    "DATI AGGIORNATI",
    "DOWNLOAD FALLITO",
    "DATI",
    "CONTROLLO...",
    "AGGIORNATI",
    "NUOVI",
    "NESSUNA RISPOSTA",
    "FALLITO",
    "DI",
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
    "UN TASTO: CHIUDI",
    // firmware update
    "AGGIORNAMENTO",
    "NON SPEGNERE",
    "NON RIUSCITO",
};

static_assert(sizeof(kEnglish) / sizeof(kEnglish[0]) == unsigned(Str::Count),
              "English table out of step with enum Str");
static_assert(sizeof(kItalian) / sizeof(kItalian[0]) == unsigned(Str::Count),
              "Italian table out of step with enum Str");

// Order must match enum Language.
const char* const* const kTables[] = {kEnglish, kItalian};
const char* const kLanguageNames[] = {"ENGLISH", "ITALIANO"};
static_assert(sizeof(kTables) / sizeof(kTables[0]) == unsigned(Language::Count), "a table for each language");
static_assert(sizeof(kLanguageNames) / sizeof(kLanguageNames[0]) == unsigned(Language::Count),
              "a name for each language");

Language s_language = Language::English;

}  // namespace

void setLanguage(Language language) {
    if (uint8_t(language) < uint8_t(Language::Count)) s_language = language;
}

Language language() {
    return s_language;
}

const char* languageName(Language language) {
    return kLanguageNames[uint8_t(language) < uint8_t(Language::Count) ? uint8_t(language) : 0];
}

const char* tr(Str id) {
    return kTables[uint8_t(s_language)][unsigned(id)];
}

namespace {

// Cities whose Italian name differs from the one the data services use.
struct CityName {
    const char* from;  // lower case
    const char* to;
};
const CityName kItalianCities[] = {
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

void trimCityName(char* name, unsigned cap) {
    if (!name || cap == 0) return;
    // Keep the main name only: "Bordeaux/Merignac", "Paris (Roissy)", "Luqa, Malta".
    size_t n = 0;
    while (n < cap - 1 && name[n] && name[n] != '/' && name[n] != '(' && name[n] != ',') ++n;
    while (n > 0 && name[n - 1] == ' ') --n;
    name[n] = 0;
}

const char* cityName(const char* name) {
    if (s_language == Language::Italian) {
        for (const CityName& c : kItalianCities) {
            if (sameIgnoringCase(name, c.from)) return c.to;
        }
    }
    return name;
}

}  // namespace pr
