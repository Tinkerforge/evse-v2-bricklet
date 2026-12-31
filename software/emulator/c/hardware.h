#pragma once

#include <stdint.h>
#include <stdbool.h>

enum {
	SIM_AUX_REAL,
	SIM_AUX_OPEN,
	SIM_AUX_CLOSED
};

typedef struct {
	uint32_t cp_resistance;
	uint8_t version; // 2 = WARP2, 3 = WARP3, 4 = WARP4
	bool pwm_low_phase;
	bool diode_fault;
	bool dc_fault;
	bool button_pressed;
	bool shutdown_input_closed;
	bool gp_input_closed;
	uint8_t contactor_aux[2];
} Hardware;

typedef struct {
	uint16_t cp_duty_cycle;
	uint8_t iec61851_state;
	uint8_t phases;
	bool contactor;
	bool cp_connected;
	bool gp_output; // Connected to ground
	uint8_t led_state;
	uint16_t led_h;
	uint8_t led_s;
	uint8_t led_v;
} HardwareState;

extern Hardware hardware;
