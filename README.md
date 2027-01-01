# Benchmark of 2027-01-01

Build times. Written every week by
[benchmark.yml](../../blob/main/.github/workflows/benchmark.yml); do not edit.

## 2,000 pages with lists, tables and code, in two languages

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.2 | **48.4 ms** | **5.6 ms** | **6.0 ms** | 1× |
| Blades 0.6.0 | 121 ms | 223 ms | 238 ms | 2.5× |
| Zola 0.23.6 | 301 ms | 378 ms | 378 ms | 6.2× |
| vite-ssr-i18n-basic 4.3.0 | 758 ms | 595 ms | 696 ms | 16× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 716 ms | 157 ms | 270 ms | 15× |
| Hugo 0.172.1 | 1.3 s | 1.3 s | 1.4 s | 26× |
| Eleventy 3.2.0 | 1.6 s | 1.7 s | 1.8 s | 33× |
| Astro 7.5.3 | 3.6 s | 3.3 s | 3.5 s | 75× |
| VitePress 1.6.4 | 22.1 s | 22.2 s | 22.0 s | 460× |
| Zensical 0.1.8 | 50.1 s | 7.8 s | 7.9 s | 1,000× |

## 4,000 pages of plain text, from Zach Leatherman's benchmark

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.2 | **75.9 ms** | **13.5 ms** | **12.2 ms** | 1× |
| Blades 0.6.0 | 161 ms | 441 ms | 544 ms | 2.1× |
| Zola 0.23.6 | 500 ms | 463 ms | 452 ms | 6.6× |
| vite-ssr-i18n-basic 4.3.0 | 694 ms | 889 ms | 949 ms | 9.1× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 665 ms | 264 ms | 343 ms | 8.8× |
| Hugo 0.172.1 | 613 ms | 669 ms | 828 ms | 8.1× |
| Eleventy 3.2.0 | 1.7 s | 1.8 s | 2.1 s | 22× |

2 × AMD EPYC 9V45 96-Core Processor, Node v24.24.0. Machines differ from one week to the next: compare the tools with each
other, not with last week. All results are in [history.jsonl](./history.jsonl).
