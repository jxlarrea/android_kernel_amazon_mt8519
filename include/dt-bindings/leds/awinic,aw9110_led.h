#ifndef _DT_BINDINGS_LEDS_AW9110_H
#define _DT_BINDINGS_LEDS_AW9110_H

#define ECHOUX_STATE_OFF      0
#define ECHOUX_STATE_SOLID    1
#define ECHOUX_STATE_PULSING  2

/*
 * From aw9110 spec sheet:
 * 000 0ms
 * 001 315ms
 * 010 630ms
 * 011 1260ms
 * 100 2520ms
 * 101 5040ms
 * 110/111 0ms
 */
/* Valid for rise, fall, on, off */
#define ECHOUX_CURVE_TIME_0MS      0
#define ECHOUX_CURVE_TIME_315MS    1
#define ECHOUX_CURVE_TIME_630MS    2
#define ECHOUX_CURVE_TIME_1260MS   3
#define ECHOUX_CURVE_TIME_2520MS   4
#define ECHOUX_CURVE_TIME_5040MS   5
/* Not valid for rise and fall */
#define ECHOUX_CURVE_TIME_10080MS  6
#define ECHOUX_CURVE_TIME_20160MS  7

#endif
