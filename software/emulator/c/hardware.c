#include "sim.h"
#include "hardware.h"

#include <string.h>

#include "configs/config.h"
#include "configs/config_evse.h"
#include "configs/config_button.h"
#include "configs/config_contactor_check.h"
#include "configs/config_dc_fault.h"
#include "configs/config_hardware_version.h"
#include "configs/config_rs485.h"

#include "xmc_ccu4.h"
#include "xmc_ccu8.h"
#include "xmc_vadc.h"

#include "bricklib2/hal/system_timer/system_timer.h"
#include "bricklib2/warp/contactor_check.h"
#include "bricklib2/warp/meter.h"
#include "bricklib2/warp/modbus.h"
#include "bricklib2/warp/rs485.h"

#include "adc.h"
#include "button.h"
#include "charging_slot.h"
#include "communication.h"
#include "dc_fault.h"
#include "eichrecht.h"
#include "evse.h"
#include "frequency.h"
#include "hardware_version.h"
#include "iec61851.h"
#include "iskra_display.h"
#include "led.h"
#include "lock.h"
#include "ove_r37.h"
#include "phase_control.h"
#include "plc.h"
#include "tmp1075n.h"

#define ADC_RESULT_VALID (1UL << 31)

SIM_PERSISTENT Hardware hardware;

TMP1075N tmp1075n;
Frequency frequency;

static uint32_t dc_fault_test_end;

static bool sim_is_aux_closed(const uint8_t index, const bool active) {
	switch(hardware.contactor_aux[index]) {
		case SIM_AUX_OPEN:   return false;
		case SIM_AUX_CLOSED: return true;
		default:             return active;
	}
}

static void sim_update_pins(void) {
	static bool dc_fault_test_active = false;

	const bool contactor    = !XMC_GPIO_GetInput(EVSE_CONTACTOR_PIN);
	const bool mains_level  = (sim.time_ms / 10) % 2; // 50 Hz

	const bool dc_fault_test = !XMC_GPIO_GetInput(DC_FAULT_TST_PIN);
	if(dc_fault_test_active && !dc_fault_test) {
		dc_fault_test_end = sim.time_ms;
	}
	dc_fault_test_active = dc_fault_test;

	// The sensor confirms a test with a pulse on both outputs.
	const uint32_t dc_fault_test_time = sim.time_ms - dc_fault_test_end;
	const bool dc_fault_active = hardware.dc_fault || ((dc_fault_test_end != 0) && (dc_fault_test_time > 500) && (dc_fault_test_time < 2050));

	sim_gpio_drive(EVSE_CONFIG_JUMPER_PIN1,    true); // 32 A
	sim_gpio_drive(EVSE_SHUTDOWN_PIN,          !hardware.shutdown_input_closed);
	sim_gpio_drive(EVSE_BUTTON_PIN,            hardware.button_pressed);
	sim_gpio_drive(DC_FAULT_X6_PIN,            dc_fault_active);
	sim_gpio_drive(DC_FAULT_X30_PIN,           dc_fault_active);
	sim_gpio_drive(DC_FAULT_ERR_PIN,           false);

	if(hardware_version.is_v2) {
		sim_gpio_drive(EVSE_INPUT_GP_PIN,       !hardware.gp_input_closed);
		sim_gpio_drive(CONTACTOR_CHECK_AC1_PIN, mains_level);
		sim_gpio_drive(CONTACTOR_CHECK_AC2_PIN, mains_level && sim_is_aux_closed(0, contactor));
	} else {
		const bool three_phases = !XMC_GPIO_GetInput(EVSE_PHASE_SWITCH_PIN);

		sim_gpio_drive(EVSE_CONFIG_JUMPER_PIN0, true);
		sim_gpio_drive(CONTACTOR_CHECK_FB1_PIN, !sim_is_aux_closed(0, contactor));
		sim_gpio_drive(CONTACTOR_CHECK_FB2_PIN, !sim_is_aux_closed(1, contactor && three_phases));
		sim_gpio_drive(CONTACTOR_CHECK_PE_PIN,  mains_level);
	}
}

// ADC

static uint32_t sim_adc_from_cp_mv(const int32_t mv) {
	return (mv + 13200) * 273 / 1760;
}

