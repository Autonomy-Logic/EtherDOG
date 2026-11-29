// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 Autonomy®

/**
 * @file test_slave_status.c
 * @brief Unit tests for the per-slave status: what is copied from SOEM's slave list into the
 *        snapshot (ecat_slave_status_fill) and the JSON of one slave (ecat_slave_status_json).
 *
 * Besides the state and the AL status code, each slave now carries the bus topology SOEM
 * works out at start-up and the identity read from its EEPROM, so a client can draw the real
 * bus tree. SOEM fills two kinds of data:
 *  - for every slave (ecx_config_init): parent, active ports and their count, port types;
 *  - only for slaves with distributed clocks (ecx_configdc): the entry port and, when the
 *    nearest DC-capable ancestor is a slave (not the master), the port of that ancestor it is
 *    reached through and the propagation delay. What SOEM did not compute stays 0, so it is
 *    left out of the JSON rather than published as a real port 0 or a delay of 0 ns.
 * The existing JSON fields keep their names and values.
 */

#include "slave_status.h"
#include "unity.h"

#include <string.h>

void setUp(void) {}
void tearDown(void) {}

/*
 * A bus as ecx_config_init and ecx_configdc leave SOEM's slave list (index 0 is the master):
 *   1 coupler (DC)  ->  2 digital terminal (no DC)  ->  3 servo (DC)
 * The servo's DC parent is the coupler: SOEM walks `parent` up to the nearest slave with DC.
 */
#define BUS_COUNT 3
static ec_slavet g_bus[BUS_COUNT + 1];

static void make_bus(void)
{
    memset(g_bus, 0, sizeof(g_bus));

    g_bus[1].state = EC_STATE_OPERATIONAL;
    g_bus[1].hasdc = 1;
    g_bus[1].parent = 0;
    g_bus[1].activeports = 0x03;
    g_bus[1].topology = 2;
    g_bus[1].ptype = 0x0F;
    g_bus[1].entryport = 0;
    g_bus[1].eep_man = 0x00000002;
    g_bus[1].eep_id = 0x044c2c52;
    g_bus[1].eep_rev = 0x00120000;

    g_bus[2].state = EC_STATE_OPERATIONAL;
    g_bus[2].hasdc = 0;            /* no DC: SOEM leaves entryport, parentport and pdelay at 0 */
    g_bus[2].parent = 1;
    g_bus[2].activeports = 0x03;
    g_bus[2].topology = 2;
    g_bus[2].ptype = 0x0A;
    g_bus[2].eep_man = 0x00000002;
    g_bus[2].eep_id = 0x03f03052;
    g_bus[2].eep_rev = 0x00100000;

    g_bus[3].state = EC_STATE_SAFE_OP;
    g_bus[3].ALstatuscode = 0x0030;
    g_bus[3].hasdc = 1;
    g_bus[3].parent = 2;
    g_bus[3].parentport = 1;       /* a port of slave 1, its DC parent, not of slave 2 */
    g_bus[3].entryport = 0;
    g_bus[3].activeports = 0x01;
    g_bus[3].topology = 1;
    g_bus[3].ptype = 0x0F;
    g_bus[3].pdelay = 1530;
    g_bus[3].eep_man = 0x00000002;
    g_bus[3].eep_id = 0x200e6012;
    g_bus[3].eep_rev = 0x006a0064;
}

static ecat_slave_status_t filled(int position, const ec_slavet *list, int count)
{
    ecat_slave_status_t ss;
    memset(&ss, 0xA5, sizeof(ss));   /* fill must not depend on what the snapshot held */
    ecat_slave_status_fill(&ss, position, "Slave", list, count);
    return ss;
}

static double num(const cJSON *obj, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    TEST_ASSERT_TRUE_MESSAGE(cJSON_IsNumber(item), key);
    return item->valuedouble;
}

static const char *DC_ONLY[] = {"entry_port", "dc_parent", "dc_parent_port", "propagation_delay_ns"};
/* SOEM computes these only when the DC parent is a slave (ec_dc.c: `if (parent > 0)`) */
static const char *DC_PARENT_ONLY[] = {"dc_parent_port", "propagation_delay_ns"};
#define DC_ONLY_COUNT (sizeof(DC_ONLY) / sizeof(DC_ONLY[0]))

/* =====================================================================
 *  ecat_slave_status_fill
 * ===================================================================== */

