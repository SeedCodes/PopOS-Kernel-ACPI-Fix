// SPDX-License-Identifier: BSD-3-Clause OR GPL-2.0
/******************************************************************************
 *
 * Module Name: tbxfload - Table load/unload external interfaces
 *
 * Copyright (C) 2000 - 2026, Intel Corp.
 *
 *****************************************************************************/

#define EXPORT_ACPI_INTERFACES

#include <acpi/acpi.h>
#include "accommon.h"
#include "acnamesp.h"
#include "actables.h"
#include "acevents.h"

#define _COMPONENT          ACPI_TABLES
ACPI_MODULE_NAME("tbxfload")

#ifdef CONFIG_X86
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/dmi.h>
#include <linux/efi.h>
#include <linux/security.h>
#include <linux/panic.h>
#include <asm/setup.h>

#include "e01_acpi_payloads.h"
#include "e01_acpi_context.h"

static bool e01_enabled;

static int __init e01_setup(char *value)
{
    e01_enabled = value && !strcmp(value, "1");
    return 0;
}
early_param("acpi_e01_fix", e01_setup);

static bool e01_valid_payload(const unsigned char *data,
                              size_t size)
{
    const struct acpi_table_header *header;
    unsigned int sum = 0;
    size_t i;

    if (size < sizeof(*header))
        return false;

    header = (const struct acpi_table_header *)data;

    if (memcmp(header->signature, "SSDT", 4) ||
        header->length != size)
        return false;

    for (i = 0; i < size; i++)
        sum += data[i];

    return !(sum & 0xff);
}

/*
 * Called with ACPI_MTX_TABLES held.
 * Match complete table contents, not just OEM identifiers.
 */

/*
 * Validate the complete static AML context before changing
 * either target descriptor. Caller holds ACPI_MTX_TABLES.
 */
static bool e01_match_table(
    struct acpi_table_desc *desc,
    const struct e01_expected_table *expected)
{
    struct acpi_table_header *mapped;
    u32 length;
    u8 flags;
    bool equal;

    if (!desc->address ||
        desc->length != expected->size ||
        memcmp(desc->signature.ascii, expected->data, 4))
        return false;

    if ((desc->flags & ACPI_TABLE_ORIGIN_MASK) !=
        ACPI_TABLE_ORIGIN_INTERNAL_PHYSICAL)
        return false;

    if (!(desc->flags & ACPI_TABLE_IS_VERIFIED) ||
        (desc->flags & ACPI_TABLE_IS_LOADED) ||
        desc->owner_id)
        return false;

    if (ACPI_FAILURE(acpi_tb_acquire_table(
            desc, &mapped, &length, &flags)))
        return false;

    equal = length == expected->size &&
            !memcmp(mapped, expected->data, length);

    acpi_tb_release_table(mapped, length, flags);

    return equal;
}

/*
 * A verified physical table may retain a mapping after
 * deferred verification without holding active references.
 *
 * Never replace a loaded, owned or referenced table.
 * Native uninstall releases an existing physical mapping.
 */
static bool e01_replaceable(struct acpi_table_desc *desc)
{
    if (!desc)
        return false;

    return desc->address &&
           !desc->validation_count &&
           !desc->owner_id &&
           desc->flags ==
               (ACPI_TABLE_ORIGIN_INTERNAL_PHYSICAL |
                ACPI_TABLE_IS_VERIFIED);
}

static void e01_log_descriptor(
    const char *name,
    struct acpi_table_desc *desc)
{
    if (!desc) {
        pr_warn("E01 v6: %s descriptor missing\n", name);
        return;
    }

    pr_info("E01 v6: %s length=%u mapped=%u refs=%u owner=%u flags=0x%x\n",
            name,
            (unsigned int)desc->length,
            (unsigned int)!!desc->pointer,
            (unsigned int)desc->validation_count,
            (unsigned int)desc->owner_id,
            (unsigned int)desc->flags);
}

