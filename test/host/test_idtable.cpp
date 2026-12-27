// Host test of the per-node tables (src/idtable.h), both kinds.
//   g++ -std=gnu++17 -I ../../src test_idtable.cpp -o idt && ./idt
#include "idtable.h"
#include <stdio.h>
#include <stdlib.h>

struct V { int x; };
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main() {
  IdTable<V, 256> full;
  full.at(7).x = 70;
  CHECK(full.get(7).x == 70 && full.get(8).x == 0);
  full.clear();
  CHECK(full.get(7).x == 0);

  IdTable<V, 4> t;
  CHECK(t.get(1).x == 0);
  for (int i = 1; i <= 4; i++) t.at(i).x = i * 10;
  for (int i = 1; i <= 4; i++) CHECK(t.get(i).x == i * 10);
  t.at(1).x += 1;                        // 1 is now the most recently used
  t.at(9).x = 90;                        // full: reuses the least recently used (2)
  CHECK(t.get(2).x == 0 && t.get(9).x == 90 && t.get(1).x == 11 && t.get(3).x == 30);
  CHECK(t.at(2).x == 0);                 // comes back zeroed (and pushes out 3)
  CHECK(t.get(3).x == 0 && t.get(4).x == 40);
  t.clear();
  for (int i = 0; i < 256; i++) CHECK(t.get(i).x == 0);
  t.at(255).x = 5;
  CHECK(t.get(255).x == 5);
  printf(fails ? "FAILED\n" : "ALL PASSED\n");
  return fails ? 1 : 0;
}
