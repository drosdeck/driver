# Policorp Linux — Especialização em ACPICA

## Aula 001 — Ciclo de vida dos objetos internos

**Data:** 9 de dezembro de 2026 | **Referência:** código Linux 7.3.4 apresentado durante a aula.

**Situação:** teoria concluída; laboratório concluído segundo relato do aluno. Logs do laboratório não foram disponibilizados para validação independente. Avaliação final: 9/12 (75%). Nenhum bug reproduzido experimentalmente.

## Objetivos

Compreender a alocação, inicialização, associação ao namespace, contagem de referências e destruição de operandos; distinguir cache de vazamento; identificar hipóteses de defeitos sem confundi-las com resultados comprovados.

## 1. Estruturas internas

| Estrutura | Finalidade |
|---|---|
| `struct acpi_namespace_node` | Nó com nome, tipo, objeto associado e vínculos parent/child/peer |
| `union acpi_operand_object` | Operando interno: Integer, String, Buffer, Package, Method etc. |
| `union acpi_object` | Representação externa para interfaces públicas |
| `union acpi_generic_state` | Estado auxiliar de processamento |

`descriptor_type` identifica a categoria do descritor; `common.type` identifica o tipo ACPI do operando. Validar um descritor não torna seguro um ponteiro já liberado.

```mermaid
flowchart TD
 N[Namespace node: TEST] -->|object| O[Operand: Integer]
 O --> V[integer.value = 0x1234]
```

## 2. Criação de operandos

`acpi_ut_create_internal_object_dbg()` em `utobject.c` obtém o descritor, chama `kmemleak_not_leak(object)` na versão apresentada e inicializa `common.type` e `common.reference_count = 1`.

REGION, BUFFER_FIELD e LOCAL_BANK_FIELD exigem um segundo descritor `ACPI_TYPE_LOCAL_EXTRA`, inicialmente com referência 1, ligado por `common.next_object`. Se a segunda alocação falhar, o primeiro descritor é devolvido via `acpi_ut_delete_object_desc()`.

`kmemleak_not_leak()` exclui a alocação dos relatórios de vazamento, mas permite examinar seu conteúdo em busca de ponteiros. Não prova ausência de vazamento. `kmemleak_ignore()` também exclui a região da busca por referências; `kmemleak_no_scan()` impede examinar seu conteúdo.

## 3. Alocação de descritores

`acpi_ut_allocate_object_desc_dbg()` chama `acpi_os_acquire_object(acpi_gbl_operand_cache)`, verifica NULL e marca `ACPI_DESC_TYPE_OPERAND`. A inicialização do tipo e do contador ocorre na função de criação de nível superior.

## 4. Camada OSL

A Operating System Services Layer abstrai serviços do sistema operacional. A mesma interface pode utilizar cache próprio em aplicações ACPICA ou cache nativo no Linux.

## 5. Cache interno ACPICA

Em `utcache.c`, `acpi_os_acquire_object(struct acpi_memory_list *cache)` valida o cache, adquire `ACPI_MTX_CACHES`, remove o primeiro objeto disponível, decrementa `current_depth`, libera o mutex e zera o objeto com `memset`. Se vazio, libera o mutex antes de `ACPI_ALLOCATE_ZEROED` para evitar deadlock. Contadores de rastreamento são condicionais e podem contabilizar tentativas antes do sucesso.

## 6. Seleção em compilação e tipos

`ACPI_LIBRARY` e `ACPI_APPLICATION` habilitam `ACPI_USE_LOCAL_CACHE` nos trechos apresentados. A definição genérica de `acpi_cache_t` é protegida por `#ifndef`: usa `struct acpi_memory_list` quando o cache local está habilitado, senão `void *`, salvo definição anterior da plataforma. No Linux a representação usual é `struct kmem_cache`.

```c
#define acpi_os_acquire_object(_cache) \
    kmem_cache_zalloc(_cache, irqs_disabled() ? GFP_ATOMIC : GFP_KERNEL)
```

## 7. Inicialização e flags GFP

`kmem_cache_zalloc` retorna memória zerada em caso de sucesso. `GFP_KERNEL` pode dormir e realizar reclaim direto; `GFP_ATOMIC` não pode dormir e pode acessar reservas. Interrupções habilitadas não garantem contexto que permite dormir. Ambas as alocações podem falhar.

## 8. Criação dos caches

`acpi_ut_create_caches()` em `utalloc.c` cria sequencialmente:

