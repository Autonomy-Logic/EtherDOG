// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 Autonomy®

/**
 * @file slave_status.c
 * @brief One slave's status: the copy from SOEM into the snapshot and its JSON
 *        (slave_status.h). Pure: no locks, no bus access, so it is unit-tested without a bus.
 */

#include "slave_status.h"

#include <stdio.h>
#include <string.h>

/**
 * @brief Convert SOEM EC_STATE_* value to a human-readable string
 */
static const char *al_state_to_string(uint16_t state)
{
    /* Mask off the error bit for comparison */
    uint16_t base = state & 0x0F;
    int has_error = (state & EC_STATE_ERROR) != 0;

    const char *name;
    switch (base) {
    case EC_STATE_NONE:     name = "NONE";     break;
    case EC_STATE_INIT:     name = "INIT";     break;
    case EC_STATE_PRE_OP:   name = "PRE-OP";   break;
    case EC_STATE_BOOT:     name = "BOOT";     break;
    case EC_STATE_SAFE_OP:  name = "SAFE-OP";  break;
    case EC_STATE_OPERATIONAL: name = "OP";     break;
    default:                name = "UNKNOWN";  break;
    }

    /* Return static strings for common cases */
    if (!has_error)
        return name;

    /* For error states, we just note it. Since we return static strings,
     * use a small set of pre-defined error state strings. */
    switch (base) {
    case EC_STATE_INIT:    return "INIT+ERR";
    case EC_STATE_PRE_OP:  return "PRE-OP+ERR";
    case EC_STATE_SAFE_OP: return "SAFE-OP+ERR";
    default:               return "UNKNOWN+ERR";
    }
}

/* The nearest ancestor of @p position with distributed clocks, as ecx_configdc finds it;
 * 0 (the master) if none. SOEM lists every parent before its child, so each step must go to
 * a lower position: a list that does not is treated as having no DC parent, and the walk
 * always ends. */
static uint16_t dc_parent_of(const ec_slavet *slaves, int position)
{
    int child = position;
    int parent = slaves[position].parent;
    while (parent > 0 && parent < child) {
        if (slaves[parent].hasdc)
            return (uint16_t)parent;
        child = parent;
        parent = slaves[parent].parent;
    }
    return 0;
}

void ecat_slave_status_fill(ecat_slave_status_t *ss, int position, const char *name,
                            const ec_slavet *slaves, int slave_count)
{
    memset(ss, 0, sizeof(*ss));
    ss->position = position;
    snprintf(ss->name, sizeof(ss->name), "%s", name ? name : "");
    if (slaves == NULL || position < 1 || position > slave_count)
        return;

    const ec_slavet *soem = &slaves[position];
    ss->al_state = soem->state;
    ss->al_status_code = soem->ALstatuscode;
    ss->has_bus_info = true;
    ss->parent = soem->parent;
    ss->active_ports = soem->activeports;
    ss->link_count = soem->topology;
    ss->port_types = soem->ptype;
    ss->vendor_id = soem->eep_man;
    ss->product_code = soem->eep_id;
    ss->revision = soem->eep_rev;

    if (!soem->hasdc)
        return;
    ss->has_dc = true;
    ss->dc_parent = dc_parent_of(slaves, position);
    ss->dc_parent_port = soem->parentport;
    ss->entry_port = soem->entryport;
    ss->propagation_delay_ns = soem->pdelay;
}

/* cJSON_Add* return NULL when out of memory: every call is checked */
static bool add_number(cJSON *obj, const char *key, double value)
{
    return cJSON_AddNumberToObject(obj, key, value) != NULL;
}

cJSON *ecat_slave_status_json(const ecat_slave_status_t *ss, bool diagnostics)
{
    cJSON *slave = cJSON_CreateObject();
    if (slave == NULL)
        return NULL;

    bool ok = add_number(slave, "position", ss->position)
           && cJSON_AddStringToObject(slave, "name", ss->name) != NULL
           && cJSON_AddStringToObject(slave, "state", al_state_to_string(ss->al_state)) != NULL
           && (!diagnostics || add_number(slave, "al_state_raw", ss->al_state))
           && add_number(slave, "al_status_code", ss->al_status_code)
           && add_number(slave, "error_count", ss->error_count)
           && cJSON_AddBoolToObject(slave, "has_error",
                                    (ss->al_state & EC_STATE_ERROR) != 0 ||
                                    ss->al_state != EC_STATE_OPERATIONAL) != NULL;

    /* Without SOEM's slave there is no topology, and without DC no ports or delay: left out
     * rather than zeros, which would read as "behind the master, on port 0" */
    if (ok && ss->has_bus_info)
        ok = add_number(slave, "parent", ss->parent)
          && add_number(slave, "active_ports", ss->active_ports)
          && add_number(slave, "link_count", ss->link_count)
          && add_number(slave, "port_types", ss->port_types)
          && add_number(slave, "vendor_id", ss->vendor_id)
          && add_number(slave, "product_code", ss->product_code)
          && add_number(slave, "revision", ss->revision)
          && cJSON_AddBoolToObject(slave, "has_dc", ss->has_dc) != NULL;
    if (ok && ss->has_bus_info && ss->has_dc)
        ok = add_number(slave, "entry_port", ss->entry_port)
          && add_number(slave, "dc_parent", ss->dc_parent);
    /* With the master as DC parent (the first DC slave, the reference clock) SOEM measures
     * neither (ec_dc.c: `if (parent > 0)`) */
    if (ok && ss->has_bus_info && ss->has_dc && ss->dc_parent > 0)
        ok = add_number(slave, "dc_parent_port", ss->dc_parent_port)
          && add_number(slave, "propagation_delay_ns", ss->propagation_delay_ns);

    if (!ok) {
        cJSON_Delete(slave);
        return NULL;
    }
    return slave;
}