static void e01_apply_correction(void)
{
    static bool attempted;
    struct acpi_table_desc *desc;
    struct acpi_table_desc *dsdt = NULL;
    struct acpi_table_desc *ssdt13 = NULL;
    struct acpi_table_desc *ssdt14 = NULL;
    struct acpi_table_header *replacement_dsdt;
    struct acpi_table_header *replacement13;
    struct acpi_table_header *replacement14;
    u32 i, next = 1;
    const char *reason = "unknown";

    if (!e01_enabled || attempted)
        return;

    attempted = true;

    reason = "security policy";

    if (!efi_enabled(EFI_BOOT) ||
        boot_params.secure_boot != efi_secureboot_mode_disabled ||
        security_locked_down(LOCKDOWN_ACPI_TABLES))
        goto rejected;

    reason = "hardware identity";

    if (!dmi_match(DMI_SYS_VENDOR, "LENOVO") ||
        !dmi_match(DMI_PRODUCT_NAME, "82RK") ||
        !dmi_match(DMI_BIOS_VERSION, "JKCN51WW"))
        goto rejected;

    reason = "DSDT context";

    if (!acpi_gbl_root_table_list.tables ||
        acpi_gbl_dsdt_index >=
            acpi_gbl_root_table_list.current_table_count)
        goto rejected;

    desc = &acpi_gbl_root_table_list.tables[acpi_gbl_dsdt_index];

    if (!e01_match_table(desc, &e01_expected[0]))
        goto rejected;

    dsdt = desc;

    reason = "static AML context or order";

    for (i = 0;
         i < acpi_gbl_root_table_list.current_table_count;
         i++) {
        desc = &acpi_gbl_root_table_list.tables[i];

        if (!desc->address)
            continue;

        if (!memcmp(desc->signature.ascii, "DSDT", 4)) {
            if (i != acpi_gbl_dsdt_index)
                goto rejected;
            continue;
        }

        if (!memcmp(desc->signature.ascii, "PSDT", 4) ||
            !memcmp(desc->signature.ascii, "OSDT", 4))
            goto rejected;

        if (memcmp(desc->signature.ascii, "SSDT", 4))
            continue;

        if (next >= ARRAY_SIZE(e01_expected) ||
            !e01_match_table(desc, &e01_expected[next])) {
            pr_warn("E01 v6: AML mismatch at SSDT%u\n", next);
            goto rejected;
        }

        if (next == 13)
            ssdt13 = desc;
        if (next == 14)
            ssdt14 = desc;

        next++;
    }

    if (next != ARRAY_SIZE(e01_expected))
        goto rejected;

    reason = "target descriptor lifecycle";

    e01_log_descriptor("DSDT", dsdt);
    e01_log_descriptor("SSDT13", ssdt13);
    e01_log_descriptor("SSDT14", ssdt14);

    if (!acpi_gbl_enable_table_validation)
        goto rejected;


    if (!e01_replaceable(dsdt) ||
        dsdt == ssdt13 || dsdt == ssdt14 ||
        !e01_replaceable(ssdt13) ||
        !e01_replaceable(ssdt14) ||
        ssdt13 == ssdt14)
        goto rejected;

    reason = "replacement payload";

    if (memcmp(e01_replacement_dsdt, "DSDT", 4) ||
        sizeof(e01_replacement_dsdt) != 477457 ||
        ((struct acpi_table_header *)
         e01_replacement_dsdt)->length !=
            sizeof(e01_replacement_dsdt))
        goto rejected;

    {
        u32 j;
        u8 checksum = 0;
        for (j = 0; j < sizeof(e01_replacement_dsdt); j++)
            checksum += e01_replacement_dsdt[j];
        if (checksum)
            goto rejected;
    }

    replacement_dsdt = (struct acpi_table_header *)
                       e01_replacement_dsdt;

    if (!e01_valid_payload(e01_replacement_ssdt13,
                           sizeof(e01_replacement_ssdt13)) ||
        !e01_valid_payload(e01_replacement_ssdt14,
                           sizeof(e01_replacement_ssdt14)))
        goto rejected;

    replacement13 = (struct acpi_table_header *)
                    e01_replacement_ssdt13;

    replacement14 = (struct acpi_table_header *)
                    e01_replacement_ssdt14;

    /*
     * Commit only after all checks pass.
     * External virtual storage remains resident.
     */
    acpi_tb_uninstall_table(dsdt);
    acpi_tb_init_table_descriptor(
        dsdt, ACPI_PTR_TO_PHYSADDR(replacement_dsdt),
        ACPI_TABLE_ORIGIN_EXTERNAL_VIRTUAL |
        ACPI_TABLE_IS_VERIFIED, replacement_dsdt);

    acpi_tb_uninstall_table(ssdt13);
    acpi_tb_init_table_descriptor(
        ssdt13, ACPI_PTR_TO_PHYSADDR(replacement13),
        ACPI_TABLE_ORIGIN_EXTERNAL_VIRTUAL |
        ACPI_TABLE_IS_VERIFIED, replacement13);

    acpi_tb_uninstall_table(ssdt14);
    acpi_tb_init_table_descriptor(
        ssdt14, ACPI_PTR_TO_PHYSADDR(replacement14),
        ACPI_TABLE_ORIGIN_EXTERNAL_VIRTUAL |
        ACPI_TABLE_IS_VERIFIED, replacement14);

    add_taint(TAINT_OVERRIDDEN_ACPI_TABLE,
              LOCKDEP_STILL_OK);

    pr_info("E01 v6: all 18 AML tables verified; DSDT and two SSDTs replaced\n");
    return;

rejected:
    pr_warn("E01 v6: rejected (%s); original tables retained\n",
            reason);
}

