#include <assert.h>
#include <string.h>

#include "cfw_charger.h"
#include "tests.h"

#define T0 1798000000ull

static cfw_charger_t c;
static cfw_charge_t grey, green;
static cfw_charge_full_t full;
static uint32_t sec;

static void reset(void)
{
    memset(&c, 0, sizeof(c));
    memset(&grey, 0, sizeof(grey));
    memset(&green, 0, sizeof(green));
    memset(&full, 0, sizeof(full));
    /* the empty station */
    assert(!cfw_charger_power(&c, 100, T0 - 60, &full));
}

/* the socket repeats its value every five minutes; returns whether the box became full meanwhile */
static bool hold(uint32_t power, uint64_t from, uint64_t to)
{
    bool result = false;
    for (uint64_t t = from; t <= to; t += 300)
    {
        result = cfw_charger_power(&c, power, t, &full) || result;
    }
    return result;
}

/* the box is put on the station at t, starts, reports for ten minutes and switches itself off */
static void put(cfw_charge_t *box, uint64_t t, uint32_t charge)
{
    cfw_charger_power(&c, 6200, t, &full);
    for (uint64_t i = 20; i < 600; i += 120)
    {
        cfw_charger_report(&c, box, true, charge, t + i);
        assert(cfw_charger_take(&c, box, &sec));
        assert(sec == (i == 20 ? 20 : 120));
    }
}

/* the charge of an empty box as measured on 26.12.2026: 6.2 W while it is on, 5.6 W, a dip after 22 minutes, the
   end after 72 minutes, the first pulse 16 minutes later */
void test_cfw_charger_curve(void)
{
    reset();
    put(&grey, T0, 0);
    assert(!hold(5600, T0 + 600, T0 + 1300));
    assert(!cfw_charger_power(&c, 1500, T0 + 1320, &full));
    assert(!cfw_charger_power(&c, 5600, T0 + 1330, &full));
    assert(!hold(5600, T0 + 1600, T0 + 4300));
    assert(cfw_charger_charging(&c, &grey, T0 + 4310, &sec) && sec == 4310 - 500 - 10);
    assert(!cfw_charger_charging(&c, &green, T0 + 4310, &sec));
    assert(!hold(200, T0 + 4320, T0 + 5200));
    assert(!cfw_charger_charging(&c, &grey, T0 + 5200, &sec));
    assert(!cfw_charger_power(&c, 1400, T0 + 5280, &full));
    assert(cfw_charger_power(&c, 200, T0 + 5290, &full));
    assert(c.box == &grey);
    assert(full.sec == 4310);
    assert(full.mWh > 6700 && full.mWh < 6900);
    /* once */
    assert(!cfw_charger_power(&c, 1400, T0 + 5400, &full));
    assert(!cfw_charger_power(&c, 200, T0 + 5410, &full));
    /* the model gets the rest of the charging time */
    assert(cfw_charger_take(&c, &grey, &sec) && sec == 4310 - 500);
}

/* taken off before it was full: the same fall of the power, but no pulses */
void test_cfw_charger_not_full(void)
{
    reset();
    put(&grey, T0, 0);
    hold(5600, T0 + 600, T0 + 1800);
    assert(!hold(100, T0 + 1810, T0 + 9000));
    assert(!grey.ended);
    /* its next start: half an hour on the station, whatever the clock says */
    cfw_charger_report(&c, &grey, false, 0, T0 + 9100);
    assert(cfw_charger_take(&c, &grey, &sec) && sec == 1810 - 500);
    /* another start tells nothing more */
    assert(!cfw_charger_take(&c, &grey, &sec) && sec == 0);

    /* a step on the way up to the next charge is no pulse */
    cfw_charger_power(&c, 1400, T0 + 9200, &full);
    put(&grey, T0 + 9210, 400000);
    hold(5600, T0 + 9900, T0 + 11000);
    /* full, but it began at 40 %: that does not tell the whole time */
    hold(200, T0 + 11010, T0 + 11700);
    cfw_charger_power(&c, 1000, T0 + 11800, &full);
    assert(cfw_charger_power(&c, 200, T0 + 11810, &full) && full.sec == 0);

    /* a box that plays on the station all the time: full, but the time does not tell either */
    reset();
    cfw_charger_power(&c, 6500, T0, &full);
    for (uint64_t t = 20; t < 6000; t += 120)
    {
        cfw_charger_power(&c, 6500, T0 + t, &full);
        cfw_charger_report(&c, &grey, true, 0, T0 + t);
    }
    hold(200, T0 + 6010, T0 + 6700);
    cfw_charger_power(&c, 1000, T0 + 6800, &full);
    assert(cfw_charger_power(&c, 200, T0 + 6810, &full) && full.sec == 0);
}