| Cache | Estrutura |
|---|---|
| Acpi-Namespace | struct acpi_namespace_node |
| Acpi-State | union acpi_generic_state |
| Acpi-Parse | struct acpi_parse_obj_common |
| Acpi-ParseExt | struct acpi_parse_obj_named |
| Acpi-Operand | union acpi_operand_object |

`ACPI_ASL_COMPILER` acrescenta caches de comentários, endereços de comentários e arquivos. `ACPI_DBG_TRACK_ALLOCATIONS` acrescenta listas de rastreamento. A função retorna imediatamente em falha; a limpeza pelos chamadores ainda precisa ser investigada.

## 9. Criação nativa Linux

Em `drivers/acpi/osl.c`, a implementação apresentada utiliza:

```c
*cache = kmem_cache_create(name, size, 0, 0, NULL);
if (*cache == NULL)
    return AE_ERROR;
return AE_OK;
```

Alinhamento padrão, nenhuma flag adicional solicitada, nenhum construtor. O parâmetro `depth` é ignorado no Linux. No cache local, limita objetos livres retidos, não objetos ativos. O endereço da variável global permite devolver o ponteiro do cache enquanto o retorno da função informa o status.

## 10. Contagem de referências: interfaces

`acpi_ut_add_reference()` valida o operando e chama `acpi_ut_update_object_reference(object, REF_INCREMENT)`. `acpi_ut_remove_reference()` ignora NULL e nós do namespace, valida o operando e chama a mesma função com `REF_DECREMENT`. Ambas descartam o status retornado.

## 11. Percurso de objetos compostos

`acpi_ut_update_object_reference()` em `utdelete.c` utiliza `next_object` e uma pilha explícita `state_list`, evitando recursão no percurso principal.

| Tipo | Dependências atualizadas |
|---|---|
| Integer, String, Buffer | Nenhuma |
| Package | Elementos não nulos; simples diretamente, complexos pela pilha |
| Device, Processor, Power, Thermal | Listas de notificações |
| BufferField | buffer_obj |
| BankField | bank_obj e region_obj |
| IndexField | index_obj e data_obj |
| LocalReference | reference.object para INDEX ou NAME |
| Region, RegionField | Nenhuma neste percurso |

O objeto principal pode ser atualizado antes de descendentes complexos pendentes. O destrutor de Package não decrementa novamente os elementos. A saída de erro libera estados pendentes, mas não restaura explicitamente contadores modificados.

## 12. Estados de atualização

`acpi_ut_create_update_state_and_push()` ignora objeto NULL com AE_OK; se a criação do estado falhar, retorna AE_NO_MEMORY; caso contrário, insere o estado na pilha.

`acpi_ut_create_generic_state()` obtém memória zerada de `acpi_gbl_state_cache` e marca `ACPI_DESC_TYPE_STATE`.

`union acpi_generic_state` contém common, control, update, scope, parse_scope, pkg, thread, results e notify. Os membros compartilham memória; o cache é dimensionado pela união inteira.

## 13. Cabeçalho comum e layout

```c
#define ACPI_STATE_COMMON \
    void *next; \
    u8 descriptor_type; \
    u8 flags; \
    u16 value; \
    u16 state

struct acpi_common_state { ACPI_STATE_COMMON; };
struct acpi_update_state {
    ACPI_STATE_COMMON;
    union acpi_operand_object *object;
};
```

Em x86-64 convencional, offsets estimados: next 0, descriptor_type 8, flags 9, value 10, state 12, object 16. Tamanhos estimados: common 16 bytes, update 24 bytes. Confirmar com `pahole -C acpi_update_state vmlinux` (requer informações de tipos adequadas).

## 14. Especialização e propriedade do estado

`acpi_ut_create_update_state()` chama o criador genérico, propaga NULL, altera o descritor para `ACPI_DESC_TYPE_STATE_UPDATE`, guarda `state->update.object = object` e `state->update.value = action`. Não adquire referência contabilizada ao operando. No percurso estudado, a ação original permanece constante e o campo value não é recuperado ao retirar o estado.

`acpi_ut_delete_generic_state()` devolve somente o estado ao cache Acpi-State, sem decrementar o operando.

## 15. Alteração efetiva do contador

`acpi_ut_update_ref_count()` protege leitura e escrita com `acpi_gbl_reference_count_lock`. O lock não protege automaticamente todo o grafo ou o tempo de vida do objeto.

