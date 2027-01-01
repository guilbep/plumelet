# Benchmark of 2027-01-01

Build times. Written every week by
[benchmark.yml](../../blob/main/.github/workflows/benchmark.yml); do not edit.

## 2,000 pages with lists, tables and code, in two languages

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.2 | **55.7 ms** | **7.1 ms** | **7.0 ms** | 1× |
| Blades 0.6.0 | 149 ms | 220 ms | 259 ms | 2.7× |
| Zola 0.23.6 | 356 ms | 435 ms | 431 ms | 6.4× |
| vite-ssr-i18n-basic 4.3.0 | 917 ms | 696 ms | 864 ms | 16× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 878 ms | 182 ms | 300 ms | 16× |
| Hugo 0.172.1 | 1.6 s | 1.5 s | 2.2 s | 28× |
| Eleventy 3.2.0 | 2.0 s | 2.1 s | 2.2 s | 35× |
| Astro 7.5.3 | 4.3 s | 3.9 s | 4.1 s | 77× |
| VitePress 1.6.4 | 26.2 s | 26.4 s | 26.6 s | 470× |
| Zensical 0.1.8 | 62.0 s | 8.0 s | 8.5 s | 1,100× |

## 4,000 pages of plain text, from Zach Leatherman's benchmark

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.2 | **86.6 ms** | **14.5 ms** | **13.6 ms** | 1× |
| Blades 0.6.0 | 186 ms | 493 ms | 665 ms | 2.1× |
| Zola 0.23.6 | 343 ms | 505 ms | 488 ms | 4× |
| vite-ssr-i18n-basic 4.3.0 | 800 ms | 931 ms | 1.1 s | 9.2× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 802 ms | 320 ms | 409 ms | 9.3× |
| Hugo 0.172.1 | 789 ms | 779 ms | 1.1 s | 9.1× |
| Eleventy 3.2.0 | 2.0 s | 3.4 s | 2.6 s | 23× |

2 × AMD EPYC 9V74 80-Core Processor, Node v24.24.0. Machines differ from one week to the next: compare the tools with each
other, not with last week. All results are in [history.jsonl](./history.jsonl).
