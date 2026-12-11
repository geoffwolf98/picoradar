/*
 * PicoRadar - kinds of aircraft and airline names
 * Licence: 0BSD (see COPYING).
 */
#include <string.h>
#include <ctype.h>
#include "kinds.h"

/* ICAO airline codes: UK and European airlines first, then the long haul
 * carriers seen over the UK, then cargo, business and military */
static const struct airline {
	char code[4];
	const char *name;
	char kind;		/* 'a' airline, 'c' cargo, 'p' business / private, 'm' military */
} airlines[] = {
	{ "BAW", "British Airways", 'a' }, { "SHT", "British Airways", 'a' },
	{ "CFE", "BA CityFlyer", 'a' }, { "BAE", "BA Euroflyer", 'a' },
	{ "EZY", "easyJet", 'a' }, { "EJU", "easyJet Europe", 'a' }, { "EZS", "easyJet Switzerland", 'a' },
	{ "RYR", "Ryanair", 'a' }, { "RUK", "Ryanair UK", 'a' }, { "MAY", "Malta Air", 'a' },
	{ "LDM", "Lauda", 'a' }, { "RYS", "Buzz", 'a' },
	{ "VIR", "Virgin Atlantic", 'a' }, { "TOM", "TUI", 'a' }, { "TUI", "TUIfly", 'a' },
	{ "TFL", "TUI Netherlands", 'a' }, { "JAF", "TUI Belgium", 'a' },
	{ "EXS", "Jet2", 'a' }, { "LOG", "Loganair", 'a' }, { "AUR", "Aurigny", 'a' },
	{ "EIN", "Aer Lingus", 'a' }, { "EAI", "Emerald Airlines", 'a' }, { "BCY", "CityJet", 'a' },
	{ "WZZ", "Wizz Air", 'a' }, { "WUK", "Wizz Air UK", 'a' }, { "WMT", "Wizz Air Malta", 'a' },
	{ "WAZ", "Wizz Air Abu Dhabi", 'a' }, { "BEE", "Flybe", 'a' }, { "EFW", "BA Euroflyer", 'a' },
	{ "DLH", "Lufthansa", 'a' }, { "CLH", "Lufthansa CityLine", 'a' }, { "EWG", "Eurowings", 'a' },
	{ "AFR", "Air France", 'a' }, { "HOP", "Air France Hop", 'a' }, { "KLM", "KLM", 'a' },
	{ "KLC", "KLM Cityhopper", 'a' }, { "TRA", "Transavia", 'a' }, { "TVF", "Transavia France", 'a' },
	{ "IBE", "Iberia", 'a' }, { "IBS", "Iberia Express", 'a' }, { "VLG", "Vueling", 'a' },
	{ "AEA", "Air Europa", 'a' }, { "TAP", "TAP Air Portugal", 'a' }, { "SWR", "Swiss", 'a' },
	{ "EDW", "Edelweiss", 'a' }, { "AUA", "Austrian", 'a' }, { "BEL", "Brussels Airlines", 'a' },
	{ "SAS", "SAS", 'a' }, { "NAX", "Norwegian", 'a' }, { "NSZ", "Norwegian", 'a' },
	{ "NOZ", "Norwegian", 'a' }, { "FIN", "Finnair", 'a' }, { "ICE", "Icelandair", 'a' },
	{ "ITY", "ITA Airways", 'a' }, { "LOT", "LOT", 'a' }, { "CSA", "Czech Airlines", 'a' },
	{ "AEE", "Aegean", 'a' }, { "BTI", "airBaltic", 'a' }, { "ROT", "Tarom", 'a' },
	{ "THY", "Turkish Airlines", 'a' }, { "PGT", "Pegasus", 'a' }, { "SXS", "SunExpress", 'a' },
	{ "CXI", "Corendon", 'a' }, { "CAI", "Corendon", 'a' }, { "TCX", "Thomas Cook", 'a' },
	{ "AIZ", "Arkia", 'a' }, { "ELY", "El Al", 'a' }, { "RJA", "Royal Jordanian", 'a' },
	{ "UAE", "Emirates", 'a' }, { "QTR", "Qatar Airways", 'a' }, { "ETD", "Etihad", 'a' },
	{ "SVA", "Saudia", 'a' }, { "GFA", "Gulf Air", 'a' }, { "OMA", "Oman Air", 'a' },
	{ "KAC", "Kuwait Airways", 'a' }, { "MSR", "EgyptAir", 'a' }, { "RAM", "Royal Air Maroc", 'a' },
	{ "ETH", "Ethiopian", 'a' }, { "KQA", "Kenya Airways", 'a' }, { "SAA", "South African", 'a' },
	{ "AAL", "American", 'a' }, { "UAL", "United", 'a' }, { "DAL", "Delta", 'a' },
	{ "ACA", "Air Canada", 'a' }, { "TSC", "Air Transat", 'a' }, { "WJA", "WestJet", 'a' },
	{ "JBU", "JetBlue", 'a' }, { "SIA", "Singapore Airlines", 'a' }, { "CPA", "Cathay Pacific", 'a' },
	{ "AIC", "Air India", 'a' }, { "PIA", "PIA", 'a' }, { "ALK", "SriLankan", 'a' },
	{ "MAS", "Malaysia Airlines", 'a' }, { "THA", "Thai", 'a' }, { "VIA", "Vietnam Airlines", 'a' },
	{ "KAL", "Korean Air", 'a' }, { "JAL", "Japan Airlines", 'a' }, { "ANA", "ANA", 'a' },
	{ "CCA", "Air China", 'a' }, { "CES", "China Eastern", 'a' }, { "CSN", "China Southern", 'a' },
	{ "QFA", "Qantas", 'a' }, { "ANZ", "Air New Zealand", 'a' }, { "AZU", "Azul", 'a' },
	{ "TAM", "LATAM", 'a' }, { "AVA", "Avianca", 'a' }, { "AMX", "Aeromexico", 'a' },
	{ "UZB", "Uzbekistan Airways", 'a' }, { "AHY", "Azerbaijan Airlines", 'a' },
	{ "DHK", "DHL Air UK", 'c' }, { "BCS", "DHL (EAT Leipzig)", 'c' }, { "DHX", "DHL", 'c' },
	{ "FDX", "FedEx", 'c' }, { "UPS", "UPS", 'c' }, { "CLX", "Cargolux", 'c' },
	{ "GEC", "Lufthansa Cargo", 'c' }, { "BOX", "AeroLogic", 'c' }, { "ABR", "ASL Airlines", 'c' },
	{ "TAY", "ASL Belgium", 'c' }, { "NPT", "West Atlantic", 'c' }, { "SWN", "West Atlantic", 'c' },
	{ "CKS", "Kalitta", 'c' }, { "PAC", "Polar Air Cargo", 'c' }, { "GTI", "Atlas Air", 'c' },
	{ "MPH", "Martinair Cargo", 'c' }, { "AHK", "Air Hong Kong", 'c' }, { "CAO", "Air China Cargo", 'c' },
	{ "ABW", "AirBridgeCargo", 'c' }, { "ICV", "Cargolux Italia", 'c' }, { "QAC", "Qatar Cargo", 'c' },
	{ "MSX", "EgyptAir Cargo", 'c' }, { "CKK", "China Cargo", 'c' }, { "SQC", "Singapore Cargo", 'c' },
	{ "NJE", "NetJets Europe", 'p' }, { "EJA", "NetJets", 'p' }, { "VJT", "VistaJet", 'p' },
	{ "LXJ", "Flexjet", 'p' }, { "GMA", "Gama Aviation", 'p' }, { "SXN", "Saxonair", 'p' },
	{ "FWK", "Flairjet", 'p' }, { "TAG", "TAG Aviation", 'p' }, { "AOJ", "Avcon Jet", 'p' },
	{ "RRR", "Royal Air Force", 'm' }, { "RCH", "US Air Force", 'm' }, { "NAT", "NATO", 'm' },
	{ "GAF", "German Air Force", 'm' }, { "CFC", "Canadian Forces", 'm' }, { "BAF", "Belgian Air Force", 'm' },
	{ "FAF", "French Air Force", 'm' }, { "IAM", "Italian Air Force", 'm' }, { "NAF", "Netherlands Air Force", 'm' },
	{ "CNV", "US Navy", 'm' }, { "PAT", "US Army", 'm' }, { "HRZ", "Croatian Air Force", 'm' },
	{ "SUI", "Swiss Air Force", 'm' }, { "ASY", "Royal Australian Air Force", 'm' },
};