- Incremento: soma 1, grava e libera o lock. Contador original zero gera aviso depois da alteração.
- Decremento: só subtrai se original não for zero. Libera o lock; zero original gera aviso e retorno. Novo contador zero chama `acpi_ut_delete_internal_obj()`.
- Ação desconhecida: libera lock e registra erro.
- `ACPI_MAX_REFERENCE_COUNT` é diagnóstico, não saturação. O contador u16 pode aritmeticamente voltar a zero após 65535 + 1; atingibilidade real não demonstrada.
- A destruição acontece fora do lock. O acesso diagnóstico posterior condicionado a contador acima do limite não é, por si só, um acesso após a destruição por decremento a zero.

## 16. Destruição especializada

`acpi_ut_delete_internal_obj()` libera recursos conforme o tipo:

| Tipo | Recurso |
|---|---|
| String / Buffer | Dados dinâmicos, exceto quando AOPOBJ_STATIC_POINTER |
| Package | Array de ponteiros, não os elementos novamente |
| Device | GPE e lista de handlers (fallthrough) |
| Processor / Thermal | Referências de handlers |
| Mutex / Event | Mutex / semáforo do SO; Global Lock tem tratamento especial |
| Method | Mutex do método |
| Region | Faixa de endereço, vínculo com handler, contexto quando aplicável, extra e buffer PCC |
| BufferField / BankField | Descritor secundário |
| Address handler | Mutex de contexto |

Salvar o próximo ponteiro antes de remover uma referência evita ler o objeto atual depois de sua possível destruição. Dados estáticos podem apontar para uma tabela AML e não devem ser liberados como alocação própria.

## 17. Liberação do descritor

`acpi_ut_delete_object_desc()` verifica `ACPI_DESC_TYPE_OPERAND` e chama `acpi_os_release_object(acpi_gbl_operand_cache, object)`. Não verifica o contador nem libera recursos específicos. Não substitui indiscriminadamente `acpi_ut_remove_reference()`.

Objetos LOCAL_EXTRA dos três tipos estudados são liberados diretamente pelo destrutor principal nos caminhos normais.

## 18. Associação ao namespace

`acpi_ns_attach_object()` em `nsobject.c` valida parâmetros, evita associação idêntica direta, resolve o operando de outro nó quando aplicável, desassocia o anterior, adiciona referência ao novo e instala a cadeia de descritores. `next_object` pode ligar descritor principal, LOCAL_EXTRA e LOCAL_DATA.

`acpi_ns_detach_object()` trata aliases separadamente, preserva dados privados do nó, libera AML dinâmico quando indicado, remove faixa de região, desassocia o operando, redefine tipo para ANY no caminho normal e remove uma referência. A preservação dos vínculos de dados em cadeias complexas depende das invariantes do código; não foi auditada exaustivamente.

`acpi_ns_get_attached_object()` devolve ponteiro sem adquirir referência; pode aceitar descritor NAMED e rejeita LOCAL_DATA. O chamador deve respeitar sincronização e tempo de vida.

## 19. Ciclo de vida consolidado

```mermaid
flowchart TD
 A[acpi_ut_create_caches] --> B[kmem_cache_create]
 B --> C[acpi_ut_create_internal_object_dbg]
 C --> D[acpi_ut_allocate_object_desc_dbg]
 D --> E[kmem_cache_zalloc]
 E --> F[Operando inicializado: refs 1]
 F --> G[acpi_ns_attach_object: refs 2]
 G --> H[Chamador remove referência: refs 1]
 H --> I[acpi_ns_get_attached_object: refs 1]
 I --> J[acpi_ns_detach_object: refs 0]
 J --> K[acpi_ut_delete_internal_obj]
 K --> L[acpi_ut_delete_object_desc]
 L --> M[acpi_os_release_object]
```

Modelo de operando simples, operações bem-sucedidas e nenhuma referência independente adicional.

## 20. Laboratório com acpiexec

```bash
sudo apt install acpica-tools
mkdir -p ~/acpica-lab/aula-001
cd ~/acpica-lab/aula-001
# Salvar lab001.asl neste diretório
# Compilar e executar:
iasl -tc lab001.asl
acpiexec lab001.aml
```

No console:

```text
namespace \_SB.TREP
dump \_SB.TREP.INT0
dump \_SB.TREP.PKG0
evaluate \_SB.TREP.GETI
dump \_SB.TREP.INT0
evaluate \_SB.TREP.GETP
evaluate \_SB.TREP.SETI 5678
evaluate \_SB.TREP.INT0
evaluate \_SB.TREP.ALS0
```

