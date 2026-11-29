// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 Autonomy®

/**
 * @file slave_status.h
 * @brief One slave's status, as published by runtime-status and diagnostics: what is copied
 *        from SOEM into the snapshot, and its JSON.
 *
 * Besides the state and the AL status code, each slave carries the bus topology SOEM works
 * out at start-up and the identity read from its EEPROM, so a client can draw the real bus
 * tree (which port of which slave each one hangs from) instead of the expected one.
 */

#ifndef EDOG_SLAVE_STATUS_H
#define EDOG_SLAVE_STATUS_H

#include <stdbool.h>

#include "config.h"
#include "cjson/cJSON.h"

/**
 * @brief Fill @p ss for the configured slave at @p position named @p name from SOEM's slave
 *        list @p slaves (index 0 is the master, 1..@p slave_count the slaves found).
 *
 * Without SOEM's slave (no list, before the bus is scanned, or a position past the slaves
 * found) has_bus_info is false and the state 0. @p slaves has at least @p slave_count + 1
 * entries (SOEM's slavelist and slavecount). The DC fields are set only for a slave with
 * distributed clocks: SOEM's ecx_configdc works out its entry port and, when its nearest
 * DC-capable ancestor is a slave, the port of that ancestor and its propagation delay;
 * what it does not compute stays 0. error_count is left at 0. Every field is set.
 */
void ecat_slave_status_fill(ecat_slave_status_t *ss, int position, const char *name,
                            const ec_slavet *slaves, int slave_count);

/**
 * @brief The JSON object of one slave. The fields of EtherDOG 1.0.0 (position, name, state,
 *        al_status_code, error_count, has_error and, with @p diagnostics, al_state_raw), then,
 *        only when has_bus_info, the topology and identity fields and has_dc; only when has_dc,
 *        entry_port and dc_parent; and only when dc_parent is a slave, dc_parent_port and
 *        propagation_delay_ns. NULL if out of memory.
 */
cJSON *ecat_slave_status_json(const ecat_slave_status_t *ss, bool diagnostics);

#endif /* EDOG_SLAVE_STATUS_H */