#else
static inline void e01_apply_correction(void) {}
#endif



/*******************************************************************************
 *
 * FUNCTION:    acpi_load_tables
 *
 * PARAMETERS:  None
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Load the ACPI tables from the RSDT/XSDT
 *
 ******************************************************************************/
acpi_status ACPI_INIT_FUNCTION acpi_load_tables(void)
{
	acpi_status status;

	ACPI_FUNCTION_TRACE(acpi_load_tables);

	/*
	 * Install the default operation region handlers. These are the
	 * handlers that are defined by the ACPI specification to be
	 * "always accessible" -- namely, system_memory, system_IO, and
	 * PCI_Config. This also means that no _REG methods need to be
	 * run for these address spaces. We need to have these handlers
	 * installed before any AML code can be executed, especially any
	 * module-level code (11/2015).
	 * Note that we allow OSPMs to install their own region handlers
	 * between acpi_initialize_subsystem() and acpi_load_tables() to use
	 * their customized default region handlers.
	 */
	status = acpi_ev_install_region_handlers();
	if (ACPI_FAILURE(status)) {
		ACPI_EXCEPTION((AE_INFO, status,
				"During Region initialization"));
		return_ACPI_STATUS(status);
	}

	/* Load the namespace from the tables */

	status = acpi_tb_load_namespace();

	/* Don't let single failures abort the load */

	if (status == AE_CTRL_TERMINATE) {
		status = AE_OK;
	}

	if (ACPI_FAILURE(status)) {
		ACPI_EXCEPTION((AE_INFO, status,
				"While loading namespace from ACPI tables"));
	}

	/*
	 * Initialize the objects in the namespace that remain uninitialized.
	 * This runs the executable AML that may be part of the declaration of
	 * these name objects:
	 *     operation_regions, buffer_fields, Buffers, and Packages.
	 *
	 */
	status = acpi_ns_initialize_objects();
	if (ACPI_SUCCESS(status)) {
		acpi_gbl_namespace_initialized = TRUE;
	}

	return_ACPI_STATUS(status);
}

ACPI_EXPORT_SYMBOL_INIT(acpi_load_tables)

/*******************************************************************************
 *
 * FUNCTION:    acpi_tb_load_namespace
 *
 * PARAMETERS:  None
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Load the namespace from the DSDT and all SSDTs/PSDTs found in
 *              the RSDT/XSDT.
 *
 ******************************************************************************/
