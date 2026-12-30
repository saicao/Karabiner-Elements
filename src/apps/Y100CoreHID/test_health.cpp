#include "report_health.hpp"
#include <cassert>
#include <cstdio>
int main() {
  using namespace y100;
  auto t = clock::time_point{};
  health h;
  counts start{2, 2, 0, 0, 0};
  assert(h.observe(t, start) == decision::verifying);
  assert(h.needs_probe());
  h.mark_sent(t, start);
  assert(h.observe(t + 20ms, {2, 2, 0, 0, 1}) == decision::verifying);
  assert(!h.needs_probe());
  assert(h.observe(t + 375ms, {2, 2, 0, 0, 1}) == decision::healthy);
  assert(h.observe(t + 400ms, {3, 2, 0, 0, 1}) == decision::healthy);
  assert(h.observe(t + 420ms, {3, 3, 0, 0, 2}) == decision::healthy);
  assert(h.observe(t + 500ms, {4, 3, 0, 0, 2}) == decision::healthy);
  assert(h.observe(t + 595ms, {4, 3, 0, 0, 2}) == decision::release);
  assert(h.observe(t + 650ms, {10, 3, 7, 0, 15}) == decision::release);
  assert(h.observe(t + 750ms, {4, 3, 0, 1, 2}) == decision::release);
  health silent;
  silent.mark_sent(t, start);
  assert(silent.observe(t + 751ms, start) == decision::release);
  retry_window limit;
  assert(limit.allow(t));
  assert(limit.allow(t + 12s));
  assert(!limit.allow(t + 35s));
  assert(limit.allow(t + 46s));
  puts("15 report health and retry checks passed");
}
