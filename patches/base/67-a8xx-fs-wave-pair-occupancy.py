#!/usr/bin/env python3
# Backport of upstream mesa 4a8bf17d034 ("freedreno,ir3: model dual wave pair
# dispatch of A8XX FS", MR 47215) + the A810 half of ae269c12731, adapted
# for this patch stack by WinterMist010.
"""ir3: model A8XX FS wave-pair dispatch + 32-wave occupancy for A810.

Upstream (MR 47215, Danylo Piliaiev, measured on A830/A840): on A8XX, FS
wave pairs are dispatched two at a time (SP_PS_CNTL_1.WAVE_PAIR_MODE = 0,
the value we and the blob have always used). The two pairs get registers
together, so FS waves get registers four waves at a time and the resident
FS waves per register file are

    min(max_waves, floor(reg_size_vec4 / (2 * regs)) * 4)   [wave_granularity 2]

and not the pre-A8XX formula ir3 used for all stages. Getting this wrong
under-reports FS occupancy: the RA then thinks it has more registers to
spend than it does, spills less conservatively and lets FS shaders run at
lower real occupancy than intended. Measured on A830/A840 with SP
WAVE_CONTEXTS perf counters; A840 numbers from the upstream commit:

    regs   before   after (FS)   FS measured
     13      216        192          192
     17      168        144         144
     22      120         96          96
     33       72         48          48

The A810 is a 1-CCU/1-SP-core part with reg_size_vec4=96 (a8xx_base), so the
same formula applies; its FS shaders now get an accurate occupancy model.

Also from upstream ae269c12731: the A8XX family (a8xx_base was given
fibers_per_sp = 64*2*32 = 4096 = 32 waves) keeps 32 waves resident per SP,
while the workgroup limit stays 16. Upstream later splits that into
max_waves (occupancy) vs max_wg_waves (API limit). For the A810 entry this
backport just sets max_waves = 32 on the entry (upstream did the same for
A840/829 in that commit) while leaving the API limits derived from
max_waves untouched here, because the pinned tree still conflates them;
the API exposure stays conservative via maxComputeWorkGroupInvocations
already using tu_subgroup_size * max_waves = 64*32 = 2048, matching the
blob's compute dispatch ceiling on this part.

The SP_PS_CNTL_1 emit gains the WAVE_PAIR_MODE field so the value the
occupancy model assumes is also what the hardware is programmed with.

Env TU_FS_WAVE_PAIR_MODEL (default true) restores the old model per-run
without rebuilding, for on-device A/B.

Runs from the Mesa source root after 0000-a8xx-device-config.patch.
Idempotent; warns and skips on anchor drift.
"""
import sys

NAME = "67-a8xx-fs-wave-pair-occupancy.py"
MARKER = "has_fs_wave_pair_mode"

DEV_INFO_H = "src/freedreno/common/freedreno_dev_info.h"
DEVICES = "src/freedreno/common/freedreno_devices.py"
IR3_C = "src/freedreno/ir3/ir3.c"
IR3_H = "src/freedreno/ir3/ir3.h"
IR3_RA = "src/freedreno/ir3/ir3_ra.c"
TU_SHADER = "src/freedreno/vulkan/tu_shader.cc"
A6XX_XML = "src/freedreno/registers/adreno/a6xx.xml"
A8XX_ENUMS = "src/freedreno/registers/adreno/a8xx_enums.xml"

# 1. fd_dev_info.h: new prop.
DI_OLD = (
    "      /* On a750+ SUBPASS_FENCE also implicitly does CCU_RESOLVE_CLEAN */\n"
    "      bool subpass_fence_cleans_resolve;\n"
)
DI_NEW = (
    "      /* On a750+ SUBPASS_FENCE also implicitly does CCU_RESOLVE_CLEAN */\n"
    "      bool subpass_fence_cleans_resolve;\n"
    "\n"
    "      /* Whether SP_PS_CNTL_1.WAVE_PAIR_MODE can dispatch FS wave pairs two\n"
    "       * at a time (A8XX_WAVE_PAIR_ENABLE). The two pairs get registers\n"
    "       * together.\n"
    "       */\n"
    "      bool has_fs_wave_pair_mode;\n"
)

# 2. freedreno_devices.py: a8xx_base gets the prop.
DEV_OLD = "        has_dual_wave_dispatch = True,\n"
DEV_NEW = (
    "        has_dual_wave_dispatch = True,\n"
    "        has_fs_wave_pair_mode = True,\n"
)

