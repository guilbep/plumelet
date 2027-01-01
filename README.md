# Benchmark of 2027-01-01

Build times. Written every week by
[benchmark.yml](../../blob/main/.github/workflows/benchmark.yml); do not edit.

## 2,000 pages with lists, tables and code, in two languages

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.1 | **48.6 ms** | **7.1 ms** | **7.4 ms** | 1× |
| Blades 0.6.0 | 119 ms | 251 ms | 293 ms | 2.5× |
| Zola 0.23.6 | 302 ms | 371 ms | 367 ms | 6.2× |
| vite-ssr-i18n-basic 4.3.0 | 760 ms | 580 ms | 675 ms | 16× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 724 ms | 149 ms | 256 ms | 15× |
| Hugo 0.172.1 | 1.2 s | 1.2 s | 1.5 s | 25× |
| Eleventy 3.2.0 | 1.6 s | 1.7 s | 1.7 s | 34× |
| Astro 7.5.3 | 3.5 s | 3.2 s | 3.3 s | 72× |
| VitePress 1.6.4 | 22.0 s | 22.1 s | 21.2 s | 450× |
| Zensical 0.1.8 | 48.7 s | 7.8 s | 7.0 s | 1,000× |

## 4,000 pages of plain text, from Zach Leatherman's benchmark

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.1 | **67.9 ms** | **11.9 ms** | **11.8 ms** | 1× |
| Blades 0.6.0 | 149 ms | 434 ms | 517 ms | 2.2× |
| Zola 0.23.6 | 310 ms | 409 ms | 565 ms | 4.6× |
| vite-ssr-i18n-basic 4.3.0 | 642 ms | 830 ms | 904 ms | 9.5× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 640 ms | 243 ms | 318 ms | 9.4× |
| Hugo 0.172.1 | 573 ms | 717 ms | 781 ms | 8.4× |
| Eleventy 3.2.0 | 1.5 s | 1.8 s | 2.0 s | 22× |

2 × AMD EPYC 9V45 96-Core Processor, Node v24.24.0. Machines differ from one week to the next: compare the tools with each
other, not with last week. All results are in [history.jsonl](./history.jsonl).
