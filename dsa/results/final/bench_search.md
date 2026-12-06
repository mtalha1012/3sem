# Gate search, A star against uniform cost and greedy

Compiler: MSVC 1951, time limit 30 seconds per run.

| Circuit | Method | Chips | Proven | Expanded | Generated | Largest frontier | Seconds |
|---|---|---|---|---|---|---|---|
| half_adder | astar | 2 | yes | 50 | 1147 | 549 | 0.001 |
| half_adder | ucs | 2 | yes | 329 | 8467 | 2660 | 0.003 |
| half_adder | greedy | 2 | no | 124 | 4937 | 589 | 0.001 |
| full_adder | astar | 2 | yes | 790 | 103390 | 15274 | 0.019 |
| full_adder | ucs | - | no | 148616 | 13315544 | 5851393 | 8.519 |
| full_adder | greedy | 3 | no | 1123328 | 373919876 | 87316 | 30.001 |
| half_subtractor | astar | 2 | yes | 54 | 1261 | 618 | 0.001 |
| half_subtractor | ucs | 2 | yes | 338 | 8767 | 2792 | 0.003 |
| half_subtractor | greedy | 2 | no | 201 | 8520 | 784 | 0.002 |
| comparator_2bit | astar | - | no | 67265 | 9387818 | 5932754 | 8.409 |
| comparator_2bit | ucs | - | no | 101075 | 11218849 | 5898958 | 7.894 |
| comparator_2bit | greedy | - | no | 851328 | 277462984 | 3991223 | 30.012 |
| decoder_2to4 | astar | 2 | yes | 185 | 8158 | 216 | 0.001 |
| decoder_2to4 | ucs | 2 | yes | 2408 | 77370 | 9771 | 0.021 |
| decoder_2to4 | greedy | 3 | no | 42 | 1817 | 211 | 0.000 |
| mux_2to1 | astar | 1 | yes | 139 | 5990 | 1409 | 0.002 |
| mux_2to1 | ucs | 1 | yes | 656 | 37314 | 27609 | 0.019 |
| mux_2to1 | greedy | 2 | no | 1348 | 185160 | 2953 | 0.018 |
| majority_3 | astar | 2 | yes | 663 | 36495 | 26438 | 0.019 |
| majority_3 | ucs | 2 | yes | 43876 | 3344711 | 1551617 | 2.191 |
| majority_3 | greedy | 2 | no | 34 | 2047 | 626 | 0.001 |
| parity_even_4 | astar | 1 | yes | 294 | 20875 | 17260 | 0.014 |
| parity_even_4 | ucs | 1 | yes | 1884 | 163163 | 132027 | 0.101 |
| parity_even_4 | greedy | - | no | 798592 | 357029922 | 1541983 | 30.001 |
| kmap_1 | astar | 1 | yes | 148 | 12795 | 956 | 0.002 |
| kmap_1 | ucs | 1 | yes | 5042 | 517844 | 406556 | 0.365 |
| kmap_1 | greedy | 1 | no | 148 | 12795 | 898 | 0.002 |
| kmap_2 | astar | - | no | 34292 | 8195330 | 5965853 | 7.343 |
| kmap_2 | ucs | - | no | 47545 | 7331418 | 5952464 | 5.793 |
| kmap_2 | greedy | 3 | no | 2654 | 1198456 | 74338 | 0.194 |
