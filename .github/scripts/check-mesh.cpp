// Simulate execution of the emitted conditions. The setup shader enables
// exactly those chunks whose starting group is below the total.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <random>
#include <numeric>
#include <array>

#define MIN2 std::min
enum { TU_COND_EXEC_STACK_SIZE = 4, TU_MESH_MS_TABLE_OFFSET = 64,
       TU_PREDICATE_MESH = 11, TU_PREDICATE_MESH_BLOCK = 12, MESA_SHADER_MESH = 0 };
struct tu_shader { struct { unsigned chunk_workgroups, num_chunks; } mesh; };
struct tu_cmd_buffer { struct { tu_shader *shaders[1]; } state; };
struct tu_cs {
   unsigned cond_stack_depth, active, tests, emitted;
   bool skip[5];
   unsigned bit[5];
};
bool enabled;
bool debug_get_bool_option(const char *, bool) { return enabled; }
template<int> void tu_mesh_emit_program(tu_cmd_buffer *, tu_cs *, const tu_shader *) {}
uint64_t tu_mesh_chunk_args(tu_cmd_buffer *, unsigned, unsigned i) { return i + 1; }
template<int> void tu_mesh_begin_chunk_cond(tu_cs *cs, uint64_t args, unsigned bit) {
   unsigned depth = cs->cond_stack_depth++;
   assert(depth < 4 && cs->bit[depth] != bit);
   cs->bit[depth+1] = bit;
   if (!cs->skip[depth]) ++cs->tests;
   cs->skip[depth+1] = cs->skip[depth] || args > cs->active;
}
void tu_cond_exec_end(tu_cs *cs) { assert(cs->cond_stack_depth); --cs->cond_stack_depth; }
template<int> void tu_mesh_emit_chunk(tu_cmd_buffer *, tu_cs *cs, const tu_shader *ms,
                                      unsigned base, unsigned groups, uint64_t args) {
   if (cs->skip[cs->cond_stack_depth]) return;
   assert(base == cs->emitted * ms->mesh.chunk_workgroups);
   assert(args == cs->emitted + 1 && !groups);
   ++cs->emitted;
}
#include "chunks.h"

int main(int argc, char **) {
   enabled = argc == 1;
   tu_shader ms{{173, 0}};
   tu_cmd_buffer cmd{{{&ms}}};
   for (unsigned depth : {0u, 1u, 3u}) {
      for (unsigned n = 1; n <= 256; ++n) {
         ms.mesh.num_chunks = n;
         for (unsigned active = 0; active <= n; ++active) {
            tu_cs cs{};
            cs.cond_stack_depth = depth;
            cs.active = active;
            tu_mesh_emit_ms_chunks<8>(&cmd, &cs, true, 0);
            assert(cs.cond_stack_depth == depth && cs.emitted == active);
            assert(cs.tests <= n);
            if (!enabled || depth == 3) assert(cs.tests == n);
            else if (n == 256 && active == 1) assert(cs.tests == 31);
         }
      }
   }

   // Arithmetic model of the NIR scan, including empty lanes and wraparound.
   std::mt19937 random(810);
   using Lanes = std::array<uint32_t, 128>;
   for (unsigned count = 0; count <= 16384; ++count) {
      Lanes own{}, expected{}, scratch{};
      unsigned span = (count + 127) / 128;
      for (unsigned i = 0; i < 128 && i * span < count; ++i)
         own[i] = count % 2 ? random() : random() & 255;
      std::exclusive_scan(own.begin(), own.end(), expected.begin(), 0u);
      Lanes sum = own;
      for (unsigned step = 1; step < 128; step *= 2) {
         scratch = sum;
         for (unsigned i = step; i < 128; ++i) sum[i] += scratch[i-step];
      }
      for (unsigned i = 0; i < 128; ++i) assert(sum[i] - own[i] == expected[i]);
      assert(sum.back() == std::accumulate(own.begin(), own.end(), 0u));
   }

   // Non-indexed corner model. Unused slots can contain arbitrary old data.
   for (unsigned limit = 1; limit <= 256; ++limit)
      for (unsigned n = 0; n <= 256; ++n)
         for (unsigned p = 0; p < 256; ++p) {
            bool live = p < n && (random() & 1);
            unsigned index = live ? random() % limit : random();
            unsigned old = live ? std::min(index, limit - 1) : UINT32_MAX;
            unsigned stored = live ? index : UINT32_MAX;
            unsigned result = stored == UINT32_MAX ? stored : std::min(stored, limit - 1);
            assert(result == old);
         }
}
