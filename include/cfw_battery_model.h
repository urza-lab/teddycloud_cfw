#pragma once

/*
 * The charge of a box in percent, from the battery reports of the custom
 * firmware.
 *
 * The box measures the voltage only (no current). The voltage of a running box
 * says little: it sinks by 50 to 150 mV within the first hour of a start and
 * comes back during a pause, and it does not depend on the volume. So the
 * charge is counted instead: a running box uses its capacity in proportion to
 * the time it runs.
 *
 * The voltage is read at one moment only, the first report of a start after a
 * pause: there the cell has rested and a curve of voltage against charge holds.
 * That reading corrects the counted charge as far as it is more certain than
 * the count: little in the flat middle of a NiMH cell, where a few mV are many
 * percent, much near full and empty and after a long time off, in which the
 * cell also loses charge of its own (counted too). On the charger the box measures the charging voltage, so the
 * charge grows with the time there; the first start after it limits what a
 * short stay has brought. A socket that measures the power of the station (cfw_charger.h) tells
 * the charging time and when the battery is full; from that the model learns how long this box
 * charges, which then also counts without the socket.
 *
 * Per box the model learns, starting from defaults, the capacity (running time from full to
 * empty) and the curve, from every discharge that began near full: best from one that ended at
 * the critical voltage (that one may also begin above half), until the first of those also from
 * one that went below 30 percent or to the low-battery warning (a fifth is left there).
 * Between those the capacity follows slowly, a few percent a start, when the voltage of the
 * starts keeps saying that the count runs too fast or too slow: so it follows a cell that ages,
 * and a few days in the cold do not change it much.
 *
 * A discharge in one go from full to the critical voltage (a battery test, or a long evening) gives
 * the capacity alone: the curve needs starts after a pause. These full runs are kept, so the box shows
 * how the battery ages, and a low-battery warning far earlier than counted is noted.
 *
 * Pure logic without TeddyCloud dependencies, so that it can be tested on its
 * own.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* curve points at 100, 90, ..., 0 percent */
#define CFW_BAT_LEVELS 11
/* starts kept per discharge; more are thinned out to every other one */
#define CFW_BAT_SAMPLES 64
/* full runs kept, the oldest goes first */
#define CFW_BAT_RUNS 12
/* the charge is kept in millionths of the capacity */
#define CFW_BAT_FULL 1000000u

typedef struct
{
    uint16_t curve[CFW_BAT_LEVELS]; /* mV at the start after a pause at 100 - 10 *
                                       i percent, falling */
    uint16_t cycles;                /* discharges learned from */
    uint16_t measured;              /* those that ended at the critical voltage */
    uint32_t capacity;              /* seconds a box runs from full to empty */
    bool chargeValid;
    uint32_t charge; /* 0 to CFW_BAT_FULL */
    uint32_t spread; /* how far the charge may be off */
    bool restValid;
    uint32_t restCharge; /* the charge at the last start after a pause or a charge */

    /* the discharge being recorded: the starts after a pause */
    bool cycleActive;
    uint32_t cycleFrom; /* the charge when it began */
    uint32_t cycleUsedMs; /* running time since it began */
    uint32_t cycleLowMs;  /* running time at the first low-battery warning, 0 before */
    uint16_t cycleCount;
    uint16_t cycleMv[CFW_BAT_SAMPLES];
    uint32_t cycleAt[CFW_BAT_SAMPLES]; /* running time at that start, ms */

    /* the measured runs from full to the critical voltage, the oldest first */
    uint8_t runs;
    uint32_t runSec[CFW_BAT_RUNS];
    uint64_t runTime[CFW_BAT_RUNS]; /* when each ended */
    uint8_t early;                  /* percent the last discharge was shorter than counted, 0: about as counted */
    /* the charges from nearly empty to full that a measuring socket saw, the oldest first */
    uint8_t charges;
    uint32_t chargeSecs[CFW_BAT_RUNS]; /* as from empty */
    uint32_t chargeMwh[CFW_BAT_RUNS];  /* at the socket */
    uint64_t chargeTime[CFW_BAT_RUNS];
    uint32_t chargeSec;                /* charging time from empty to full, 0 until learned */
    bool full;                         /* the socket saw the charger let go, and the box has not left it since */
    uint64_t since;                 /* the battery was replaced then: older reports are not its own; 0: never */

    /* the last report */
    bool lastValid;
    bool lastStation;
    uint16_t lastMv;
    uint32_t lastUptimeMs;
    uint64_t lastTime;
} cfw_battery_model_t;

typedef struct
{
    uint16_t mv;
    bool station;
    bool low;
    bool critical;
    bool implausible;
    bool metered;        /* a socket measured the charging time since the last report: */
    uint32_t chargedSec; /* that */
    uint32_t uptimeMs;
    uint64_t time; /* of the report, seconds */
} cfw_battery_report_t;

typedef struct
{
    int8_t percent;        /* 0 to 100, -1 unknown (on the charger, implausible) */
    bool charging;         /* on the charger */
    uint32_t remainingSec; /* running time left, 0 until learned */
    bool learned;          /* capacity and curve come from at least one discharge of this
                              box */
    uint32_t capacitySec;  /* running time of a full battery, 0 until learned */
    uint8_t health;        /* the last full run in percent of the longest one, 0 with fewer than two */
    uint8_t early;         /* as in the model */
} cfw_battery_result_t;

void cfw_battery_model_init(cfw_battery_model_t *model);
/* whether a discharge that begins now counts as one from full */
bool cfw_battery_model_full(const cfw_battery_model_t *model);
/* feeds one report; result may be NULL. Returns true when a discharge was
 * learned from. */
bool cfw_battery_model_report(cfw_battery_model_t *model, const cfw_battery_report_t *report, cfw_battery_result_t *result);
/* the charger has let go: the battery is full. seconds and mWh: of a charge from empty, 0 when this one does
 * not tell */
void cfw_battery_model_charged(cfw_battery_model_t *model, uint32_t seconds, uint32_t mWh, uint64_t time);
/* the charge for a voltage at a start after a pause on the model's curve, 0 to
 * 100 */
uint8_t cfw_battery_model_percent(const cfw_battery_model_t *model, uint16_t mv);