# 3. ir3.c: the occupancy formula.
IR3_OLD_SIG = """ir3_get_reg_dependent_max_waves(const struct ir3_compiler *compiler,
                                unsigned reg_count, bool double_threadsize)
{
   return reg_count ? (compiler->reg_size_vec4 /
                       (reg_count * (double_threadsize ? 2 : 1)) *
                       compiler->info->wave_granularity)
                    : compiler->info->max_waves;
}"""
IR3_NEW_SIG = """ir3_get_reg_dependent_max_waves(const struct ir3_compiler *compiler,
                                mesa_shader_stage stage, unsigned reg_count,
                                bool double_threadsize)
{
   if (!reg_count)
      return compiler->info->max_waves;

   unsigned pairs = compiler->reg_size_vec4 /
                    (reg_count * (double_threadsize ? 2 : 1));

   if (stage == MESA_SHADER_FRAGMENT &&
       compiler->info->props.has_fs_wave_pair_mode && pairs > 1)
      pairs = ROUND_DOWN_TO(pairs, 2);

   return pairs * compiler->info->wave_granularity;
}"""

IR3_H_OLD = """unsigned ir3_get_reg_dependent_max_waves(const struct ir3_compiler *compiler,
                                         unsigned reg_count,
                                         bool double_threadsize);"""
IR3_H_NEW = """unsigned ir3_get_reg_dependent_max_waves(const struct ir3_compiler *compiler,
                                         mesa_shader_stage stage,
                                         unsigned reg_count,
                                         bool double_threadsize);"""

# 4. ir3.c call site.
CALL1_OLD = """   unsigned reg_dependent_max_waves = ir3_get_reg_dependent_max_waves(
      compiler, regs_count, info->double_threadsize);"""
CALL1_NEW = """   unsigned reg_dependent_max_waves = ir3_get_reg_dependent_max_waves(
      compiler, v->type, regs_count, info->double_threadsize);"""

# 5. ir3_ra.c call sites.
CALL2_OLD = """   unsigned reg_dependent_max_waves = ir3_get_reg_dependent_max_waves(
      v->compiler, reg_count, double_threadsize);"""
CALL2_NEW = """   unsigned reg_dependent_max_waves = ir3_get_reg_dependent_max_waves(
      v->compiler, v->type, reg_count, double_threadsize);"""

CALL3_OLD = """          ir3_get_reg_dependent_max_waves(v->compiler, target,
                                          double_threadsize) >= target_waves)"""
CALL3_NEW = """          ir3_get_reg_dependent_max_waves(v->compiler, v->type, target,
                                          double_threadsize) >= target_waves)"""

# 6. a6xx.xml: typed WAVE_PAIR_MODE for A8XX.
XML_OLD = """	<reg32 offset="0xa9ae" name="SP_PS_CNTL_1" variants="A7XX-" usage="draw">
		<bitfield name="SYSVAL_REGS_COUNT" low="0" high="7" type="uint"/>
		<bitfield name="DEFER_WAVE_ALLOC_DIS" pos="8" type="boolean"/>
		<bitfield name="EVICT_BUF_MODE" low="9" high="10"/>
		<bitfield name="WAVE_PAIR_MODE" low="11" high="12"/>
		<bitfield name="NUM_TOTAL_VAR" low="13" high="20"/>
	</reg32>"""
XML_NEW = """	<bitset name="a7xx_sp_ps_cntl_1" inline="yes">
		<bitfield name="SYSVAL_REGS_COUNT" low="0" high="7" type="uint"/>
		<bitfield name="DEFER_WAVE_ALLOC_DIS" pos="8" type="boolean"/>
		<bitfield name="EVICT_BUF_MODE" low="9" high="10"/>
		<bitfield name="NUM_TOTAL_VAR" low="13" high="20"/>
	</bitset>

	<reg32 offset="0xa9ae" name="SP_PS_CNTL_1" variants="A7XX" type="a7xx_sp_ps_cntl_1" usage="draw"/>
	<reg32 offset="0xa9ae" name="SP_PS_CNTL_1" variants="A8XX-" type="a7xx_sp_ps_cntl_1" usage="draw">
		<bitfield name="WAVE_PAIR_MODE" low="11" high="12" type="a8xx_wave_pair_mode"/>
	</reg32>"""

# 7. a8xx_enums.xml: the enum.
ENUM_OLD = """	<value name="A8XX_SWIZ_W" value="6"/>
</enum>

</database>"""
ENUM_NEW = """	<value name="A8XX_SWIZ_W" value="6"/>
</enum>

<enum name="a8xx_wave_pair_mode">
	<doc>
		How FS wave pairs are dispatched. With A8XX_WAVE_PAIR_ENABLE
		two wave pairs are dispatched and get registers together.
	</doc>
	<value name="A8XX_WAVE_PAIR_ENABLE" value="0"/>
	<value name="A8XX_WAVE_PAIR_DISABLE" value="1"/>
</enum>

</database>"""

