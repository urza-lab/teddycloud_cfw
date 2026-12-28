#pragma once

/*
 * The charge of a box from the power of the socket its charging station is plugged into.
 *
 * The box itself says little while it charges: it measures the voltage of the charger, and it switches
 * itself off after some minutes. A socket that measures sees the rest: 5 to 7 W while the box charges, then
 * the charger lets go and the power falls to nearly nothing, with short pulses from then on that keep the
 * battery full. The pulses tell a full box from one that was taken off the station. Not every box draws
 * them: for one that does not, its next start off the station tells, by the voltage of the rested battery.
 *
 * Which box stands there is told by the boxes: each one starts when it is put on the station and reports
 * that. A charge that cannot be assigned to one box counts for none.
 *
 * Pure logic without TeddyCloud dependencies, so that it can be tested on its own. There is one socket, for
 * one station; the boxes may take turns on it.
 */
#include <stdbool.h>
#include <stdint.h>

/* what one box took from the station */
typedef struct
{
    bool metered;    /* the socket saw all the time since the box's model was fed last */
    uint32_t newSec; /* charging time the model has not got yet */

    /* the charge in progress */
    bool whole;  /* seen from its beginning */
    bool ended;  /* the charger let go: the battery is full */
    uint64_t stopped; /* the power fell then and no pulse has told why: full or taken off; 0: not so */
    uint32_t from; /* the charge when it began */
    uint32_t sec;
    uint64_t energy; /* mW s */
    uint64_t firstReport;
    uint64_t lastReport;
} cfw_charge_t;

typedef struct
{
    bool valid;       /* the socket is heard */
    uint32_t power;   /* mW, the last value */
    uint64_t heard;   /* when that came */
    uint64_t counted; /* the charging time is counted up to here */
    uint64_t rise;    /* when the charging began or went on after a dip, 0: before the socket was heard */
    uint32_t riseSec; /* charging time and energy since */
    uint64_t riseEnergy;
    uint64_t drop;    /* when it ended, 0: it has not */
    bool pulse;       /* the charger topped up since */
    cfw_charge_t *box; /* the box on the station, NULL: not known */
} cfw_charger_t;

/* a full charge, as the battery would take it from empty */
typedef struct
{
    uint32_t sec; /* 0: this charge does not tell */
    uint32_t mWh; /* at the socket */
} cfw_charge_full_t;

/* the socket reported its power; true when that shows the box on the station (charger->box) to be full */
bool cfw_charger_power(cfw_charger_t *charger, uint32_t power, uint64_t time, cfw_charge_full_t *full);
/* a box reported whether it stands on a station; charge: what its battery held before, in millionths */
void cfw_charger_report(cfw_charger_t *charger, cfw_charge_t *box, bool station, uint32_t charge, uint64_t time);
/* the charging time of the box since the last call; false when the socket cannot tell */
bool cfw_charger_take(cfw_charger_t *charger, cfw_charge_t *box, uint32_t *seconds);
/* whether the box is being charged now, and its charging time the model has not got yet */
bool cfw_charger_charging(const cfw_charger_t *charger, const cfw_charge_t *box, uint64_t time, uint32_t *seconds);
/* whether the power fell some minutes ago with the box still on the station as far as known; seconds as above */
bool cfw_charger_stopped(const cfw_charger_t *charger, const cfw_charge_t *box, uint64_t time, uint32_t *seconds);
/* a box reported off the station: true when its charge had stopped without a pulse and the battery has rested
   since, so that its voltage tells whether it was full; full is what the charge tells in that case. Once */
bool cfw_charger_unsure(cfw_charge_t *box, uint64_t time, cfw_charge_full_t *full);
/* the power in mW of a message of the socket: a number in W, or an object with "power" as Zigbee2MQTT sends it */
bool cfw_charger_parse(const char *payload, uint32_t *power);