Esperado: GETI retorna 0x1234 inicialmente; GETP retorna Package com três elementos, incluindo Package aninhado; INT0 e ALS0 apresentam o mesmo valor após SETI. Comparar referências antes/depois e endereços quando exibidos. Store não implica necessariamente substituição do descritor. Consulte `help` para diferenças de versão. Resultados esperados não são logs observados.

## Ferramentas e comandos de investigação

```bash
git grep -n 'ACPI_USE_LOCAL_CACHE' -- drivers/acpi include/acpi
git grep -n 'acpi_os_acquire_object' -- drivers/acpi include/acpi
git grep -n 'acpi_ut_create_caches(' 
git grep -n 'acpi_ut_delete_caches('
git log -p -S 'kmemleak_not_leak(object)' -- drivers/acpi/acpica/utobject.c
nm drivers/acpi/acpica/utobject.o | grep -E 'cache|acquire'
objdump -dr drivers/acpi/acpica/utobject.o
pahole -C acpi_common_state vmlinux
sudo grep -i acpi /proc/slabinfo
ls -l /sys/kernel/slab/ | grep -i acpi
```

`active_objs * objsize` estima memória ativa, não inclui toda sobrecarga. Retenção de memória no cache não comprova vazamento. Nomes podem variar por fusão de caches. Para testes futuros de falha: QEMU isolado, FAILSLAB, FAULT_INJECTION, KASAN e DEBUG_KMEMLEAK conforme configuração. Não executar injeção de falhas em produção.

## Registro de investigações

| ID | Questão | Estado / próximo passo |
|---|---|---|
| 001 | Justificativa de kmemleak_not_leak | Consultar histórico e motivação |
| 002 | Liberação de LOCAL_EXTRA | Esclarecida nos caminhos normais |
| 003 | Objeto retirado do cache local antes de falha de release_mutex | Ausência de limpeza local observada; verificar atingibilidade, não presumir aplicabilidade ao Linux nativo |
| 004 | Suficiência de irqs_disabled para escolher GFP | Verificar contratos e contextos dos chamadores |
| 005 | Falha parcial na criação de caches | Verificar limpeza pelos chamadores e evitar double-free |
| 006 | Atualização parcial de referências em falha de alocação de estado | Cadeia de erro e ausência de rollback local confirmadas estaticamente; validar experimentalmente |
| 007 | Overflow do contador u16 | Aritmética confirmada; atingibilidade e impacto pendentes |
| 008 | Retorno antecipado na lista circular de regiões | Limpeza posterior omitida nesse caminho; investigar invariantes e intenção defensiva |

Observação adicional: retorno antecipado para descritor NAMED no percurso de referências merece revisão se houver estados pendentes. Nenhuma hipótese acima constitui confirmação experimental de vazamento ou use-after-free. Não há patch validado nesta aula.

## Avaliação final — revisão e gabarito

1. Nó do namespace: `struct acpi_namespace_node`.
2. Cache de operandos: Acpi-Operand.
3. Alocação zerada: `kmem_cache_zalloc()`.
4. Referência inicial: 1.
5. Percurso de dependências: `acpi_ut_update_object_reference()`.
6. Lock: `acpi_gbl_reference_count_lock`.
7. Associação que adquire referência: `acpi_ns_attach_object()`.
8. Consulta incrementa contador? Não.
9. Destrutor de recursos específicos: `acpi_ut_delete_internal_obj()`.
10. Devolução do descritor: `acpi_ut_delete_object_desc()`.
11. Flag de dados estáticos: `AOPOBJ_STATIC_POINTER`.
12. Hipótese estática comprova bug real? Não, é necessário validar condições e consequências.

Resultado: 9/12. Revisar especialmente questões 7, 10 e 11.

## Referências

- [ACPICA upstream](https://github.com/acpica/acpica)
- [Linux ACPI — árvore de código](https://elixir.bootlin.com/linux/v7.3.4/source/drivers/acpi)
- [Especificações ACPI](https://uefi.org/specifications)
- [Documentação Linux ACPI](https://docs.kernel.org/firmware-guide/acpi/index.html)
- [Fault injection](https://docs.kernel.org/fault-injection/fault-injection.html)
- [KMEMLEAK](https://docs.kernel.org/dev-tools/kmemleak.html)
- [Linux ACPI mailing list](https://lore.kernel.org/linux-acpi/)

Material consolidado a partir dos trechos de código fornecidos durante a aula; não houve compilação independente nem verificação integral da árvore upstream. Os diagramas são conceituais.
