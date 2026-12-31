#!/usr/bin/env python3

from pathlib import Path
import sys

EMULATOR_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(EMULATOR_DIR.parent / 'src' / 'bricklib2' / 'emulator'))

from virtual_bricklet import build

build(EMULATOR_DIR, 'XMC1404_Q064x0200', [
    'adc.c',
    'button.c',
    'charging_slot.c',
    'communication.c',
    'dc_fault.c',
    'eichrecht.c',
    'evse.c',
    'hardware_version.c',
    'iec61851.c',
    'iskra_display.c',
    'led.c',
    'lock.c',
    'ove_r37.c',
    'phase_control.c',
    'plc.c',
    'bricklib2/emulator/c/warp_rs485.c',
    'bricklib2/protocols/tfp/tfp.c',
    'bricklib2/utility/communication_callback.c',
    'bricklib2/utility/crc16.c',
    'bricklib2/utility/ringbuffer.c',
    'bricklib2/warp/contactor_check.c',
    'bricklib2/warp/meter.c',
    'bricklib2/warp/meter_eastron.c',
    'bricklib2/warp/meter_eltako.c',
    'bricklib2/warp/meter_generic.c',
    'bricklib2/warp/meter_iskra.c',
    'bricklib2/warp/modbus.c',
])
