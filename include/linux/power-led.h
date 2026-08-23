/**
 * @file	power-led.h
 * @author	burak ovali <burak.ovali@airties.com>
 * @date        23.02.2015
 * @version	0.1 creation
 * @copyright   GPL II, Copyright (C) AirTies Corporation, 2014
 * @brief	Power led gpio and blink period properties 
 *
 */

#ifndef _POWER_LED_12_
#define _POWER_LED_12_

#include <linux/leds.h>

/**
 * @param[in] gpio_num Gpio pin number where power led connected at
 * @param[in] blink_period_ms Toogle period in ms
 */
struct power_led {
	int gpio_num;
	int blink_period_ms;
};

#endif