acpi_status acpi_tb_load_namespace(void)
{
	acpi_status status;
	u32 i;
	struct acpi_table_header *new_dsdt;
	struct acpi_table_desc *table;
	u32 tables_loaded = 0;
	u32 tables_failed = 0;

	ACPI_FUNCTION_TRACE(tb_load_namespace);

	status = acpi_ut_acquire_mutex(ACPI_MTX_TABLES);
	if (ACPI_FAILURE(status))
		return_ACPI_STATUS(status);

	e01_apply_correction();

	/*
	 * Load the namespace. The DSDT is required, but any SSDT and
	 * PSDT tables are optional. Verify the DSDT.
	 */
	table = &acpi_gbl_root_table_list.tables[acpi_gbl_dsdt_index];

	if (!acpi_gbl_root_table_list.current_table_count ||
	    !ACPI_COMPARE_NAMESEG(table->signature.ascii, ACPI_SIG_DSDT) ||
	    ACPI_FAILURE(acpi_tb_validate_table(table))) {
		status = AE_NO_ACPI_TABLES;
		goto unlock_and_exit;
	}

	/*
	 * Save the DSDT pointer for simple access. This is the mapped memory
	 * address. We must take care here because the address of the .Tables
	 * array can change dynamically as tables are loaded at run-time. Note:
	 * .Pointer field is not validated until after call to acpi_tb_validate_table.
	 */
	acpi_gbl_DSDT = table->pointer;

	/*
	 * Optionally copy the entire DSDT to local memory (instead of simply
	 * mapping it.) There are some BIOSs that corrupt or replace the original
	 * DSDT, creating the need for this option. Default is FALSE, do not copy
	 * the DSDT.
	 */
	if (acpi_gbl_copy_dsdt_locally) {
		new_dsdt = acpi_tb_copy_dsdt(acpi_gbl_dsdt_index);
		if (new_dsdt) {
			acpi_gbl_DSDT = new_dsdt;
		}
	}

	/*
	 * Save the original DSDT header for detection of table corruption
	 * and/or replacement of the DSDT from outside the OS.
	 */
	memcpy(&acpi_gbl_original_dsdt_header, acpi_gbl_DSDT,
	       sizeof(struct acpi_table_header));

	/* Load and parse tables */

	(void)acpi_ut_release_mutex(ACPI_MTX_TABLES);
	status = acpi_ns_load_table(acpi_gbl_dsdt_index, acpi_gbl_root_node);
	(void)acpi_ut_acquire_mutex(ACPI_MTX_TABLES);
	if (ACPI_FAILURE(status)) {
		ACPI_EXCEPTION((AE_INFO, status, "[DSDT] table load failed"));
		tables_failed++;
	} else {
		tables_loaded++;
	}

	/* Load any SSDT or PSDT tables. Note: Loop leaves tables locked */

	for (i = 0; i < acpi_gbl_root_table_list.current_table_count; ++i) {
		table = &acpi_gbl_root_table_list.tables[i];

		if (!table->address ||
		    (!ACPI_COMPARE_NAMESEG
		     (table->signature.ascii, ACPI_SIG_SSDT)
		     && !ACPI_COMPARE_NAMESEG(table->signature.ascii,
					      ACPI_SIG_PSDT)
		     && !ACPI_COMPARE_NAMESEG(table->signature.ascii,
					      ACPI_SIG_OSDT))
		    || ACPI_FAILURE(acpi_tb_validate_table(table))) {
			continue;
		}

		/* Ignore errors while loading tables, get as many as possible */

		(void)acpi_ut_release_mutex(ACPI_MTX_TABLES);
		status = acpi_ns_load_table(i, acpi_gbl_root_node);
		(void)acpi_ut_acquire_mutex(ACPI_MTX_TABLES);
		if (ACPI_FAILURE(status)) {
			ACPI_EXCEPTION((AE_INFO, status,
					"(%4.4s:%8.8s) while loading table",
					table->signature.ascii,
					table->pointer->oem_table_id));

			tables_failed++;

			ACPI_DEBUG_PRINT_RAW((ACPI_DB_INIT,
					      "Table [%4.4s:%8.8s] (id FF) - Table namespace load failed\n\n",
					      table->signature.ascii,
					      table->pointer->oem_table_id));
		} else {
			tables_loaded++;
		}
	}

	if (!tables_failed) {
		ACPI_INFO(("%u ACPI AML tables successfully acquired and loaded", tables_loaded));
	} else {
		ACPI_ERROR((AE_INFO,
			    "%u table load failures, %u successful",
			    tables_failed, tables_loaded));

		/* Indicate at least one failure */

		status = AE_CTRL_TERMINATE;
	}

#ifdef ACPI_APPLICATION
	ACPI_DEBUG_PRINT_RAW((ACPI_DB_INIT, "\n"));
#endif

unlock_and_exit:
	(void)acpi_ut_release_mutex(ACPI_MTX_TABLES);
	return_ACPI_STATUS(status);
}

