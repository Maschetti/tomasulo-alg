# Simulador do Algoritmo de Tomasulo

**Autor: Mateus Viana Maschietto**

Simulador em C++ do algoritmo de Tomasulo (execução superescalar fora de ordem),
baseado no Hennessy & Patterson.

## Compilar e executar

```bash
g++ -O2 -std=c++17 -o tomasulo tomasulo.cpp
./tomasulo entrada.txt          # roda imprimindo todos os ciclos
./tomasulo entrada.txt --step   # passo a passo (Enter avanca, q encerra as pausas)
```

## Arquivo de entrada

- Linhas com `=` definem valores iniciais: `R2 = 100`, `F4 = 3.5`, `MEM[34] = 7.0`.
- As demais são instruções:

```
LD   dest offset base     F<dest> = MEM[offset + base]
SD   dado offset base     MEM[offset + base] = F<dado>
ADDD dest src1 src2       dest = src1 + src2
SUBD dest src1 src2       dest = src1 - src2
MULD dest src1 src2       dest = src1 * src2
DIVD dest src1 src2       dest = src1 / src2
```

Para testar comportamentos diferentes, basta editar `entrada.txt` (não precisa recompilar).

## O que está implementado

- Estações de reserva (Add/Sub e Mul/Div) e buffers de Load/Store
- Status dos registradores (`Qi`) com renomeação (elimina WAR e WAW)
- Common Data Bus com 1 escrita por ciclo
- Latências configuráveis no topo do `tomasulo.cpp` (LD=2, ADD=2, MUL=10, DIV=40)
- As 3 etapas: Issue, Execute e Write Result

## Saída

A cada ciclo são impressas a tabela de timing das instruções, as estações de reserva
(`Busy, Op, Vj, Vk, Qj, Qk`), os buffers de load/store e o status `Qi` dos
registradores. No final, mostra os valores finais dos registradores e da memória.
