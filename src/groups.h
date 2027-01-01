// groups.h: the subgraphs of a flowchart. Included by diagram.h.
//
// A group is a box around its nodes. In each layer that it reaches, its nodes are next
// to each other, and groups that are next to each other are so in the same order in
// all layers. So each has a left and a right side with nothing else in between. Those
// sides are then placed as the nodes are: what has to be apart is a list of rules.
#pragma once

enum { PAD = 12 * PX, FILL = BEND + 1 }; // FILL: for a group, in a layer where it has nothing

static int is_in(Diagram *d, int group, int outer) { // or is it
  while (group >= 0 && group != outer) group = d->groups[group].parent;
  return group == outer;
}
static int title_height(Group *g) { return g->title.text_width ? g->title.line_count * LINE + 2 * PX : 0; }
static int title_width(Group *g) { return g->title.text_width ? g->title.text_width + 2 * PAD : 2 * PAD; }
static int is_upright(Diagram *d) { return d->direction == 'D' || d->direction == 'U'; }
static int pad_across(Diagram *d, Group *g, int is_end) { return PAD + (is_end || is_upright(d) ? 0 : title_height(g)); }
static int pad_along(Diagram *d, Group *g, int is_end) {
  return PAD + (is_upright(d) && is_end == (d->direction == 'U') ? title_height(g) : 0);
}

// ---- Links that start or end at a group

static int turn_group_circles(Diagram *d, int (*rules)[3], int count, int at, char *state) { // 0: that cannot be
  state[at] = 1;
  for (int i = 0; i < count; i++) {
    if (rules[i][0] != at) continue;
    int to = rules[i][1], link = rules[i][2];
    if (link >= 0 && d->links[link].turned) continue;
    if (state[to] == 1) {
      if (link < 0) return 0;
      d->links[link].turned = 1;
    } else if (!state[to] && !turn_group_circles(d, rules, count, to, state)) {
      return 0;
    }
  }
  state[at] = 2;
  return 1;
}

// As find_layers(). Each group has a start before all in it, and an end after that:
// two more places in the list, after the nodes.
static int find_group_layers(Diagram *d) {
  int n = d->node_count, places = n + 2 * d->group_count, count = 0, most = 0;
  int (*rules)[3] = scrap(d, (d->link_count + 2 * (n + d->group_count)) * sizeof(*rules)), *layer = scrap(d, places * sizeof(int));
  char *state = scrap(d, places);
#define START(g) (n + 2 * (g))
#define END(g) (n + 2 * (g) + 1)
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    if (link->steps > 8) link->steps = 8;
    if (link->text.n) link->steps *= 2;
    most += link->steps;
    rules[count][0] = link->from_group >= 0 ? END(link->from_group) : link->from;
    rules[count][1] = link->to_group >= 0 ? START(link->to_group) : link->to, rules[count++][2] = i;
  }
  for (int i = 0; i < n + d->group_count; i++) {
    int outer = i < n ? d->nodes[i].group : d->groups[i - n].parent;
    if (outer < 0) continue;
    rules[count][0] = START(outer), rules[count][1] = i < n ? i : START(i - n), rules[count++][2] = -1;
    rules[count][0] = i < n ? i : END(i - n), rules[count][1] = END(outer), rules[count++][2] = -1;
  }
  for (int g = 0; g < d->group_count; g++) if (!state[START(g)] && !turn_group_circles(d, rules, count, START(g), state)) return 0;
  for (int i = 0; i < places; i++) if (!state[i] && !turn_group_circles(d, rules, count, i, state)) return 0;
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    if (!link->turned) continue;
    int from = link->from, group = link->from_group;
    link->from = link->to, link->to = from, link->from_group = link->to_group, link->to_group = group;
    rules[i][0] = link->from_group >= 0 ? END(link->from_group) : link->from;
    rules[i][1] = link->to_group >= 0 ? START(link->to_group) : link->to;
  }
  for (int moved = 1; moved;) {
    moved = 0;
    for (int i = 0; i < count; i++) {
      int least = layer[rules[i][0]] + (rules[i][2] < 0 ? 0 : d->links[rules[i][2]].steps);
      if (layer[rules[i][1]] >= least) continue;
      if (least > most) return 0; // a circle that is left
      layer[rules[i][1]] = least, moved = 1;
    }
  }
