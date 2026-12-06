# Data structure timings

Compiler: MSVC 1951, median of 5 runs.

## Hash map, nanoseconds per operation

| n | insert | find |
|---|---|---|
| 1000 | 34.6 | 3.3 |
| 10000 | 30.2 | 4.5 |
| 100000 | 41.4 | 6.0 |
| 1000000 | 65.0 | 26.0 |

## Frontier, push n items then pop them all, milliseconds

| n | MinHeap | sorted Vec |
|---|---|---|
| 1000 | 0.05 | 0.07 |
| 10000 | 0.61 | 5.67 |
| 30000 | 2.02 | 50.73 |
| 100000 | 7.52 | - |

## Union find, n unions and n finds, milliseconds

| n | path compression and union by size | plain |
|---|---|---|
| 1000 | 0.02 | 0.08 |
| 10000 | 0.25 | 6.71 |
| 100000 | 2.75 | 1149.61 |

## A star visited set, seconds

| circuit | nodes expanded | HashMap | linear list | slowdown |
|---|---|---|---|---|
| half_adder | 50 | 0.0010 | 0.0010 | 1.1x |
| majority_3 | 663 | 0.0206 | 0.7202 | 34.9x |
| full_adder | 790 | 0.0197 | 0.2422 | 12.3x |
