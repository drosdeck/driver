# ACPICA — `acpi_ns_simple_repair()`

## Objetivo

A função, localizada em `drivers/acpi/acpica/nsrepair.c`, tenta corrigir objetos retornados durante a avaliação de nomes ACPI predefinidos quando não correspondem aos requisitos da especificação. Atua sobre objetos em memória, não modifica AML, DSDT ou SSDT.

## Parâmetros

| Parâmetro | Descrição |
|---|---|
| `info` | Contexto da avaliação, incluindo nome, tipo retornado e flags. |
| `expected_btypes` | Máscara dos tipos aceitos. |
| `package_index` | Índice do elemento ou `ACPI_NOT_PACKAGE_ELEMENT`. |
| `return_object_ptr` | Ponteiro duplo que permite substituir o objeto original. |

## Fluxo de execução

1. Inicializa `return_object` com o objeto original e `new_object` com NULL.
2. Consulta `acpi_ns_match_simple_repair()` para encontrar uma regra específica por nome, tipo e índice.
3. Se existir regra, chama `object_converter()`. Um erro é propagado imediatamente; um novo objeto leva ao rótulo `object_repaired`.
4. Verifica se o tipo retornado já é aceito pela máscara `expected_btypes`. Nesse caso retorna `AE_OK`.
5. Trata retornos NULL e tenta reparar elementos ausentes de Package quando aplicável.
6. Tenta conversões genéricas na ordem Integer, String, Buffer e Package, apenas para tipos permitidos.
7. Instala o objeto corrigido ou retorna `AE_AML_OPERAND_TYPE` se nenhuma tentativa funcionar.

## Reparos específicos

```c
predefined = acpi_ns_match_simple_repair(info->node,
                                        info->return_btype,
                                        package_index);
```

O conversor associado pode criar um objeto novo, retornar sucesso sem substituição ou retornar erro. A regra específica é consultada antes da validação genérica; portanto, mesmo um tipo aceito pode receber reparo específico.

## Validação do tipo

```c
if (info->return_btype & expected_btypes) {
    return (AE_OK);
}
```

A operação AND testa a interseção das máscaras. Por exemplo, `_HID` aceita Integer ou String. Isso não significa que qualquer conteúdo desses tipos seja semanticamente válido.

## Retorno NULL

Quando o objeto não existe, a função verifica se o retorno é obrigatório. Se for um elemento de Package e NONE não for permitido, tenta `acpi_ns_repair_null_element()`. Se o retorno obrigatório continuar ausente, retorna `AE_AML_NO_RETURN_VALUE`.

Mensagens possíveis:

```text
Found unexpected NULL package element
Missing expected return value
During return object analysis
```

A última mensagem é emitida quando o conversor específico retorna erro.

## Conversões genéricas

| Tipo esperado | Função |
|---|---|
| Integer | `acpi_ns_convert_to_integer()` |
| String | `acpi_ns_convert_to_string()` |
| Buffer | `acpi_ns_convert_to_buffer()` |
| Package | `acpi_ns_wrap_with_package()` |

A primeira conversão bem-sucedida encerra as tentativas. Nem todos os tipos e conteúdos são conversíveis. Erros das tentativas genéricas não são necessariamente propagados individualmente: se nenhuma funcionar, o status final é `AE_AML_OPERAND_TYPE`.

### Exemplo ilustrativo: `_STA`

```asl
Method (_STA, 0, NotSerialized)
{
    Return ("0x0F")
}
```

O retorno deveria ser Integer. A conversão de String numérica pode produzir Integer `0x0F`, dependendo das regras do conversor. A tabela AML original permanece inalterada.

### Encapsulamento em Package

Um retorno `Return (0x01)` pode ser encapsulado em um Package equivalente a `Return (Package () { 0x01 })` quando Package é esperado. O objeto original permanece como elemento do novo Package. O conteúdo ainda precisa passar pela validação posterior.

## Gerenciamento de referências

```c
if (package_index != ACPI_NOT_PACKAGE_ELEMENT) {
    if (!(info->return_flags & ACPI_OBJECT_WRAPPED)) {
        new_object->common.reference_count =
            return_object->common.reference_count;
    }
}
```

Para elementos de Package, a contagem do objeto original é copiada ao substituto, salvo quando a flag WRAPPED está presente. O caminho genérico de encapsulamento retorna separadamente, preservando o objeto original dentro do Package.

```c
acpi_ut_remove_reference(return_object);
*return_object_ptr = new_object;
info->return_flags |= ACPI_OBJECT_REPAIRED;
return (AE_OK);
```

O caminho comum decrementa a referência original, instala o novo objeto e sinaliza o reparo. A liberação efetiva depende da contagem de referências.

## Códigos de retorno

| Status | Significado |
|---|---|
| `AE_OK` | Tipo aceito ou reparo bem-sucedido. |
| `AE_AML_NO_RETURN_VALUE` | Retorno obrigatório ausente. |
| `AE_AML_OPERAND_TYPE` | Tipo não reparado. |
| Outros | Erro propagado pelo conversor específico. |

## Relação com `acpica_no_return_repair`

O parâmetro de boot `acpica_no_return_repair=1` desabilita o caminho normal de validação e reparo dos retornos predefinidos nas versões que implementam essa opção dessa forma. Não desabilita o carregamento das tabelas. Um objeto incorreto pode chegar ao consumidor sem reparo. O status interno de validação não implica necessariamente falha na execução AML: verificar os chamadores na versão estudada.

## Investigação de bugs

Pontos a investigar, sem constituir evidência de defeito:

- Contagens de referências de elementos compartilhados.
- Semântica de `ACPI_OBJECT_WRAPPED` e `ACPI_OBJECT_REPAIRED`.
- Alocações e liberações nos conversores, inclusive em falhas.
- Reparos de elementos NULL e caminhos de encapsulamento.
- Propagação de erros pelos chamadores.
- Invariantes de não nulidade dos objetos no caminho `object_repaired`.

Arquivos relacionados: `nsrepair.c`, `nsrepair2.c`, `nspredef.c`, `nsprepkg.c`, `nsconvert.c`, `nseval.c` e `utdelete.c`, dentro de `drivers/acpi/acpica/` (confirmar na árvore utilizada).

Para localizar os chamadores e mensagens na árvore local:

```sh
git grep -n 'acpi_ns_simple_repair' -- drivers/acpi/acpica
git grep -n 'acpi_gbl_disable_auto_repair' -- drivers/acpi
git grep -n 'Return type mismatch' -- drivers/acpi/acpica
git grep -n 'ACPI_OBJECT_WRAPPED' -- drivers/acpi/acpica
```

Para diagnóstico, consultar os logs com `journalctl -k -b` e verificar a disponibilidade de `CONFIG_ACPI_DEBUG` para mensagens `ACPI_DB_REPAIR`. Em testes controlados, KASAN e kmemleak podem ajudar a investigar acessos inválidos e vazamentos.

## Escopo e limitações

Documento baseado no trecho fornecido de `acpi_ns_simple_repair()`. As funções auxiliares e os chamadores não foram inspecionados na árvore local, e os exemplos AML não foram executados. Nenhum vazamento ou bug foi confirmado.