static const struct airline *find(const char *code)
{
	for (unsigned i = 0; i < sizeof(airlines) / sizeof(airlines[0]); i++)
		if (!strcmp(airlines[i].code, code))
			return &airlines[i];
	return NULL;
}

const char *airline_code(const ac_t *a, char out[4])
{
	const char *c = a->flight;
	out[0] = 0;
	/* three letters then a digit: "RYR4TA", "BAW123"; not "GBHHG" */
	if (strlen(c) >= 4 && isupper((unsigned char)c[0]) && isupper((unsigned char)c[1]) &&
	    isupper((unsigned char)c[2]) && isdigit((unsigned char)c[3])) {
		memcpy(out, c, 3);
		out[3] = 0;
	}
	return out;
}

const char *airline_name(const char *code)
{
	const struct airline *a = code && code[0] ? find(code) : NULL;
	return a ? a->name : NULL;
}

static int type_in(const char *t, const char *const *list)
{
	for (; *list; list++)
		if (!strcmp(t, *list))
			return 1;
	return 0;
}

/* helicopters the category doesn't always flag (ICAO type designators) */
static const char *const helis[] = {
	"R22", "R44", "R66", "EC20", "EC30", "EC35", "EC45", "EC55", "EC75", "EC25", "H160", "H175",
	"AS50", "AS55", "AS65", "AS32", "A109", "A119", "A139", "A169", "A189", "AW09", "B06", "B407",
	"B412", "B429", "S76", "S92", "MD52", "MD60", "H500", "EH10", "MI8", "NH90", "LYNX", "PUMA",
	"CH47", "H47", "H64", "WILD", "SCHW", "EXPL", "BK17", "G2CA", "CAB2", NULL };
