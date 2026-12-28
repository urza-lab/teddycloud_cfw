#include "cfw_charger.h"

#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

#define FULL 1000000u /* CFW_BAT_FULL */
/* above this a box charges: measured 5.6 to 6.5 W, the pulses of a full one reach 1.4 W */
#define CHARGING_MW 3000u
/* above this it is a pulse: measured 0.1 W for the empty station, 0.2 W for a full box between them */
#define PULSE_MW 500u
/* a socket silent for longer was not listened to: Zigbee sockets repeat their value every few minutes */
#define SILENT_SEC (15u * 60u)
/* the power may dip for a moment while a box charges */
#define DIP_SEC 120u
/* the falling edge can come in steps: a pulse begins later */
#define PULSE_AFTER_SEC 60u
/* full only when the charger has let go for this long */
#define FULL_AFTER_SEC (5u * 60u)
/* a box put on the station starts and reports within this time */
#define REPORT_SEC (5u * 60u)
/* a charge is learned from when it began at most here */
#define LEARN_FROM (FULL / 100u * 30u)
/* and when the box was off for most of it: a running one takes its power from the station too */
#define LEARN_AWAKE_SEC (20u * 60u)
#define POWER_MAX_W 4000.0
/* the voltage of a battery tells its charge after this long */
#define REST_SEC (30u * 60u)

/* what a finished charge tells about one from empty */
static void measure(const cfw_charge_t *box, cfw_charge_full_t *full)
{
    memset(full, 0, sizeof(*full));
    if (box->whole && box->from <= LEARN_FROM && box->lastReport - box->firstReport <= LEARN_AWAKE_SEC)
    {
        full->sec = (uint32_t)((uint64_t)box->sec * FULL / (FULL - box->from));
        full->mWh = (uint32_t)(box->energy / 3600 * FULL / (FULL - box->from));
    }
}

static void lost(cfw_charger_t *charger)
{
    if (charger->box != NULL)
    {
        charger->box->metered = false;
        /* a charge that had stopped before was seen to its end */
        charger->box->whole = charger->box->whole && charger->box->stopped != 0;
        charger->box->newSec = 0;
    }
    memset(charger, 0, sizeof(*charger));
}

/* counts the charging time up to now; the socket reports changes, so the last value held until then */
static void count(cfw_charger_t *charger, uint64_t time)
{
    if (!charger->valid)
    {
        return;
    }
    if (time > charger->heard + SILENT_SEC)
    {
        lost(charger);
        return;
    }
    if (time <= charger->counted)
    {
        return;
    }
    uint32_t sec = (uint32_t)(time - charger->counted);
    charger->counted = time;
    if (charger->power < CHARGING_MW)
    {
        return;
    }
    uint64_t energy = (uint64_t)charger->power * sec;
    charger->riseSec += sec;
    charger->riseEnergy += energy;
    if (charger->box != NULL)
    {
        charger->box->newSec += sec;
        charger->box->sec += sec;
        charger->box->energy += energy;
    }
}

bool cfw_charger_power(cfw_charger_t *charger, uint32_t power, uint64_t time, cfw_charge_full_t *full)
{
    count(charger, time);
    bool known = charger->valid;
    bool before = known && charger->power >= CHARGING_MW;
    bool now = power >= CHARGING_MW;
    bool isFull = false;

    if (now && !before)
    {
        if (charger->drop == 0 || time > charger->drop + DIP_SEC)
        {
            /* another charge: whose, its box tells */
            charger->box = NULL;
        }
        else if (charger->box != NULL)
        {
            charger->box->stopped = 0;
        }
        charger->rise = known ? time : 0;
        charger->riseSec = 0;
        charger->riseEnergy = 0;
        charger->drop = 0;
    }
    else if (!now && before)
    {
        charger->drop = time;
        charger->pulse = false;
        if (charger->box != NULL && !charger->box->ended)
        {
            charger->box->stopped = time;
        }
    }
    else if (!now && charger->drop != 0)
    {
        cfw_charge_t *box = charger->box;
        if (power >= PULSE_MW)
        {
            charger->pulse = charger->pulse || time > charger->drop + PULSE_AFTER_SEC;
        }
        /* only once the pulse is over: it may also be the first step of another charge */
        else if (charger->pulse && box != NULL && !box->ended && time >= charger->drop + FULL_AFTER_SEC)
        {
            box->ended = true;
            box->stopped = 0;
            isFull = true;
            measure(box, full);
        }
    }

    charger->valid = true;
    charger->power = power;
    charger->heard = time;
    charger->counted = time;
    return isFull;
}