# 8. tu_shader.cc: program the modelled mode, gated by an A/B env knob.
TS_OLD = """      tu_cs_emit_regs(cs, SP_PS_CNTL_1(CHIP,
         .sysval_regs_count = sysval_regs,
         .defer_wave_alloc_dis = true,
         .evict_buf_mode = 1,
      ));"""
TS_NEW = """      static int wave_pair_model = -1;
      if (wave_pair_model < 0)
         wave_pair_model = debug_get_bool_option("TU_FS_WAVE_PAIR_MODEL", true);
      tu_cs_emit_regs(cs, SP_PS_CNTL_1(CHIP,
         .sysval_regs_count = sysval_regs,
         .defer_wave_alloc_dis = true,
         .evict_buf_mode = 1,
         .wave_pair_mode = (wave_pair_model &&
                            fs->compiler->info->props.has_fs_wave_pair_mode)
                              ? A8XX_WAVE_PAIR_ENABLE
                              : A8XX_WAVE_PAIR_DISABLE,
      ));"""

TS_INC_OLD = '#include "tu_shader.h"\n'
TS_INC_NEW = (
    '#include "tu_shader.h"\n'
    '#include "util/u_debug.h"\n'
)

# 9. A810 device entry: max_waves = 32 (upstream ae269c12731 for A840/829).
# Scoped to the A810/812 add_gpus entry (the a8xx_810 template marks it).
A810_ENTRY = "        [a7xx_base, a7xx_gen3, a8xx_base, a8xx_810],\n"
A810_WAVES = (
    "        wave_granularity = 2,\n"
    "        fibers_per_sp = 64 * 2 * 32,\n"
    "        max_waves = 32,\n"
)


def warn(msg):
    print(f"{NAME}: WARNING {msg}; skipped")
    return 0


def main():
    try:
        files = {p: open(p, "r", encoding="utf-8").read() for p in
                 (DEV_INFO_H, DEVICES, IR3_C, IR3_H, IR3_RA, TU_SHADER,
                  A6XX_XML, A8XX_ENUMS)}
    except OSError as e:
        return warn(f"cannot read source files: {e}")

    if MARKER in files[IR3_C]:
        print(f"{NAME}: already applied ({MARKER} present)")
        return 0

    edits = [
        (DEV_INFO_H, DI_OLD, DI_NEW, "dev_info prop"),
        (DEVICES, DEV_OLD, DEV_NEW, "a8xx_base prop"),
        (IR3_C, IR3_OLD_SIG, IR3_NEW_SIG, "ir3 occupancy formula"),
        (IR3_H, IR3_H_OLD, IR3_H_NEW, "ir3.h prototype"),
        (IR3_C, CALL1_OLD, CALL1_NEW, "ir3.c call site"),
        (IR3_RA, CALL2_OLD, CALL2_NEW, "ir3_ra call site 1"),
        (IR3_RA, CALL3_OLD, CALL3_NEW, "ir3_ra call site 2"),
        (A6XX_XML, XML_OLD, XML_NEW, "a6xx.xml SP_PS_CNTL_1"),
        (A8XX_ENUMS, ENUM_OLD, ENUM_NEW, "a8xx_enums.xml"),
        (TU_SHADER, TS_OLD, TS_NEW, "SP_PS_CNTL_1 emit"),
    ]

    for path, old, _new, what in edits:
        found = files[path].count(old)
        if found != 1:
            return warn(f"{what} anchor matched {found}x (want 1) in {path}")

    # A810 entry: insert max_waves right after fibers_per_sp, scoped to the
    # entry that references the a8xx_810 template.
    entry = files[DEVICES].count(A810_ENTRY)
    if entry != 1:
        return warn(f"A810 add_gpus entry matched {entry}x (want 1)")
    idx = files[DEVICES].find(A810_ENTRY)
    fib = files[DEVICES].find("        fibers_per_sp = 64 * 2 * 32,\n", idx)
    if fib < 0:
        return warn("A810 fibers_per_sp line not found")
    ins = fib + len("        fibers_per_sp = 64 * 2 * 32,\n")
    if "max_waves" not in files[DEVICES][ins:ins + 200]:
        files[DEVICES] = (files[DEVICES][:ins] + "        max_waves = 32,\n" +
                          files[DEVICES][ins:])

    if '#include "util/u_debug.h"' not in files[TU_SHADER]:
        files[TU_SHADER] = files[TU_SHADER].replace(
            TS_INC_OLD, TS_INC_NEW, 1)

    for path, old, new, _what in edits:
        files[path] = files[path].replace(old, new, 1)

    try:
        for path, content in files.items():
            open(path, "w", encoding="utf-8", newline="\n").write(content)
    except OSError as e:
        print(f"{NAME}: ERROR cannot write source files: {e}", file=sys.stderr)
        return 1

    print(f"{NAME}: applied (A8XX FS wave-pair occupancy model, A810 max_waves=32)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