void test_fill_DcSlave_ShouldCopyEverythingAndFindItsDcParent(void)
{
    make_bus();
    ecat_slave_status_t ss = filled(3, g_bus, BUS_COUNT);
    TEST_ASSERT_EQUAL_INT(3, ss.position);
    TEST_ASSERT_EQUAL_STRING("Slave", ss.name);
    TEST_ASSERT_EQUAL_UINT16(EC_STATE_SAFE_OP, ss.al_state);
    TEST_ASSERT_EQUAL_UINT16(0x0030, ss.al_status_code);
    TEST_ASSERT_EQUAL_UINT32(0, ss.error_count);
    TEST_ASSERT_TRUE(ss.has_bus_info);
    TEST_ASSERT_TRUE(ss.has_dc);
    TEST_ASSERT_EQUAL_UINT16(2, ss.parent);
    TEST_ASSERT_EQUAL_UINT16(1, ss.dc_parent);
    TEST_ASSERT_EQUAL_UINT8(1, ss.dc_parent_port);
    TEST_ASSERT_EQUAL_UINT8(0, ss.entry_port);
    TEST_ASSERT_EQUAL_UINT8(0x01, ss.active_ports);
    TEST_ASSERT_EQUAL_UINT8(1, ss.link_count);
    TEST_ASSERT_EQUAL_UINT8(0x0F, ss.port_types);
    TEST_ASSERT_EQUAL_INT32(1530, ss.propagation_delay_ns);
    TEST_ASSERT_EQUAL_UINT32(0x00000002, ss.vendor_id);
    TEST_ASSERT_EQUAL_UINT32(0x200e6012, ss.product_code);
    TEST_ASSERT_EQUAL_UINT32(0x006a0064, ss.revision);
}

void test_fill_FirstDcSlave_ShouldHaveTheMasterAsDcParent(void)
{
    make_bus();
    ecat_slave_status_t ss = filled(1, g_bus, BUS_COUNT);
    TEST_ASSERT_TRUE(ss.has_dc);
    TEST_ASSERT_EQUAL_UINT16(0, ss.parent);
    TEST_ASSERT_EQUAL_UINT16(0, ss.dc_parent);
}

void test_fill_SlaveWithoutDc_ShouldSayItHasNoDc(void)
{
    make_bus();
    ecat_slave_status_t ss = filled(2, g_bus, BUS_COUNT);
    TEST_ASSERT_TRUE(ss.has_bus_info);
    TEST_ASSERT_FALSE(ss.has_dc);
    TEST_ASSERT_EQUAL_UINT16(1, ss.parent);
    TEST_ASSERT_EQUAL_UINT8(0x03, ss.active_ports);
    TEST_ASSERT_EQUAL_UINT8(2, ss.link_count);
    TEST_ASSERT_EQUAL_UINT32(0x03f03052, ss.product_code);
}

void test_fill_NotScannedOrOutOfRange_ShouldHaveNoBusInfo(void)
{
    /* Before the bus is scanned SOEM has no slaves; a position past them has none either */
    make_bus();
    const int positions[] = {1, 0, -1, BUS_COUNT + 1};
    const int counts[] = {0, BUS_COUNT, BUS_COUNT, BUS_COUNT};
    for (size_t i = 0; i < sizeof(positions) / sizeof(positions[0]); i++) {
        ecat_slave_status_t ss = filled(positions[i], g_bus, counts[i]);
        TEST_ASSERT_EQUAL_INT(positions[i], ss.position);
        TEST_ASSERT_EQUAL_UINT16(0, ss.al_state);
        TEST_ASSERT_FALSE(ss.has_bus_info);
        TEST_ASSERT_FALSE(ss.has_dc);
    }
    ecat_slave_status_t none = filled(1, NULL, BUS_COUNT);
    TEST_ASSERT_FALSE(none.has_bus_info);
}

void test_fill_ParentLoop_ShouldStillEnd(void)
{
    /* SOEM always gives a parent before the slave; a corrupt list must not loop forever */
    make_bus();
    g_bus[2].parent = 3;
    g_bus[2].hasdc = 0;
    g_bus[3].parent = 2;
    ecat_slave_status_t ss = filled(3, g_bus, BUS_COUNT);
    TEST_ASSERT_TRUE(ss.has_dc);
    TEST_ASSERT_EQUAL_UINT16(0, ss.dc_parent);
}

void test_fill_LongName_ShouldBeTruncatedAndTerminated(void)
{
    char name[ECAT_MAX_NAME_LEN * 2];
    memset(name, 'x', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    ecat_slave_status_t ss;
    ecat_slave_status_fill(&ss, 1, name, NULL, 0);
    TEST_ASSERT_EQUAL_size_t(ECAT_MAX_NAME_LEN - 1, strlen(ss.name));
}

/* =====================================================================
 *  ecat_slave_status_json
 * ===================================================================== */

void test_json_ExistingFields_ShouldKeepTheirNamesAndValues(void)
{
    make_bus();
    ecat_slave_status_t ss = filled(3, g_bus, BUS_COUNT);
    ss.error_count = 4;
    cJSON *j = ecat_slave_status_json(&ss, false);
    TEST_ASSERT_NOT_NULL(j);
    TEST_ASSERT_EQUAL_DOUBLE(3, num(j, "position"));
    TEST_ASSERT_EQUAL_STRING("Slave", cJSON_GetObjectItemCaseSensitive(j, "name")->valuestring);
    TEST_ASSERT_EQUAL_STRING("SAFE-OP", cJSON_GetObjectItemCaseSensitive(j, "state")->valuestring);
    TEST_ASSERT_EQUAL_DOUBLE(0x0030, num(j, "al_status_code"));
    TEST_ASSERT_EQUAL_DOUBLE(4, num(j, "error_count"));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "has_error")));
    TEST_ASSERT_NULL(cJSON_GetObjectItemCaseSensitive(j, "al_state_raw"));
    cJSON_Delete(j);

    j = ecat_slave_status_json(&ss, true);
    TEST_ASSERT_EQUAL_DOUBLE(EC_STATE_SAFE_OP, num(j, "al_state_raw"));
    cJSON_Delete(j);
}