#undef START
#undef END
  for (int i = 0; i < n; i++) {
    d->nodes[i].layer = layer[i];
    if (layer[i] >= d->layers) d->layers = layer[i] + 1;
  }
  // Such a link goes from a node in the last layer of its group, and from there only what is outside of it shows
  for (int i = 0; i < d->link_count; i++) {
    Link *link = &d->links[i];
    for (int k = 0; k < n; k++) {
      int layer = d->nodes[k].layer;
      if (link->from_group >= 0 && is_in(d, d->nodes[k].group, link->from_group) && (link->from < 0 || layer > d->nodes[link->from].layer)) link->from = k;
      if (link->to_group >= 0 && is_in(d, d->nodes[k].group, link->to_group) && (link->to < 0 || layer < d->nodes[link->to].layer)) link->to = k;
    }
  }
  return 1;
}

static void find_spans(Diagram *d) { // the layers of each group
  for (int g = 0; g < d->group_count; g++) d->groups[g].first = INT_MAX, d->groups[g].last = -1;
  for (int n = 0; n < d->node_count; n++) {
    int layer = d->nodes[n].layer;
    for (int g = d->nodes[n].group; g >= 0; g = d->groups[g].parent) {
      if (layer < d->groups[g].first) d->groups[g].first = layer;
      if (layer > d->groups[g].last) d->groups[g].last = layer;
    }
  }
}
// Which group a link is in on its way: that of its start for as long as it lasts, then that of its end
static int group_of_bend(Diagram *d, Link *link, int layer) {
  int g = d->nodes[link->from].group;
  while (g >= 0 && d->groups[g].last < layer) g = d->groups[g].parent;
  if (g >= 0 && !is_in(d, d->nodes[link->to].group, g)) return g;
  g = d->nodes[link->to].group;
  while (g >= 0 && d->groups[g].first > layer) g = d->groups[g].parent;
  return g;
}

// ---- The order in each layer

typedef struct { int64_t key; int node, group; } Entry; // one of both, the other is -1

// What is in `group`, in this layer, by its keys; but groups by their rank. Returns how many.
static int arrange(Diagram *d, const int *row, int size, int group, const int64_t *key, int *out) {
  Entry *list = malloc((size + 1) * sizeof(Entry));
  int count = 0, written = 0;
  if (!list) fail("out of memory");
  for (int i = 0; i < size; i++) {
    int g = d->nodes[row[i]].group;
    if (g == group) { list[count++] = (Entry){key[row[i]], row[i], -1}; continue; }
    while (g >= 0 && d->groups[g].parent != group) g = d->groups[g].parent;
    if (g < 0) continue;
    int k = 0;
    while (k < count && list[k].group != g) k++;
    if (k < count) continue;
    int64_t sum = 0;
    int in = 0;
    for (int j = i; j < size; j++) if (is_in(d, d->nodes[row[j]].group, g)) sum += key[row[j]], in++;
    list[count++] = (Entry){sum / in, -1, g};
  }
  for (int i = 1; i < count; i++) {
    Entry one = list[i];
    int k = i;
    for (; k && list[k - 1].key > one.key; k--) list[k] = list[k - 1];
    list[k] = one;
  }
  for (int i = 0; i < count; i++) {
    for (int k = i + 1; k < count && list[i].group >= 0; k++) {
      if (list[k].group < 0 || d->groups[list[k].group].rank > d->groups[list[i].group].rank) continue;
      Entry swap = list[i];
      list[i] = list[k], list[k] = swap;
    }
  }
  for (int i = 0; i < count; i++) {
    if (list[i].node >= 0) out[written++] = list[i].node;
    else written += arrange(d, row, size, list[i].group, key, out + written);
  }
  free(list);
  return written;
}

