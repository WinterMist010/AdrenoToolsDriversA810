#!/usr/bin/env python3
# Backport of upstream mesa 4a8bf17d034 ("freedreno,ir3: model dual wave pair
# dispatch of A8XX FS", MR 47215) + the A810 half of ae269c12731, adapted
# for this patch stack by WinterMist010.
"""Model A8XX fragment wave-pair dispatch and A810/812 residency.

A8XX normally allocates fragment registers to two wave pairs at once.
Round the number of register-limited pairs down to an even number when
at least two fit. The old model overestimated occupancy for odd counts
above one.

A810/812 uses 2 SP cores and 1 CCU with patch 68. Count up to 32
resident waves per register file in ir3. Keep the pinned tree's
max_waves value for its existing compute workgroup and API limits.

For A/B testing, FD_DEV_FEATURES=has_fs_wave_pair_mode=0 switches both
ir3 and the A8XX register programming in Turnip and Gallium. Use fresh
pipeline/shader caches for each run.

Run from the pinned Mesa source root after 0000-a8xx-device-config.patch.
"""
import re
import sys
from pathlib import Path

NAME = "67-a8xx-fs-wave-pair-occupancy.py"

DEV_INFO_H = "src/freedreno/common/freedreno_dev_info.h"
DEVICES = "src/freedreno/common/freedreno_devices.py"
IR3_C = "src/freedreno/ir3/ir3.c"
IR3_H = "src/freedreno/ir3/ir3.h"
IR3_RA = "src/freedreno/ir3/ir3_ra.c"
TU_SHADER = "src/freedreno/vulkan/tu_shader.cc"
FD_PROGRAM = "src/gallium/drivers/freedreno/a6xx/fd6_program.cc"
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
    "\n"
    "      /* Resident-wave limit for ir3, or zero to use max_waves. */\n"
    "      uint8_t max_resident_waves;\n"
)

# Scope the additions to the GPUProps templates so the A810/812 entry
# remains available for patch 68's independent topology edit.
DUAL_WAVE = "has_dual_wave_dispatch"
WAVE_PAIR = "has_fs_wave_pair_mode"
RESIDENT_WAVES = "max_resident_waves"

OCCUPANCY_OLD = """   const struct ir3_compiler *compiler = v->compiler;
   unsigned max_waves = compiler->info->max_waves;

   /* Compute the limit based on branchstack */"""
OCCUPANCY_NEW = OCCUPANCY_OLD.replace(
    "compiler->info->max_waves", "ir3_max_resident_waves(compiler->info)"
)
HELPER_OLD = """/* Get the maximum number of waves that could be used even if this shader
 * didn't use any registers.
 */"""