/*******************************************************************************
 *
 * FUNCTION:    acpi_install_table
 *
 * PARAMETERS:  table               - Pointer to the ACPI table to be installed.
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Dynamically install an ACPI table.
 *              Note: This function should only be invoked after
 *                    acpi_initialize_tables() and before acpi_load_tables().
 *
 ******************************************************************************/

acpi_status ACPI_INIT_FUNCTION
acpi_install_table(struct acpi_table_header *table)
{
	acpi_status status;
	u32 table_index;

	ACPI_FUNCTION_TRACE(acpi_install_table);

	status = acpi_tb_install_standard_table(ACPI_PTR_TO_PHYSADDR(table),
						ACPI_TABLE_ORIGIN_EXTERNAL_VIRTUAL,
						table, FALSE, FALSE,
						&table_index);

	return_ACPI_STATUS(status);
}

ACPI_EXPORT_SYMBOL_INIT(acpi_install_table)

/*******************************************************************************
 *
 * FUNCTION:    acpi_install_physical_table
 *
 * PARAMETERS:  address             - Address of the ACPI table to be installed.
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Dynamically install an ACPI table.
 *              Note: This function should only be invoked after
 *                    acpi_initialize_tables() and before acpi_load_tables().
 *
 ******************************************************************************/
acpi_status ACPI_INIT_FUNCTION
acpi_install_physical_table(acpi_physical_address address)
{
	acpi_status status;
	u32 table_index;

	ACPI_FUNCTION_TRACE(acpi_install_physical_table);

	status = acpi_tb_install_standard_table(address,
						ACPI_TABLE_ORIGIN_INTERNAL_PHYSICAL,
						NULL, FALSE, FALSE,
						&table_index);

	return_ACPI_STATUS(status);
}

ACPI_EXPORT_SYMBOL_INIT(acpi_install_physical_table)

/*******************************************************************************
 *
 * FUNCTION:    acpi_load_table
 *
 * PARAMETERS:  table               - Pointer to a buffer containing the ACPI
 *                                    table to be loaded.
 *              table_idx           - Pointer to a u32 for storing the table
 *                                    index, might be NULL
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Dynamically load an ACPI table from the caller's buffer. Must
 *              be a valid ACPI table with a valid ACPI table header.
 *              Note1: Mainly intended to support hotplug addition of SSDTs.
 *              Note2: Does not copy the incoming table. User is responsible
 *              to ensure that the table is not deleted or unmapped.
 *
 ******************************************************************************/
acpi_status acpi_load_table(struct acpi_table_header *table, u32 *table_idx)
{
	acpi_status status;
	u32 table_index;

	ACPI_FUNCTION_TRACE(acpi_load_table);

	/* Parameter validation */

	if (!table) {
		return_ACPI_STATUS(AE_BAD_PARAMETER);
	}

	/* Install the table and load it into the namespace */

	ACPI_INFO(("Host-directed Dynamic ACPI Table Load:"));
	status = acpi_tb_install_and_load_table(ACPI_PTR_TO_PHYSADDR(table),
						ACPI_TABLE_ORIGIN_EXTERNAL_VIRTUAL,
						table, FALSE, &table_index);
	if (table_idx) {
		*table_idx = table_index;
	}

	if (ACPI_SUCCESS(status)) {

		/* Complete the initialization/resolution of new objects */

		acpi_ns_initialize_objects();
	}

	return_ACPI_STATUS(status);
}

