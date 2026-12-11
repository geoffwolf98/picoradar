/*
 * PicoRadar - what kind of aircraft it is (military, airliner, cargo,
 * private, helicopter, glider, drone), from the feed's military flag, the
 * emitter category, the type code and the callsign; and airline names
 * from the ICAO code at the start of the callsign
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_KINDS_H
#define PF_KINDS_H

#include "adsb.h"

enum { KIND_AIRLINER, KIND_HEAVY, KIND_CARGO, KIND_MILITARY, KIND_PRIVATE, KIND_HELI, KIND_GLIDER,
       KIND_DRONE, KIND_OTHER, KIND_COUNT };

int ac_kind(const ac_t *a);
const char *kind_name(int kind);
/* the three letter ICAO airline code from the callsign ("RYR" from
 * "RYR4TA"), or "" if the callsign isn't an airline one */
const char *airline_code(const ac_t *a, char out[4]);
/* "Ryanair" for "RYR"; NULL if not in the table */
const char *airline_name(const char *code);

#endif