HELPER_NEW = """static unsigned
ir3_max_resident_waves(const struct fd_dev_info *info)
{
   return info->props.max_resident_waves ? info->props.max_resident_waves
                                         : info->max_waves;
}

""" + HELPER_OLD
ASSERT_OLD = "   assert(info->max_waves <= v->compiler->info->max_waves);"
ASSERT_NEW = "   assert(info->max_waves <= ir3_max_resident_waves(compiler->info));"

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
      return ir3_max_resident_waves(compiler->info);

   unsigned pairs = compiler->reg_size_vec4 /
                    (reg_count * (double_threadsize ? 2 : 1));

   if (compiler->gen >= 8 && stage == MESA_SHADER_FRAGMENT &&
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

# Keep the shared A7XX+ register builder. A7XX writes the original zero value.
XML_OLD = """	<reg32 offset="0xa9ae" name="SP_PS_CNTL_1" variants="A7XX-" usage="draw">
		<bitfield name="SYSVAL_REGS_COUNT" low="0" high="7" type="uint"/>
		<bitfield name="DEFER_WAVE_ALLOC_DIS" pos="8" type="boolean"/>
		<bitfield name="EVICT_BUF_MODE" low="9" high="10"/>
		<bitfield name="WAVE_PAIR_MODE" low="11" high="12"/>
		<bitfield name="NUM_TOTAL_VAR" low="13" high="20"/>
	</reg32>"""
XML_NEW = XML_OLD.replace(
    'name="WAVE_PAIR_MODE" low="11" high="12"',
    'name="WAVE_PAIR_MODE" low="11" high="12" type="a8xx_wave_pair_mode"',
)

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

# Use device info because binning can pass a dummy FS with no compiler.
TS_OLD = """      tu_cs_emit_regs(cs, SP_PS_CNTL_1(CHIP,
         .sysval_regs_count = sysval_regs,
         .defer_wave_alloc_dis = true,
         .evict_buf_mode = 1,
      ));"""
FD_OLD = TS_OLD.replace("tu_cs_emit_regs(cs, ", "crb.add(")


def emit_mode(anchor, device_info):
    return anchor.replace(
        "         .evict_buf_mode = 1,\n",
        "         .evict_buf_mode = 1,\n"
        "         .wave_pair_mode = (CHIP >= A8XX &&\n"
        f"                            !{device_info}->props.has_fs_wave_pair_mode)\n"
        "                              ? A8XX_WAVE_PAIR_DISABLE\n"
        "                              : A8XX_WAVE_PAIR_ENABLE,\n",
    )


def replace_once(text, old, new, label):
    if text.count(new) == 1 and old not in text.replace(new, "", 1):
        return text
    if new not in text and text.count(old) == 1:
        return text.replace(old, new, 1)
    raise ValueError(f"{label}: expected one original or corrected anchor")


def set_prop(text, template, name, value, *, after=None):
    pattern = rf"^(?P<indent>[ \t]*){template} = GPUProps\(\n(?P<body>.*?)^\1\)"
    matches = list(re.finditer(pattern, text, re.MULTILINE | re.DOTALL))
    if len(matches) != 1:
        raise ValueError(f"expected one {template} GPUProps template")
    match = matches[0]
    body = match["body"]
    indent = match["indent"] + "    "
    line = f"{indent}{name} = {value},\n"
    declarations = re.findall(rf"^[ \t]*{name}[ \t]*=.*$", body, re.MULTILINE)
    if declarations == [line.rstrip("\n")]:
        return text
    if declarations:
        raise ValueError(f"{template} already sets a different {name}")
    if after is None:
        body = line + body
    else:
        anchor = f"{indent}{after} = True,\n"
        body = replace_once(body, anchor, anchor + line, template)
    start, end = match.span("body")
    return text[:start] + body + text[end:]


def main():
    edits = (
        (DEV_INFO_H, DI_OLD, DI_NEW, "device properties"),
        (IR3_C, HELPER_OLD, HELPER_NEW, "occupancy helper"),
        (IR3_C, OCCUPANCY_OLD, OCCUPANCY_NEW, "resident-wave limit"),
        (IR3_C, IR3_OLD_SIG, IR3_NEW_SIG, "register-limited occupancy"),
        (IR3_H, IR3_H_OLD, IR3_H_NEW, "ir3.h prototype"),
        (IR3_C, CALL1_OLD, CALL1_NEW, "ir3.c call"),
        (IR3_RA, CALL2_OLD, CALL2_NEW, "ir3_ra.c call 1"),
        (IR3_RA, CALL3_OLD, CALL3_NEW, "ir3_ra.c call 2"),
        (A6XX_XML, XML_OLD, XML_NEW, "SP_PS_CNTL_1 register"),
        (A8XX_ENUMS, ENUM_OLD, ENUM_NEW, "wave-pair enum"),
        (TU_SHADER, TS_OLD, emit_mode(TS_OLD, "cs->device->physical_device->info"),
         "Turnip SP_PS_CNTL_1"),
        (FD_PROGRAM, FD_OLD, emit_mode(FD_OLD, "b->ctx->screen->info"),
         "Gallium SP_PS_CNTL_1"),
    )
    paths = dict.fromkeys([DEVICES, *(path for path, *_ in edits)])
    try:
        originals = {path: Path(path).read_text(encoding="utf-8")
                     for path in paths}
        files = originals.copy()
        for path, old, new, label in edits:
            files[path] = replace_once(files[path], old, new, f"{path}: {label}")
        if ASSERT_OLD in files[IR3_C]:
            files[IR3_C] = replace_once(files[IR3_C], ASSERT_OLD, ASSERT_NEW,
                                       "ir3 occupancy assertion")
        files[DEVICES] = set_prop(files[DEVICES], "a8xx_base", WAVE_PAIR, "True",
                                  after=DUAL_WAVE)
        files[DEVICES] = set_prop(files[DEVICES], "a8xx_810", RESIDENT_WAVES, "32")
        compile(files[DEVICES], DEVICES, "exec")

        changed = [path for path in files if files[path] != originals[path]]
        for path in changed:
            Path(path).write_text(files[path], encoding="utf-8", newline="")
    except (OSError, SyntaxError, ValueError) as error:
        print(f"{NAME}: ERROR {error}", file=sys.stderr)
        return 1

    print(f"{NAME}: {'applied' if changed else 'already applied'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
,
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
