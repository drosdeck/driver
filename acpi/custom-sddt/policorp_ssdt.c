// SPDX-License-Identifier: GPL-2.0-only
/*
 * policorp_ssdt.c - Experimental built-in ACPI SSDT
 *
 * DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
 * {
 *     Method (PCT0, 0, NotSerialized)
 *     {
 *         Return (0x2A)
 *     }
 * }
 */

#define pr_fmt(fmt) "ACPI: Policorp: " fmt

#include <linux/acpi.h>
#include <linux/init.h>
#include <linux/printk.h>
#include <linux/slab.h>

//static const u8 policorp_ssdt[] __initconst = {
    /* Inserir aqui os bytes gerados pelo xxd */
//};

/* a policorp_ssdt  foi gerado usado o arquivo policorp.asl abaixo
 
  DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
{
    Method (PCT0, 0, NotSerialized)
    {
        Return (0x2A)
    }
}

 foi compilado com o comando iasl policorp.asl e para converter para hexadecimal
 xxd -i policorp.aml

 mas para deixar no padra do kernel foi incrementado com este comando 

 xxd -i policorp.aml | \
sed -e 's/^unsigned char policorp_aml\[\]/static const u8 policorp_ssdt[] __initconst/' \
    -e '/^unsigned int policorp_aml_len/d'
 
 
para compular o arquivo  no arquivo
drivers/acpi/Kconfig
adicionar 

config ACPI_POLICORP_TEST
    bool "Policorp experimental ACPI SSDT"
    depends on X86
    help
      Load an experimental built-in SSDT containing
      a simple ACPI method for development and testing.

      If unsure, say N.
 

   E no arquivo drivers/acpi/x86/Makefile adicionar 
   acpi-x86-$(CONFIG_ACPI_POLICORP_TEST) += policorp_ssdt.o

   o .c fica em drivers/acpi/x86/policorp_ssdt.c
*/

static const u8 policorp_ssdt[] __initconst = {
  0x53, 0x53, 0x44, 0x54, 0x2e, 0x00, 0x00, 0x00, 0x02, 0xc6, 0x50, 0x4f,
  0x4c, 0x49, 0x43, 0x50, 0x50, 0x4f, 0x4c, 0x49, 0x54, 0x45, 0x53, 0x54,
  0x01, 0x00, 0x00, 0x00, 0x49, 0x4e, 0x54, 0x4c, 0x04, 0x04, 0x25, 0x20,
  0x14, 0x09, 0x50, 0x43, 0x54, 0x30, 0x00, 0xa4, 0x0a, 0x2a
};

static int __init policorp_ssdt_init(void)
{
    struct acpi_table_header *ssdt;
    unsigned long long value;
    acpi_status status;

    if (acpi_disabled)
        return 0;

    /*
     * ACPICA keeps using the table, so it must
     * remain allocated after initialization.
     */
    ssdt = kmemdup(policorp_ssdt,
                   sizeof(policorp_ssdt),
                   GFP_KERNEL);

    if (!ssdt)
        return -ENOMEM;

    status = acpi_load_table(ssdt, NULL);
    if (ACPI_FAILURE(status)) {
        pr_err("Unable to load SSDT: %s\n",
               acpi_format_exception(status));
        kfree(ssdt);
        return -ENODEV;
    }

    pr_info("SSDT loaded successfully\n");

    status = acpi_evaluate_integer(NULL, "\\PCT0",
                                   NULL, &value);

    if (ACPI_FAILURE(status)) {
        pr_err("Unable to evaluate PCT0: %s\n",
               acpi_format_exception(status));
        return -ENODEV;
    }

    pr_info("PCT0 returned: %llu\n", value);

    return 0;
}

subsys_initcall_sync(policorp_ssdt_init);