/* the charge of the green box as measured on 27.12.2026: from 28 %, the end after 93 minutes, and not one pulse
   the whole night */
void test_cfw_charger_no_pulses(void)
{
    cfw_charge_full_t told;
    reset();
    put(&green, T0, 280000);
    hold(5100, T0 + 600, T0 + 2500);
    /* a dip is no end */
    assert(!cfw_charger_power(&c, 2900, T0 + 2520, &full));
    assert(green.stopped != 0);
    assert(!cfw_charger_power(&c, 5100, T0 + 2530, &full));
    assert(green.stopped == 0);
    hold(5200, T0 + 2700, T0 + 5570);
    assert(!hold(200, T0 + 5580, T0 + 5800));
    assert(!cfw_charger_stopped(&c, &green, T0 + 5800, &sec));
    assert(!hold(300, T0 + 5880, T0 + 40000));
    assert(cfw_charger_stopped(&c, &green, T0 + 40000, &sec) && sec == 5580 - 500 - 10);
    assert(!cfw_charger_stopped(&c, &grey, T0 + 40000, &sec));
    assert(!green.ended);
    /* taken off in the morning */
    cfw_charger_report(&c, &green, false, 0, T0 + 40100);
    assert(cfw_charger_take(&c, &green, &sec) && sec == 5570 - 500);
    assert(cfw_charger_unsure(&green, T0 + 40100, &told));
    assert(told.sec == 5570 * 100 / 72 && told.mWh > 10500 && told.mWh < 11500);
    /* once */
    assert(!cfw_charger_unsure(&green, T0 + 40101, &told));

    /* started right after it was taken off: the voltage does not tell yet */
    cfw_charger_power(&c, 100, T0 + 49940, &full);
    put(&green, T0 + 50000, 280000);
    hold(5100, T0 + 50600, T0 + 52000);
    hold(100, T0 + 52010, T0 + 52900);
    cfw_charger_report(&c, &green, false, 0, T0 + 53000);
    assert(!cfw_charger_unsure(&green, T0 + 53000, &told));

    /* another box is put on the station before this one starts again */
    cfw_charger_power(&c, 100, T0 + 59940, &full);
    put(&green, T0 + 60000, 0);
    hold(5100, T0 + 60600, T0 + 64000);
    hold(100, T0 + 64010, T0 + 70000);
    put(&grey, T0 + 70100, 0);
    cfw_charger_report(&c, &green, false, 0, T0 + 70750);
    assert(c.box == &grey);
    assert(cfw_charger_unsure(&green, T0 + 70750, &told) && told.sec == 4010);

    /* with pulses nothing is left open */
    hold(5600, T0 + 70900, T0 + 74000);
    hold(200, T0 + 74010, T0 + 74700);
    cfw_charger_power(&c, 1400, T0 + 74900, &full);
    assert(cfw_charger_power(&c, 200, T0 + 74910, &full));
    cfw_charger_report(&c, &grey, false, 0, T0 + 80000);
    assert(!cfw_charger_unsure(&grey, T0 + 80000, &told));
}