// Links that cross, and those that go through a group they have nothing to do with
static int64_t group_crossings(Diagram *d, Rows *r) {
  int64_t count = crossings(d, r);
  for (int g = 0; g < d->group_count; g++) {
    Group *group = &d->groups[g];
    for (int l = group->first; l < group->last; l++) {
      int at[2] = {0};
      for (int k = 0; k < 2; k++) while (!is_in(d, d->nodes[r->rows[l + k][at[k]]].group, g)) at[k]++;
      for (int i = 0; i < r->sizes[l]; i++) {
        int n = r->rows[l][i];
        if (is_in(d, d->nodes[n].group, g)) continue;
        for (int x = r->first_down[n]; x < r->first_down[n + 1]; x++) {
          Box *to = &d->nodes[r->pieces[r->downs[x]].b];
          if (!is_in(d, to->group, g) && (to->order < at[1]) != (i < at[0])) count += 3;
        }
      }
    }
  }
  return count;
}

static int64_t order_groups(Diagram *d, Rows *r, int rounds, int *best, int64_t least) { // with these ranks
  int64_t *key = malloc((d->node_count + 1) * sizeof(int64_t)), found = INT64_MAX;
  int *row = malloc((d->node_count + 1) * sizeof(int));
  if (!key || !row) fail("out of memory");
  for (int round = 0; round < rounds && found; round++) {
    for (int i = round ? 1 : 0; i < d->layers; i++) {
      int is_down = round & 1, l = is_down || !round ? i : d->layers - 1 - i, size = r->sizes[l];
      int *first = is_down ? r->first_up : r->first_down, *list = is_down ? r->ups : r->downs;
      for (int k = 0; k < size; k++) {
        int n = r->rows[l][k], links = first[n + 1] - first[n];
        int64_t sum = 0;
        for (int j = first[n]; j < first[n + 1]; j++) sum += d->nodes[is_down ? r->pieces[list[j]].a : r->pieces[list[j]].b].order;
        key[n] = links && round ? sum * 1024 / links : k * 1024;
      }
      arrange(d, r->rows[l], size, -1, key, row);
      for (int k = 0; k < size; k++) r->rows[l][k] = row[k], d->nodes[row[k]].order = k;
    }
    for (int again = 0, moved = 1; moved && again < 4; again++) {
      moved = 0;
      for (int l = 0; l < d->layers; l++) {
        int *at = r->rows[l];
        for (int k = 1; k < r->sizes[l]; k++) {
          int a = at[k - 1], b = at[k];
          if (d->nodes[a].group != d->nodes[b].group || !better_swapped(d, r, a, b)) continue;
          at[k - 1] = b, at[k] = a, moved = 1;
          d->nodes[a].order = k, d->nodes[b].order = k - 1;
        }
      }
    }
    int64_t crossed = group_crossings(d, r);
    if (crossed >= found) continue;
    found = crossed;
    for (int n = 0; found < least && n < d->node_count; n++) best[n] = d->nodes[n].order;
  }
  free(key), free(row);
  return found;
}

static void find_group_order(Diagram *d, Rows *r) {
  int *best = scrap(d, d->node_count * sizeof(int)), count = d->group_count;
  // By where their nodes are, when nothing keeps them together
  int64_t *middle = scrap(d, count * sizeof(int64_t)), *in = scrap(d, count * sizeof(int64_t));
  for (int n = 0; n < d->node_count; n++) {
    Box *node = &d->nodes[n];
    for (int g = node->group; g >= 0; g = d->groups[g].parent) middle[g] += (2 * node->order + 1) * 4096 / r->sizes[node->layer], in[g]++;
  }
  for (int g = 0; g < count; g++) {
    for (int k = 0; k < count; k++) {
      int64_t a = middle[k] * in[g], b = middle[g] * in[k];
      d->groups[g].rank += a < b || (a == b && k < g);
    }
  }
  int64_t least = order_groups(d, r, 24, best, INT64_MAX);
  // And what it gets when two of them change places
  int tries = d->node_count > 600 ? 0 : 60;
  for (int again = 1; again && least;) {
    again = 0;
    for (int g = 0; g < count; g++) {
      for (int k = 0; k < count && tries > 0 && least; k++) {
        Group *a = &d->groups[g], *b = &d->groups[k];
        if (k <= g || a->parent != b->parent || a->last < b->first || b->last < a->first) continue;
        int rank = a->rank;
        a->rank = b->rank, b->rank = rank, tries--;
        int64_t found = order_groups(d, r, 8, best, least);
        if (found < least) { least = found, again = 1; continue; }
        b->rank = a->rank, a->rank = rank;
      }
    }
  }
  for (int n = 0; n < d->node_count; n++) d->nodes[n].order = best[n], r->rows[d->nodes[n].layer][best[n]] = n;
}

