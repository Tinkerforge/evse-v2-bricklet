use std::ptr::addr_of_mut;
use virtual_bricklet::car::{self, Car};
use virtual_bricklet::esp_part::prelude::*;
use virtual_bricklet::meter::{Meter, Model};
use virtual_bricklet::Hardware;

const DEFAULT_VERSION: u8 = 4;

const IEC61851_STATE_C: u8 = 2;
const IEC61851_STATE_D: u8 = 3;

#[repr(C)]
struct HardwareInputs {
    cp_resistance: u32,
    version: u8,
    pwm_low_phase: bool,
    diode_fault: bool,
    dc_fault: bool,
    button_pressed: bool,
    shutdown_input_closed: bool,
    gp_input_closed: bool,
    contactor_aux: [u8; 2],
}

#[repr(C)]
#[derive(Default)]
struct HardwareState {
    cp_duty_cycle: u16,
    iec61851_state: u8,
    phases: u8,
    contactor: bool,
    cp_connected: bool,
    gp_output: bool,
    led_state: u8,
    led_h: u16,
    led_s: u8,
    led_v: u8,
}

extern "C" {
    static mut hardware: HardwareInputs;

    fn sim_get_state(state: *mut HardwareState);
}

fn inputs() -> &'static mut HardwareInputs {
    unsafe { &mut *addr_of_mut!(hardware) }
}

fn get_state() -> HardwareState {
    let mut state = HardwareState::default();
    unsafe { sim_get_state(&mut state) };
    state
}

#[derive(Default)]
struct Evse {
    meter: Meter,
    car: Car,
}

impl Hardware for Evse {
    const NAME: &'static str = "evse_v2";
    const UID: u32 = 7_595_486; // EVSE
    const TICKS_PER_MS: usize = 2; // The CP voltage is measured in both phases of the PWM.

    /// The variant is the generation of the WARP Charger.
    fn set_variant(&mut self, variant: u32) {
        let version = match variant {
            2 | 3 => variant as u8,
            _ => DEFAULT_VERSION,
        };

        inputs().version = version;
        self.meter = Meter::new(if version == 4 {
            Model::Wm3m4
        } else {
            Model::Sdm630
        });
    }

    fn hardware_version(&self) -> [u8; 3] {
        [inputs().version, 0, 0]
    }

    fn power_on(&mut self) {
        inputs().cp_resistance = car::DISCONNECTED;
    }

    fn reset(&mut self) {
        inputs().pwm_low_phase = true;
        self.meter.cancel_response();
    }

    fn update(&mut self, now_ms: u64) {
        let evse = get_state();
        let is_charging = evse.contactor
            && (evse.iec61851_state == IEC61851_STATE_C || evse.iec61851_state == IEC61851_STATE_D);

        let currents = if is_charging {
            self.car.currents(evse.phases, evse.cp_duty_cycle)
        } else {
            [0.0; 3]
        };

        self.meter.update(now_ms, currents);
    }

    fn before_tick(&mut self, now_ms: u64) {
        let inputs = inputs();
        inputs.pwm_low_phase = !inputs.pwm_low_phase;

        self.meter.send_to_firmware(now_ms);
    }

    fn after_tick(&mut self, now_ms: u64) {
        self.meter.receive_from_firmware(now_ms);
    }

    fn input(&mut self, input: &str) {
        let Some((name, value)) = set_value(input) else {
            return;
        };

        let inputs = inputs();

        match name {
            "cp-resistance" => inputs.cp_resistance = value as u32,
            "diode-fault" => inputs.diode_fault = value != 0.0,
            "dc-fault" => inputs.dc_fault = value != 0.0,
            "button" => inputs.button_pressed = value != 0.0,
            "shutdown-input" => inputs.shutdown_input_closed = value != 0.0,
            "gp-input" => inputs.gp_input_closed = value != 0.0,
            "contactor-aux-0" => inputs.contactor_aux[0] = value as u8,
            "contactor-aux-1" => inputs.contactor_aux[1] = value as u8,
            _ => {
                self.car.input(name, value);
                self.meter.input(name, value);
            }
        }
    }

    fn state(&self, state: State) -> State {
        let inputs = inputs();
        let evse = get_state();
        let iec61851_state = b"ABCDF"
            .get(evse.iec61851_state as usize)
            .map_or('?', |state| *state as char);

        let state = state
            .set("cp-resistance", inputs.cp_resistance)
            .set("diode-fault", inputs.diode_fault as u8)
            .set("dc-fault", inputs.dc_fault as u8)
            .set("button", inputs.button_pressed as u8)
            .set("shutdown-input", inputs.shutdown_input_closed as u8)
            .set("contactor-aux-0", inputs.contactor_aux[0])
            .set("iec61851-state", iec61851_state)
            .set("cp-duty-cycle", evse.cp_duty_cycle)
            .set("cp-connected", evse.cp_connected as u8)
            .set("contactor", evse.contactor as u8)
            .set("phases", evse.phases)
            .set("led-state", evse.led_state)
            .set(
                "led-hsv",
                format!("{},{},{}", evse.led_h, evse.led_s, evse.led_v),
            );

        let state = if inputs.version == 2 {
            state
                .set("gp-input", inputs.gp_input_closed as u8)
                .set("gp-output", evse.gp_output as u8)
        } else {
            state.set("contactor-aux-1", inputs.contactor_aux[1])
        };

        self.meter.state(self.car.state(state))
    }
}

virtual_bricklet::export_bricklet!(Evse);
