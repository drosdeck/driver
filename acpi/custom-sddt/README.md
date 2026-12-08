# Policorp Linux — SSDT ACPI incorporada ao kernel

Laboratório de aprendizado sobre ACPI, AML e ACPICA no kernel Linux. O objetivo é carregar uma SSDT complementar diretamente pelo kernel, executar métodos e acessar objetos existentes no namespace ACPI, sem alterar a BIOS.

## 1. Pré-requisitos

```bash
sudo apt-get install acpica-tools xxd
```

Utilize uma árvore de código-fonte do kernel Linux x86 e um kernel de testes, preferencialmente em uma máquina virtual para os primeiros experimentos.

## 2. Criar uma SSDT simples

Crie `policorp.asl`:

```asl
DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
{
    Method (PCT0, 0, NotSerialized)
    {
        Return (0x2A)
    }
}
```

O método `\PCT0` retorna 42. A tabela possui OEM ID `POLICP` e OEM Table ID `POLITEST`.

```bash
iasl policorp.asl
iasl -d policorp.aml
```

## 3. Incorporar o AML diretamente no arquivo C

Gere o array hexadecimal, sem utilizar um header separado:

```bash
xxd -i policorp.aml | sed \
    -e 's/^unsigned char policorp_aml\[\]/static const u8 policorp_ssdt[] __initconst/' \
    -e '/^unsigned int policorp_aml_len/d'
```

Crie `drivers/acpi/x86/policorp_ssdt.c` e substitua o comentário dentro do array pelos bytes gerados acima.

```c
// SPDX-License-Identifier: GPL-2.0-only
#define pr_fmt(fmt) "ACPI: Policorp: " fmt

#include <linux/acpi.h>
#include <linux/init.h>
#include <linux/printk.h>
#include <linux/slab.h>

static const u8 policorp_ssdt[] __initconst = {
    /* Inserir os bytes gerados pelo xxd. */
};

static int __init policorp_ssdt_init(void)
{
    struct acpi_table_header *ssdt;
    unsigned long long value;
    acpi_status status;

    if (acpi_disabled)
        return 0;

    ssdt = kmemdup(policorp_ssdt, sizeof(policorp_ssdt), GFP_KERNEL);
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

    status = acpi_evaluate_integer(NULL, "\\PCT0", NULL, &value);
    if (ACPI_FAILURE(status)) {
        pr_err("Unable to evaluate PCT0: %s\n",
               acpi_format_exception(status));
        return -ENODEV;
    }

    pr_info("PCT0 returned: %llu\n", value);
    return 0;
}
subsys_initcall_sync(policorp_ssdt_init);
```

O array `__initconst` é descartado após a inicialização. A cópia feita por `kmemdup()` permanece alocada após o carregamento porque o ACPICA pode continuar usando a tabela. Para outros kernels, confirme o contrato de propriedade da memória de `acpi_load_table()`, inclusive nos caminhos de falha.

## 4. Integrar ao build do kernel

Em `drivers/acpi/Kconfig`, dentro do bloco ACPI:

```kconfig
config ACPI_POLICORP_TEST
    bool "Policorp experimental ACPI SSDT"
    depends on X86
    default n
    help
      Load an experimental built-in SSDT for development and testing.
      If unsure, say N.
```

Em `drivers/acpi/x86/Makefile`:

```makefile
acpi-x86-$(CONFIG_ACPI_POLICORP_TEST) += policorp_ssdt.o
```

Na raiz do kernel:

```bash
scripts/config --enable ACPI_POLICORP_TEST
make olddefconfig
grep CONFIG_ACPI_POLICORP_TEST .config
```

Compile e instale o kernel pelo procedimento habitual da distribuição. Mantenha um kernel anterior disponível para recuperação.

## 5. Validar a tabela

```bash
sudo dmesg | grep 'ACPI: Policorp'
sudo acpidump -s | grep POLITEST
sudo grep -al POLITEST /sys/firmware/acpi/tables/dynamic/*
```

Log esperado:

```text
ACPI: Policorp: SSDT loaded successfully
ACPI: Policorp: PCT0 returned: 42
```

A tabela deve aparecer no sysfs dinâmico quando a interface estiver disponível. A visibilidade no `acpidump` depende do backend utilizado.

Para extrair e descompilar (ajuste SSDT1 para o arquivo identificado):

```bash
sudo cp /sys/firmware/acpi/tables/dynamic/SSDT1 /tmp/policorp.aml
cd /tmp
iasl -d policorp.aml
cat policorp.dsl
```

## 6. Variáveis e argumentos AML

Substitua o conteúdo ASL pelo exemplo abaixo para testar leitura e escrita de uma variável própria:

```asl
DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
{
    Name (PVAR, Zero)
    Method (PGET, 0, NotSerialized)
    {
        Return (PVAR)
    }
    Method (PSET, 1, Serialized)
    {
        Store (Arg0, PVAR)
    }
}
```

No C, substitua a avaliação de PCT0 por:

```c
status = acpi_execute_simple_method(NULL, "\\PSET", 100);
if (ACPI_FAILURE(status))
    return -ENODEV;

status = acpi_evaluate_integer(NULL, "\\PGET", NULL, &value);
if (ACPI_FAILURE(status))
    return -ENODEV;

pr_info("PVAR returned: %llu\n", value);
```

Resultado esperado: 100. A cada novo exemplo, recompile o ASL, regenere o array C e ajuste o método chamado pelo kernel.

## 7. Acessar objetos da DSDT

DSDT e SSDTs compartilham o namespace ACPI. `External()` declara o tipo e caminho de um objeto definido em outra tabela; não cria o objeto real.