/* two boxes take turns on the one station */
void test_cfw_charger_boxes(void)
{
    reset();
    put(&grey, T0, 0);
    hold(5600, T0 + 600, T0 + 1500);
    /* grey is taken off while it is off, green follows half a minute later */
    cfw_charger_power(&c, 100, T0 + 1510, &full);
    cfw_charger_power(&c, 6200, T0 + 1540, &full);
    cfw_charger_report(&c, &green, true, 100000, T0 + 1560);
    assert(c.box == &green && cfw_charger_take(&c, &green, &sec) && sec == 20);
    hold(5600, T0 + 1600, T0 + 5000);
    /* grey starts elsewhere meanwhile: only its own time */
    cfw_charger_report(&c, &grey, false, 0, T0 + 5010);
    assert(cfw_charger_take(&c, &grey, &sec) && sec == 1510 - 500);
    assert(c.box == &green);
    hold(200, T0 + 5020, T0 + 5700);
    cfw_charger_power(&c, 1400, T0 + 5800, &full);
    assert(cfw_charger_power(&c, 200, T0 + 5810, &full) && c.box == &green && green.ended && !grey.ended);
    /* 58 minutes from 10 % */
    assert(full.sec == (uint32_t)(3480ull * 10 / 9));

    /* the power rises after a long pause and no box reports: nobody's charge */
    cfw_charger_power(&c, 100, T0 + 6000, &full);
    hold(5600, T0 + 6100, T0 + 7000);
    assert(c.box == NULL);
    hold(200, T0 + 7010, T0 + 7700);
    cfw_charger_power(&c, 1400, T0 + 7800, &full);
    assert(!cfw_charger_power(&c, 200, T0 + 7810, &full));
}

/* what the socket did not see is not made up */
void test_cfw_charger_unknown(void)
{
    /* no socket */
    memset(&c, 0, sizeof(c));
    memset(&grey, 0, sizeof(grey));
    cfw_charger_report(&c, &grey, true, 0, T0);
    assert(!cfw_charger_take(&c, &grey, &sec) && c.box == NULL);

    /* a box on another station */
    reset();
    cfw_charger_report(&c, &grey, true, 0, T0);
    assert(!cfw_charger_take(&c, &grey, &sec) && c.box == NULL);

    /* the server starts while a box charges: full is seen, the time is not */
    memset(&c, 0, sizeof(c));
    cfw_charger_power(&c, 6200, T0, &full);
    cfw_charger_report(&c, &grey, true, 0, T0 + 10);
    assert(!cfw_charger_take(&c, &grey, &sec));
    cfw_charger_power(&c, 6200, T0 + 100, &full);
    assert(cfw_charger_take(&c, &grey, &sec) && sec == 90);
    hold(5600, T0 + 200, T0 + 2000);
    hold(200, T0 + 2010, T0 + 2700);
    cfw_charger_power(&c, 1400, T0 + 2800, &full);
    assert(cfw_charger_power(&c, 200, T0 + 2810, &full) && full.sec == 0);

    /* the socket falls silent during a charge */
    reset();
    put(&grey, T0, 0);
    cfw_charger_power(&c, 5600, T0 + 2000, &full);
    assert(c.box == NULL && !cfw_charger_take(&c, &grey, &sec));
}

void test_cfw_charger_parse(void)
{
    uint32_t power = 7;
    assert(cfw_charger_parse("{\"current\":0.05,\"energy\":1.2,\"power\":5.6,\"state\":\"ON\"}", &power) && power == 5600);
    assert(cfw_charger_parse("0.1", &power) && power == 100);
    assert(cfw_charger_parse("{\"power\":0}", &power) && power == 0);
    power = 7;
    assert(!cfw_charger_parse("{\"state\":\"ON\"}", &power));
    assert(!cfw_charger_parse("{\"power\":null}", &power));
    assert(!cfw_charger_parse("{\"power\":-1}", &power));
    assert(!cfw_charger_parse("5.6 W", &power) || power == 5600);
    assert(!cfw_charger_parse("", &power));
    assert(!cfw_charger_parse("[1]", &power));
}