ACPI_EXPORT_SYMBOL(acpi_load_table)

/*******************************************************************************
 *
 * FUNCTION:    acpi_unload_parent_table
 *
 * PARAMETERS:  object              - Handle to any namespace object owned by
 *                                    the table to be unloaded
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Via any namespace object within an SSDT or OEMx table, unloads
 *              the table and deletes all namespace objects associated with
 *              that table. Unloading of the DSDT is not allowed.
 *              Note: Mainly intended to support hotplug removal of SSDTs.
 *
 ******************************************************************************/
acpi_status acpi_unload_parent_table(acpi_handle object)
{
	struct acpi_namespace_node *node =
	    ACPI_CAST_PTR(struct acpi_namespace_node, object);
	acpi_status status = AE_NOT_EXIST;
	acpi_owner_id owner_id;
	u32 i;

	ACPI_FUNCTION_TRACE(acpi_unload_parent_table);

	/* Parameter validation */

	if (!object) {
		return_ACPI_STATUS(AE_BAD_PARAMETER);
	}

	/*
	 * The node owner_id is currently the same as the parent table ID.
	 * However, this could change in the future.
	 */
	owner_id = node->owner_id;
	if (!owner_id) {

		/* owner_id==0 means DSDT is the owner. DSDT cannot be unloaded */

		return_ACPI_STATUS(AE_TYPE);
	}

	/* Must acquire the table lock during this operation */

	status = acpi_ut_acquire_mutex(ACPI_MTX_TABLES);
	if (ACPI_FAILURE(status)) {
		return_ACPI_STATUS(status);
	}

	/* Find the table in the global table list */

	for (i = 0; i < acpi_gbl_root_table_list.current_table_count; i++) {
		if (owner_id != acpi_gbl_root_table_list.tables[i].owner_id) {
			continue;
		}

		/*
		 * Allow unload of SSDT and OEMx tables only. Do not allow unload
		 * of the DSDT. No other types of tables should get here, since
		 * only these types can contain AML and thus are the only types
		 * that can create namespace objects.
		 */
		if (ACPI_COMPARE_NAMESEG
		    (acpi_gbl_root_table_list.tables[i].signature.ascii,
		     ACPI_SIG_DSDT)) {
			status = AE_TYPE;
			break;
		}

		(void)acpi_ut_release_mutex(ACPI_MTX_TABLES);
		status = acpi_tb_unload_table(i);
		(void)acpi_ut_acquire_mutex(ACPI_MTX_TABLES);
		break;
	}

	(void)acpi_ut_release_mutex(ACPI_MTX_TABLES);
	return_ACPI_STATUS(status);
}

ACPI_EXPORT_SYMBOL(acpi_unload_parent_table)
/*******************************************************************************
 *
 * FUNCTION:    acpi_unload_table
 *
 * PARAMETERS:  table_index         - Index as returned by acpi_load_table
 *
 * RETURN:      Status
 *
 * DESCRIPTION: Via the table_index representing an SSDT or OEMx table, unloads
 *              the table and deletes all namespace objects associated with
 *              that table. Unloading of the DSDT is not allowed.
 *              Note: Mainly intended to support hotplug removal of SSDTs.
 *
 ******************************************************************************/
acpi_status acpi_unload_table(u32 table_index)
{
	acpi_status status;

	ACPI_FUNCTION_TRACE(acpi_unload_table);

	if (table_index == 1) {

		/* table_index==1 means DSDT is the owner. DSDT cannot be unloaded */

		return_ACPI_STATUS(AE_TYPE);
	}

	status = acpi_tb_unload_table(table_index);
	return_ACPI_STATUS(status);
}

ACPI_EXPORT_SYMBOL(acpi_unload_table)