Supondo que a DSDT contenha `Name (TVAL, 0x10)` dentro de `Scope (\_SB)`:

```asl
DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
{
    External (\_SB.TVAL, IntObj)
    Method (PGET, 0, NotSerialized)
    {
        Return (\_SB.TVAL)
    }
    Method (PSET, 1, Serialized)
    {
        Store (Arg0, \_SB.TVAL)
    }
}
```

O método PGET lê o objeto original e PSET altera seu valor em execução, não na BIOS. Comece somente com leitura. Não escreva em objetos de firmware sem conhecer sua finalidade, especialmente campos do Embedded Controller. `Serialized` não sincroniza automaticamente acessos realizados por outros métodos do firmware.

| Tipo ASL | Objeto |
| --- | --- |
| IntObj | Inteiro |
| StrObj | String |
| BuffObj | Buffer |
| PkgObj | Package |
| DeviceObj | Dispositivo |
| MethodObj | Método |
| FieldUnitObj | Campo |
| OpRegionObj | OperationRegion |
| MutexObj | Mutex |

## 8. Notificar um dispositivo da DSDT

Exemplo ilustrativo para uma bateria ACPI:

```asl
DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
{
    External (\_SB.PCI0.LPCB.EC0.BAT0, DeviceObj)
    Method (PNTF, 0, NotSerialized)
    {
        If (CondRefOf (\_SB.PCI0.LPCB.EC0.BAT0))
        {
            Notify (\_SB.PCI0.LPCB.EC0.BAT0, 0x80)
            Return (One)
        }
        Return (Zero)
    }
}
```

No C:

```c
status = acpi_evaluate_integer(NULL, "\\PNTF", NULL, &value);
if (ACPI_SUCCESS(status))
    pr_info("Notification result: %llu\n", value);
```

`CondRefOf()` verifica a existência do objeto. O retorno 1 indica que o método executou a instrução Notify, não que o driver já processou a notificação. O processamento é assíncrono. Execute o teste após o driver registrar seu handler; a inicialização usada no primeiro experimento pode ser cedo demais.

| Notificação de bateria | Significado |
| --- | --- |
| 0x80 | Alteração do estado |
| 0x81 | Alteração das informações |
| 0x82 | Alteração do limite de manutenção, quando suportado |

Os códigos dependem do tipo de dispositivo. Para acompanhar o evento, pode-se instrumentar temporariamente `acpi_battery_notify()` em `drivers/acpi/battery.c` ou usar tracing, se disponível.

## 9. Executar métodos existentes

Exemplo de leitura do estado da bateria através de `_BST`:

```asl
DefinitionBlock ("", "SSDT", 2, "POLICP", "POLITEST", 1)
{
    External (\_SB.PCI0.LPCB.EC0.BAT0._BST, MethodObj)
    Method (PBST, 0, NotSerialized)
    {
        Return (\_SB.PCI0.LPCB.EC0.BAT0._BST ())
    }
}
```

O retorno é um Package. Exemplo C, em contexto de processo:

```c
struct acpi_buffer output = { ACPI_ALLOCATE_BUFFER, NULL };
union acpi_object *obj;

status = acpi_evaluate_object(NULL, "\\PBST", NULL, &output);
if (ACPI_SUCCESS(status)) {
    obj = output.pointer;
    if (obj && obj->type == ACPI_TYPE_PACKAGE)
        pr_info("BST package: %u elements\n", obj->package.count);
}
kfree(output.pointer);
```

Valide a quantidade e os tipos dos elementos antes de acessar seus valores.

## 10. Identificar os caminhos reais

```bash
mkdir -p acpi-dump
cd acpi-dump
sudo acpidump -b
iasl -d dsdt.dat
grep -n -B 5 -A 20 PNP0C0A dsdt.dsl
```

`PNP0C0A` identifica uma bateria Control Method Battery. Examine os Scopes que envolvem o Device para determinar seu caminho absoluto. Se o objeto estiver em uma SSDT, examine também as demais tabelas. Os caminhos BAT0 e TVAL deste documento são exemplos, não foram verificados em um equipamento específico.

## 11. Restringir por DMI e evoluir o laboratório

Para testes dependentes do hardware, utilize uma tabela `struct dmi_system_id` e `dmi_check_system()` antes de carregar a SSDT. Confirme fabricante, placa e versão de BIOS quando necessário. Evite colisões com nomes existentes no namespace.

O patch de referência da AMD para ASUS G513QY carrega a SSDT CPML05FX, adiciona o método FX05 e instala um handler para GPE 0x05. O método original _L05 permanece no namespace; seu tratamento de evento é substituído pelo handler. O AML é executado fora do contexto de interrupção e o GPE é reativado após o processamento das notificações. Essa técnica é mais complexa que nosso primeiro experimento e exige validação dos caminhos de erro e do ciclo de vida dos recursos.

## 12. Estado da validação

- Carregamento da SSDT simples: funcionamento confirmado pelo usuário no experimento inicial.
- Variáveis, objetos externos, notificações e retorno de Package: exemplos didáticos ainda não validados no equipamento.
- O código é experimental; não habilitar indiscriminadamente em kernels de produção.

## Referências

- [ACPI Specification](https://uefi.org/specifications)
- [ACPICA](https://github.com/acpica/acpica)
- [Linux — ACPI table override](https://docs.kernel.org/admin-guide/acpi/initrd_table_override.html)
- [Linux — código-fonte ACPI](https://github.com/torvalds/linux/tree/master/drivers/acpi)
- [Discussão relacionada ao problema AMD dGPU](https://gitlab.freedesktop.org/drm/amd/-/work_items/6061)