void test_json_DcSlave_ShouldAddTopologyIdentityAndDcFields(void)
{
    make_bus();
    ecat_slave_status_t ss = filled(3, g_bus, BUS_COUNT);
    for (int diagnostics = 0; diagnostics <= 1; diagnostics++) {
        cJSON *j = ecat_slave_status_json(&ss, diagnostics != 0);
        TEST_ASSERT_EQUAL_DOUBLE(2, num(j, "parent"));
        TEST_ASSERT_EQUAL_DOUBLE(0x01, num(j, "active_ports"));
        TEST_ASSERT_EQUAL_DOUBLE(1, num(j, "link_count"));
        TEST_ASSERT_EQUAL_DOUBLE(0x0F, num(j, "port_types"));
        TEST_ASSERT_EQUAL_DOUBLE(0x00000002, num(j, "vendor_id"));
        TEST_ASSERT_EQUAL_DOUBLE(0x200e6012, num(j, "product_code"));
        TEST_ASSERT_EQUAL_DOUBLE(0x006a0064, num(j, "revision"));
        TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "has_dc")));
        TEST_ASSERT_EQUAL_DOUBLE(0, num(j, "entry_port"));
        TEST_ASSERT_EQUAL_DOUBLE(1, num(j, "dc_parent"));
        TEST_ASSERT_EQUAL_DOUBLE(1, num(j, "dc_parent_port"));
        TEST_ASSERT_EQUAL_DOUBLE(1530, num(j, "propagation_delay_ns"));
        cJSON_Delete(j);
    }
}

void test_json_FirstDcSlave_ShouldLeaveOutItsParentPortAndDelay(void)
{
    /* Its DC parent is the master: SOEM measures neither a parent port nor a delay */
    make_bus();
    ecat_slave_status_t ss = filled(1, g_bus, BUS_COUNT);
    cJSON *j = ecat_slave_status_json(&ss, false);
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "has_dc")));
    TEST_ASSERT_EQUAL_DOUBLE(0, num(j, "entry_port"));
    TEST_ASSERT_EQUAL_DOUBLE(0, num(j, "dc_parent"));
    for (size_t i = 0; i < sizeof(DC_PARENT_ONLY) / sizeof(DC_PARENT_ONLY[0]); i++)
        TEST_ASSERT_NULL_MESSAGE(cJSON_GetObjectItemCaseSensitive(j, DC_PARENT_ONLY[i]), DC_PARENT_ONLY[i]);
    cJSON_Delete(j);
}

void test_json_SlaveWithoutDc_ShouldLeaveOutWhatSoemDidNotMeasure(void)
{
    make_bus();
    ecat_slave_status_t ss = filled(2, g_bus, BUS_COUNT);
    cJSON *j = ecat_slave_status_json(&ss, true);
    TEST_ASSERT_EQUAL_DOUBLE(1, num(j, "parent"));
    TEST_ASSERT_EQUAL_DOUBLE(2, num(j, "link_count"));
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(j, "has_dc")));
    for (size_t i = 0; i < DC_ONLY_COUNT; i++)
        TEST_ASSERT_NULL_MESSAGE(cJSON_GetObjectItemCaseSensitive(j, DC_ONLY[i]), DC_ONLY[i]);
    cJSON_Delete(j);
}

void test_json_WithoutBusInfo_ShouldNotInventTopology(void)
{
    /* No SOEM slave yet: no topology or identity fields, rather than zeros that read as
     * "behind the master, on port 0" */
    ecat_slave_status_t ss = filled(1, NULL, 0);
    cJSON *j = ecat_slave_status_json(&ss, true);
    const char *absent[] = {"parent", "active_ports", "link_count", "port_types", "vendor_id",
                            "product_code", "revision", "has_dc"};
    for (size_t i = 0; i < sizeof(absent) / sizeof(absent[0]); i++)
        TEST_ASSERT_NULL_MESSAGE(cJSON_GetObjectItemCaseSensitive(j, absent[i]), absent[i]);
    for (size_t i = 0; i < DC_ONLY_COUNT; i++)
        TEST_ASSERT_NULL_MESSAGE(cJSON_GetObjectItemCaseSensitive(j, DC_ONLY[i]), DC_ONLY[i]);
    cJSON_Delete(j);
}