// ---- Where all goes, across

typedef struct { int from, to, least; } Rule; // how far `to` is after `from`, at least
typedef struct { Rule *list; int count, places; int *order; } Rules; // by `from` in an order where each comes after all before it

// Places: the nodes, then the sides of each group
static int make_rules(Diagram *d, Rows *r, Rules *rules) {
  int n = d->node_count, places = n + 2 * d->group_count, room = d->group_count;
  for (int l = 0; l < d->layers; l++) room += r->sizes[l] + 2 * d->group_count + 2;
  Rule *list = scrap(d, room * sizeof(Rule)), *sorted = scrap(d, room * sizeof(Rule));
  int count = 0, *before = scrap(d, (places + 1) * sizeof(int)), *first = scrap(d, (places + 2) * sizeof(int));
#define LEFT(g) (n + 2 * (g))
#define RIGHT(g) (n + 2 * (g) + 1)
  for (int l = 0; l < d->layers; l++) {
    int last = -1, far = 0, open = -1; // the last place, and how far from it the next can be
    for (int k = 0; k <= r->sizes[l]; k++) {
      int next = k < r->sizes[l] ? r->rows[l][k] : -1, group = next >= 0 ? d->nodes[next].group : -1, inner[40], depth = 0;
      for (; open >= 0 && !is_in(d, group, open); open = d->groups[open].parent) {
        list[count++] = (Rule){last, RIGHT(open), (last < n ? far : 0) + pad_across(d, &d->groups[open], 1)};
        last = RIGHT(open), far = 0;
      }
      if (next < 0) break;
      for (int g = group; g != open; g = d->groups[g].parent) inner[depth++] = g;
      while (depth--) {
        open = inner[depth];
        int is_first = last >= n && d->groups[open].parent >= 0 && last == LEFT(d->groups[open].parent);
        if (last >= 0) list[count++] = (Rule){last, LEFT(open), far + (is_first ? pad_across(d, &d->groups[d->groups[open].parent], 0) : 24 * PX)};
        last = LEFT(open), far = 0;
      }
      Box *node = &d->nodes[next];
      if (last >= 0) {
        int least = last < n ? apart(&d->nodes[last], node) : node->across / 2 + (open >= 0 && last == LEFT(open) ? pad_across(d, &d->groups[open], 0) : 24 * PX);
        list[count++] = (Rule){last, next, least};
      }
      last = next, far = node->across / 2;
    }
  }
  for (int g = 0; g < d->group_count; g++) {
    Group *group = &d->groups[g];
    list[count++] = (Rule){LEFT(g), RIGHT(g), is_upright(d) ? title_width(group) : title_height(group) + 2 * PAD};
  }
  // In order
  for (int i = 0; i < count; i++) first[list[i].from + 2]++, before[list[i].to]++;
  for (int i = 2; i < places + 2; i++) first[i] += first[i - 1];
  for (int i = 0; i < count; i++) sorted[first[list[i].from + 1]++] = list[i];
  int *order = scrap(d, places * sizeof(int)), done = 0;
  for (int i = 0; i < places; i++) if (!before[i]) order[done++] = i;
  count = 0;
  for (int i = 0; i < done; i++) {
    for (int k = first[order[i]]; k < first[order[i] + 1]; k++) {
      list[count++] = sorted[k];
      if (!--before[sorted[k].to]) order[done++] = sorted[k].to;
    }
  }
  *rules = (Rules){list, count, places, order};
  return done == places;
}