/* light aircraft, when the category is missing or wrong */
static const char *const lights[] = {
	"C150", "C152", "C172", "C182", "C206", "C210", "P28A", "P28R", "P28B", "PA28", "PA32", "PA34",
	"PA44", "PA46", "SR20", "SR22", "DA40", "DA42", "DA62", "DV20", "BE36", "BE58", "M20P", "M20T",
	"TB20", "AA5", "RV7", "RV8", "RV9", "RV10", "EV97", "C42", "TECN", "P92", "PIVI", "JAB4", "AT3",
	"G115", "TUTR", "C208", "PC12", "TBM9", "TBM8", "BN2P", "PC6T", NULL };
static const char *const gliders[] = { "GLID", "DG80", "DG1T", "ASK2", "ASW2", "ARCP", "LS8", "DUOD", NULL };

int ac_kind(const ac_t *a)
{
	char code[4];
	const struct airline *al;
	if (a->military)
		return KIND_MILITARY;
	if (!strcmp(a->cat, "A7") || type_in(a->type, helis))
		return KIND_HELI;
	if (!strcmp(a->cat, "B1") || type_in(a->type, gliders))
		return KIND_GLIDER;
	if (!strcmp(a->cat, "B6"))
		return KIND_DRONE;
	al = find(airline_code(a, code));
	if (al && al->kind == 'm')
		return KIND_MILITARY;
	if (al && al->kind == 'c')
		return KIND_CARGO;
	if (al && al->kind == 'p')
		return KIND_PRIVATE;
	if (!strcmp(a->cat, "A1") || !strcmp(a->cat, "B4") || type_in(a->type, lights))	/* light; ultralight */
		return KIND_PRIVATE;
	if (!strcmp(a->cat, "A5"))
		return KIND_HEAVY;
	if (al || !strcmp(a->cat, "A3") || !strcmp(a->cat, "A4"))
		return KIND_AIRLINER;
	if (!strcmp(a->cat, "A2"))	/* small: bizjets, turboprops */
		return code[0] ? KIND_AIRLINER : KIND_PRIVATE;
	/* no category: a registration for a callsign is private flying */
	if (a->flight[0] && !code[0])
		return KIND_PRIVATE;
	return code[0] ? KIND_AIRLINER : KIND_OTHER;
}

const char *kind_name(int k)
{
	static const char *const n[] = { "airliner", "heavy", "cargo", "military", "private / light",
					 "helicopter", "glider", "drone", "other" };
	return k >= 0 && k < KIND_COUNT ? n[k] : "other";
}
