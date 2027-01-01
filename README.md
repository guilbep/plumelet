# Benchmark of 2027-01-01

Build time of 2000 pages. Written every week by
[benchmark.yml](../../blob/main/.github/workflows/benchmark.yml); do not edit.

| | First build | Nothing changed | One page edited | First build, next to ours |
|---|--:|--:|--:|--:|
| **Plumelet** 0.1.0 | **28.7 ms** | **4.4 ms** | **4.3 ms** | 1× |
| vite-ssr-i18n-basic 4.3.0 | 784 ms | 573 ms | 610 ms | 27× |
| vite-ssr-i18n-basic, its fastest 4.3.0 | 710 ms | 146 ms | 268 ms | 25× |
| Hugo 0.172.1 | 1.3 s | 1.3 s | 1.3 s | 44× |
| Eleventy 3.2.0 | 1.6 s | 1.5 s | 1.6 s | 54× |
| Astro 7.5.3 | 3.8 s | 3.3 s | 3.3 s | 130× |
| VitePress 1.6.4 | 26.5 s | 25.6 s | 25.5 s | 920× |
| Zensical 0.1.8 | 55.9 s | 6.0 s | 6.0 s | 1,900× |

2 × Intel(R) Xeon(R) 6975P-C, Node v24.24.0. Machines differ from one week to the next: compare the tools with each
other, not with last week. All results are in [history.jsonl](./history.jsonl).