typedef struct { int from, to, place; } Extent;
static int by_start(const void *a, const void *b) {
  const Extent *x = a, *y = b;
  return x->from != y->from ? (x->from > y->from) - (x->from < y->from) : x->place - y->place;
}
// Two groups may push each other for ever, and walk away from all others. What is
// empty from the first layer to the last gets no wider than some rule needs.
static void close_gaps(Diagram *d, Rules *rules, int *at, Extent *extents) {
  int n = d->node_count, widest = 40 * PX;
#define HALF(i) ((i) < n ? d->nodes[i].across / 2 : 0)
  for (int i = 0; i < rules->count; i++) {
    Rule *rule = &rules->list[i];
    int gap = rule->least - HALF(rule->from) - HALF(rule->to);
    if (rule->from >= n && rule->to == rule->from + 1) { if (!((rule->from - n) & 1)) continue; } // for a title
    if (gap > widest) widest = gap;
  }
  for (int i = 0; i < rules->places; i++) extents[i] = (Extent){at[i] - HALF(i), at[i] + HALF(i), i};
#undef HALF
  for (int g = 0; g < d->group_count; g++) { // as wide as its title
    Group *group = &d->groups[g];
    extents[LEFT(g)].to += is_upright(d) ? title_width(group) : title_height(group) + 2 * PAD;
  }
  qsort(extents, rules->places, sizeof(*extents), by_start);
  int end = extents[0].to, less = 0;
  for (int i = 0; i < rules->places; i++) {
    if (extents[i].from - end > widest) less += extents[i].from - end - widest;
    if (extents[i].to > end) end = extents[i].to;
    at[extents[i].place] -= less;
  }
}