void cfw_charger_report(cfw_charger_t *charger, cfw_charge_t *box, bool station, uint32_t charge, uint64_t time)
{
    count(charger, time);
    if (!station)
    {
        if (charger->box == box)
        {
            charger->box = NULL;
            box->whole = box->whole && box->stopped != 0;
        }
        return;
    }
    if (charger->box == box)
    {
        box->lastReport = time;
        return;
    }
    if (!charger->valid || charger->power < CHARGING_MW)
    {
        /* another station, or the socket has not reported the box yet */
        box->metered = false;
        box->newSec = 0;
        return;
    }

    cfw_charge_t *other = charger->box;
    if (other != NULL)
    {
        /* swapped within a moment: what came since the power rose again is not the other's */
        other->newSec -= other->newSec < charger->riseSec ? other->newSec : charger->riseSec;
        other->whole = false;
    }
    bool begun = charger->rise != 0 && time <= charger->rise + REPORT_SEC;
    memset(box, 0, sizeof(*box));
    box->metered = begun;
    box->whole = begun;
    box->newSec = begun ? charger->riseSec : 0;
    box->sec = box->newSec;
    box->energy = begun ? charger->riseEnergy : 0;
    box->from = charge < FULL ? charge : FULL;
    box->firstReport = time;
    box->lastReport = time;
    charger->box = box;
}

bool cfw_charger_take(cfw_charger_t *charger, cfw_charge_t *box, uint32_t *seconds)
{
    bool metered = box->metered;
    *seconds = metered ? box->newSec : 0;
    box->newSec = 0;
    /* from now on nothing is missed as long as the box stands there */
    box->metered = charger->box == box;
    return metered;
}

bool cfw_charger_charging(const cfw_charger_t *charger, const cfw_charge_t *box, uint64_t time, uint32_t *seconds)
{
    if (!charger->valid || charger->box != box || charger->power < CHARGING_MW || time > charger->heard + SILENT_SEC)
    {
        return false;
    }
    *seconds = box->newSec + (time > charger->counted ? (uint32_t)(time - charger->counted) : 0);
    return true;
}

bool cfw_charger_stopped(const cfw_charger_t *charger, const cfw_charge_t *box, uint64_t time, uint32_t *seconds)
{
    if (!charger->valid || charger->box != box || box->stopped == 0 || time < box->stopped + FULL_AFTER_SEC ||
        time > charger->heard + SILENT_SEC)
    {
        return false;
    }
    *seconds = box->newSec;
    return true;
}

bool cfw_charger_unsure(cfw_charge_t *box, uint64_t time, cfw_charge_full_t *full)
{
    if (box->stopped == 0)
    {
        return false;
    }
    bool rested = time >= box->stopped + REST_SEC;
    measure(box, full);
    box->stopped = 0;
    box->whole = false;
    return rested;
}

bool cfw_charger_parse(const char *payload, uint32_t *power)
{
    cJSON *json = cJSON_Parse(payload);
    cJSON *value = cJSON_IsObject(json) ? cJSON_GetObjectItemCaseSensitive(json, "power") : json;
    bool ok = cJSON_IsNumber(value) && value->valuedouble >= 0 && value->valuedouble <= POWER_MAX_W;
    if (ok)
    {
        *power = (uint32_t)(value->valuedouble * 1000 + 0.5);
    }
    cJSON_Delete(json);
    return ok;
}
