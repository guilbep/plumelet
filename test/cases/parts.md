```html
<!doctype html>
<!-- a <b> -->
<a href="x" title='it is 12'>It's "text" if 12 &amp; for</a>
<script type="module">
  const a = "</b>"; // no
  if (a < 12) go();
</script>
<style>
  a { color: red; /* c */ }
</style>
<br/><p>return</p>
```

```vue
<script setup lang="ts">
import { ref } from "vue";
const n = ref(0);
</script>

<template>
  <my-button v-if="n > 1" :to="{ a: 1 }" @click="n++">{{ n ? "{yes}" : null }} for {n}</my-button>
</template>

<style scoped>
.a { margin: 0 }
</style>
```

```svelte
<script>
  let { items = [] } = $props();
</script>

{#each items as item (item.id)}
  <li class:on={item.on} onclick={() => { go("}"); }}>{item.name} if</li>
{:else}
  <p>none</p>
{/each}
```

```astro
---
const title = "Hi";
---
<h1>{title}</h1>
```

```html
<script>never closed if
```