// Each where it wants to be, or after what comes before it; and the same from the other
// end. In the middle of both, the rules hold as well.
static void find_group_places(Diagram *d, Rows *r, Rules *rules) {
  int n = d->node_count, *at = scrap(d, rules->places * sizeof(int)), *low = scrap(d, rules->places * sizeof(int)), *high = scrap(d, rules->places * sizeof(int));
  Extent *extents = scrap(d, rules->places * sizeof(Extent));
  for (int round = 0; round < 240; round++) {
    for (int i = 0; i < n && round; i++) {
      Box *node = &d->nodes[i];
      int64_t sum = 0, weight = 0;
      for (int up = 0; up < 2; up++) {
        if (round < 120 && up == (round & 1)) continue;
        int *first = up ? r->first_up : r->first_down, *list = up ? r->ups : r->downs;
        for (int j = first[i]; j < first[i + 1]; j++) {
          Piece *piece = &r->pieces[list[j]];
          Link *link = &d->links[piece->link];
          Box *other = &d->nodes[up ? piece->a : piece->b];
          int heavy = (node->kind != NODE) + (other->kind != NODE), w = heavy == 2 ? 8 : heavy ? 2 : 3;
          int mine = node->kind != NODE ? 0 : up ? link->off_to : link->off_from;
          int its = other->kind != NODE ? 0 : up ? link->off_from : link->off_to;
          sum += (int64_t)w * (at[up ? piece->a : piece->b] + its - mine), weight += w;
        }
      }
      // It stays a little where it is: without that, two that want each other's place never rest
      low[i] = high[i] = weight ? (int)((sum + at[i]) / (weight + 1)) : at[i];
    }
    for (int g = 0; g < d->group_count; g++) low[LEFT(g)] = INT_MAX / 2, low[RIGHT(g)] = INT_MIN / 2;
    for (int i = 0; i < n; i++) {
      Box *node = &d->nodes[i];
      int from = low[i] - node->across / 2, to = low[i] + node->across / 2;
      for (int g = node->group; g >= 0; g = d->groups[g].parent) {
        from -= pad_across(d, &d->groups[g], 0), to += pad_across(d, &d->groups[g], 1);
        if (from < low[LEFT(g)]) low[LEFT(g)] = from;
        if (to > low[RIGHT(g)]) low[RIGHT(g)] = to;
      }
    }
    for (int i = n; i < rules->places; i++) high[i] = low[i];
    for (int i = 0; i < rules->count; i++) {
      Rule *rule = &rules->list[i];
      if (low[rule->from] + rule->least > low[rule->to]) low[rule->to] = low[rule->from] + rule->least;
    }
    for (int i = rules->count; i--;) {
      Rule *rule = &rules->list[i];
      if (high[rule->to] - rule->least < high[rule->from]) high[rule->from] = high[rule->to] - rule->least;
    }
    for (int i = 0; i < rules->places; i++) at[i] = low[i] + (high[i] - low[i]) / 2;
    // Of two halves that are rounded, one may be less: once more, by a unit or so
    for (int i = 0; i < rules->count; i++) {
      Rule *rule = &rules->list[i];
      if (at[rule->from] + rule->least > at[rule->to]) at[rule->to] = at[rule->from] + rule->least;
    }
    if (round % 16 == 15) close_gaps(d, rules, at, extents);
  }
  // A link that is almost straight gets straight, where there is room
  for (int l = 1; l < d->layers; l++) {
    for (int k = 0; k < r->sizes[l]; k++) {
      int i = r->rows[l][k];
      Box *node = &d->nodes[i];
      if (r->first_up[i + 1] - r->first_up[i] != 1) continue;
      Piece *piece = &r->pieces[r->ups[r->first_up[i]]];
      if (node->kind == NODE && r->first_down[piece->a + 1] - r->first_down[piece->a] != 1) continue;
      int to = at[piece->a] + (d->nodes[piece->a].kind == NODE ? d->links[piece->link].off_from : 0), fits = abs(to - at[i]) <= 24 * PX;
      for (int j = 0; j < rules->count && fits; j++) {
        Rule *rule = &rules->list[j];
        if (rule->to == i && at[rule->from] + rule->least > to) fits = 0;
        if (rule->from == i && to + rule->least > at[rule->to]) fits = 0;
      }
      if (fits) at[i] = to;
    }
  }
  // And groups get as narrow as what is in them, the inner ones first
  for (int g = d->group_count; g--;) {
    Group *group = &d->groups[g];
    int from = INT_MAX, to = INT_MIN, least = is_upright(d) ? title_width(group) : title_height(group) + 2 * PAD;
    for (int i = 0; i < n; i++) {
      if (d->nodes[i].group != g) continue;
      if (at[i] - d->nodes[i].across / 2 < from) from = at[i] - d->nodes[i].across / 2;
      if (at[i] + d->nodes[i].across / 2 > to) to = at[i] + d->nodes[i].across / 2;
    }
    for (int k = g + 1; k < d->group_count; k++) {
      if (d->groups[k].parent != g) continue;
      if (d->groups[k].left < from) from = d->groups[k].left;
      if (d->groups[k].right > to) to = d->groups[k].right;
    }
    from -= pad_across(d, group, 0), to += pad_across(d, group, 1);
    int more = least - (to - from); // for its title
    if (more > 0) {
      int before = from - at[LEFT(g)], after = at[RIGHT(g)] - to, take = more / 2;
      if (take > before) take = before;
      if (more - take > after) take = more - after;
      from -= take, to += more - take;
    }
    group->left = from, group->right = to;
  }
  for (int i = 0; i < n; i++) d->nodes[i].at = at[i];
#undef LEFT
#undef RIGHT
}

// ---- And along: how far its sides are from its first and its last layer

static void find_edges(Diagram *d, int *starts, int *ends) { // also the most of each layer
  for (int g = d->group_count; g--;) {
    Group *group = &d->groups[g];
    for (int is_end = 0; is_end < 2; is_end++) {
      int *mine = is_end ? &group->after : &group->before, *most = is_end ? &ends[group->last] : &starts[group->first];
      for (int k = g + 1; k < d->group_count; k++) {
        Group *inner = &d->groups[k];
        if (inner->parent != g || (is_end ? inner->last != group->last : inner->first != group->first)) continue;
        int its = is_end ? inner->after : inner->before;
        if (its > *mine) *mine = its;
      }
      *mine += pad_along(d, group, is_end);
      if (*mine > *most) *most = *mine;
    }
  }
}
