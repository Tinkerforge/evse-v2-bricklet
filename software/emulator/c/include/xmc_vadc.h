#pragma once

#include_next <xmc_vadc.h>

uint32_t sim_adc_get_result(XMC_VADC_GROUP_t *group, uint32_t result_reg);

#define XMC_VADC_GROUP_GetDetailedResult(group, result_reg) sim_adc_get_result(group, result_reg)