static uint32_t sim_adc_get_cp_result(const bool with_resistor) {
	// The compare value is 0 for a constant high level and 48000 for a constant low level.
	const uint16_t compare = XMC_CCU4_SLICE_GetTimerCompareMatch(hardware_version.is_v2 ? CCU40_CC40 : CCU41_CC40);

	if(hardware.pwm_low_phase) {
		if(compare == 0) {
			return 0;
		}

		return ADC_RESULT_VALID | sim_adc_from_cp_mv((hardware.diode_fault && with_resistor) ? -4000 : -12000);
	}

	if(compare >= 48000) {
		return 0;
	}

	int32_t mv = 12000;
	if(with_resistor && (hardware.cp_resistance != UINT32_MAX)) {
		const int32_t diode_drop = 650;
		const int32_t resistance = (int32_t)hardware.cp_resistance;
		const int32_t series_resistance = hardware_version.is_v4 ? 1000 : 910;
		mv = (series_resistance * diode_drop + resistance * mv) / (series_resistance + resistance);
	}

	return ADC_RESULT_VALID | sim_adc_from_cp_mv(mv);
}

uint32_t sim_adc_get_result(XMC_VADC_GROUP_t *group, uint32_t result_reg) {
	uint8_t channel = 0;
	while((adc[channel].group != group) || (adc[channel].result_reg != result_reg)) {
		channel++;
	}

	switch(channel) {
		case ADC_CHANNEL_VCP1: return sim_adc_get_cp_result(false);
		case ADC_CHANNEL_VCP2: return sim_adc_get_cp_result(true);
		case ADC_CHANNEL_VPP:  return ADC_RESULT_VALID | (hardware_version.is_v4 ? 4095 : (827 * 273 / 220)); // 220 ohm = 32 A
		case ADC_CHANNEL_V12P: return ADC_RESULT_VALID | (12000 * 273 / 880);
		default:               return ADC_RESULT_VALID | sim_adc_from_cp_mv(-12000);
	}
}

// Timer

bool timer_us_elapsed_since_last_timer_reset(const uint32_t us) {
	(void)us;
	return true;
}

// Same order as in main.c

void sim_init(void) {
	// Not connected in version 2
	if(hardware.version != 2) {
		sim_gpio_drive(HARDWARE_VERSION_DETECTION, hardware.version == 4);
	}
	hardware_version_init();

	sim_gpio_set(EVSE_CONTACTOR_PIN, true); // Pull-up
	sim_gpio_set(DC_FAULT_TST_PIN, true);
	sim_update_pins();

	communication_init();
	ove_r37_init();
	evse_init();
	charging_slot_init();
	iec61851_init();
	lock_init();
	contactor_check_init();
	led_init();
	button_init();
	adc_init();
	dc_fault_init();
	rs485_init();
	meter_init();
	phase_control_init();
	eichrecht_init();
	plc_init();
	iskra_display_init();

	frequency.frequency  = 50000;
	frequency.valid      = true;
	tmp1075n.temperature = 2500;
}

void sim_tick(void) {
	sim_update_pins();

	communication_tick();
	lock_tick();
	contactor_check_tick();
	led_tick();
	button_tick();
	adc_tick();
	evse_tick();
	dc_fault_tick();
	rs485_tick();
	meter_tick();
	charging_slot_tick();
	phase_control_tick();
	eichrecht_tick();
	plc_tick();
	ove_r37_tick();
	iskra_display_tick();
}

void sim_get_state(HardwareState *state) {
	state->iec61851_state = iec61851.state;
	state->cp_duty_cycle  = evse_get_cp_duty_cycle();
	state->contactor      = !XMC_GPIO_GetInput(EVSE_CONTACTOR_PIN);
	state->phases         = (hardware_version.is_v2 || !XMC_GPIO_GetInput(EVSE_PHASE_SWITCH_PIN)) ? 3 : 1;
	state->gp_output      = hardware_version.is_v2 && XMC_GPIO_GetInput(EVSE_OUTPUT_GP_PIN);
	state->cp_connected   = evse_is_cp_connected();
	state->led_state      = led.state;
	state->led_h          = led.h;
	state->led_s          = led.s;
	state->led_v          = led.v;
}
