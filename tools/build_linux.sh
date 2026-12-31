#!/usr/bin/env bash
# Cold build from native/ct and the user's US cartridge. Run from native/gba.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${DEVKITPRO:=/opt/devkitpro}"
export PATH="${DEVKITARM:-$DEVKITPRO/devkitARM}/bin:$DEVKITPRO/tools/bin:$PATH"
export LIBTONC="${LIBTONC:-$DEVKITPRO/libtonc}"
mkdir -p build/{local,system,field,battle,btlgfx,menu,world,scene,data}
if [[ ${1:-} != --code-only ]]; then
    for tool in pack_gba_data convert_gba_party convert_gba_sound build_title_samples; do
        python3 "tools/$tool.py"
    done
fi
compile() {
    local src=$1 dest=$2
    shift 2
    arm-none-eabi-gcc -mcpu=arm7tdmi -mtune=arm7tdmi -mthumb -mthumb-interwork -O2 -Wall \
        -std=gnu11 -ffunction-sections -fdata-sections -Iinclude -I../ct/src -Ibuild/sound \
        -Ibuild/title_sampled -I"$LIBTONC/include" -DDATA_ONLY "$@" -c "$src" -o "$dest"
}
compile_native() {
    local src=$1 obj=${1#../ct/src/}
    case "$obj" in system/game.c|system/flow.c) obj=system/ct_${obj##*/};; esac
    local opts=()
    case "$obj" in
        field/screen_lines.c) opts=(-include include/gba_field_lines.h);;
        scene/scene_video.c) opts=(-DSceneMapPut=gba_native_SceneMapPut);;
        scene/race_load.c) src=src/gba_race.c;;
        scene/race_view.c) opts=(-DSceneRaceShowScroll=gba_native_SceneRaceShowScroll);;
        btlgfx/btlgfx_screen_state.c) src=src/gba_battle_lines.c;;
        world/map_load.c) opts=(-include include/gba_map_load_guard.h);;
        system/*window.c|system/window_wipe.c) opts=(-include include/gba_window_bounds.h);;
    esac
    compile "$src" "build/${obj%.c}.o" "${opts[@]}"
}
export -f compile compile_native
modules=(field battle btlgfx menu world scene data)
for dir in "${modules[@]}" system; do
    sources=(../ct/src/"$dir"/*.c)
    if [[ $dir == data ]]; then sources=(../ct/src/data/*_tables.c); fi
    if [[ $dir == system ]]; then
        sources=(../ct/src/system/{flow,game,circle_window,four_corner_window,window_wipe}.c)
    fi
    printf '%s\n' "${sources[@]}" | xargs -P "${JOBS:-6}" -n1 bash -ec 'compile_native "$1"' _
    if [[ $dir != system ]]; then
        objects=("${sources[@]#../ct/src/}")
        objects=("${objects[@]/%.c/.o}")
        # Replace the archive to prevent obsolete object files from surviving a rebuild.
        printf '!<arch>\n' > "build/libct_$dir.a"
        arm-none-eabi-ar rcs "build/libct_$dir.a" "${objects[@]/#/build/}"
    fi
done
objs=()
for src in src/{real_main,gba_state,gba_video,gba_input,gba_data,gba_picture,gba_tunnel,gba_core_bridge,gba_native_stubs,gba_realgame_shims,gba_sprite_list,gba_field_rom,gba_ui}.c src/party_rom.S src/gba_title_screen.c src/gba_title_samples.S src/{title_assets,title_logo,gba_data_pack,gba_data_index}.c src/gba_datapack_rom.S src/{gba_music,gba_sound_tables}.c src/sound_rom.S; do
    obj=build/local/$(basename "${src%.*}").o
    compile "$src" "$obj"
    objs+=("$obj")
done
compile src/gba_scene_compact.c build/local/gba_scene_compact.o
arm-none-eabi-ar d build/libct_scene.a scene_sprites.o warp.o
arm-none-eabi-ar rcs build/libct_scene.a build/local/gba_scene_compact.o
out=build/ct_gba_realgame
if [[ ${RACE_BENCH:-0} == 1 ]]; then
    compile tools/bench_race.c build/local/bench_race.o
    objs+=(build/local/bench_race.o)
    objs+=(-Wl,--wrap=gba_input_poll,--wrap=GameMain,--wrap=gba_run_title_screen)
    out=build/bench_race
elif [[ -n ${GUARDIA_SAVE:-} ]]; then
    # Embed a private copy only in the standalone, non-interactive benchmark.
    python3 - "$GUARDIA_SAVE" <<'PY'
from pathlib import Path
import struct, sys, zlib
slot = Path(sys.argv[1]).read_bytes()[0x100:0x900]
if len(slot) < 12:
    sys.exit("Missing CTS2 slot 1")
magic, size, crc = struct.unpack_from("<4sII", slot)
data = slot[12:12+size]
if magic != b'CTS2' or size != 1824 or len(data) != size or zlib.crc32(data) != crc:
    sys.exit("Expected a valid CTS2 slot 1")
Path("build/guardia_slot.inc").write_text(",".join(map(str, data)))
PY
    compile tools/bench_guardia.c build/local/bench_guardia.o -Ibuild
    objs+=(build/local/bench_guardia.o)
    objs+=(-Wl,--wrap=gba_input_poll,--wrap=gba_input_held,--wrap=gba_run_title_screen,--wrap=nshvc_save_read)
    out=build/bench_guardia
fi
arm-none-eabi-gcc -mcpu=arm7tdmi -mthumb -mthumb-interwork -specs=gba_ct.specs -Wl,-Map,"$out.map" \
    "${objs[@]}" build/system/{ct_flow,ct_game,circle_window,four_corner_window,window_wipe}.o \
    build/world/text_{codes,digits,glyphs,inserts,reader,start}.o -Wl,--start-group \
    build/libct_{field,battle,btlgfx,menu,world,scene,data}.a -Wl,--end-group -Wl,--wrap=BattleGiveBackPoints -Wl,--wrap=FieldSpritesShow,--wrap=BattleGfxShowScreen -Wl,--wrap=MapSetTile,--wrap=MapCopyBlock,--wrap=MapLayersLoad,--wrap=MapTreasuresPlane \
    -L"$LIBTONC/lib" -ltonc -lm ${GBA_LDFLAGS:-} -o "$out.elf"
arm-none-eabi-size "$out.elf"
arm-none-eabi-objcopy -O binary "$out.elf" "$out.gba"
gbafix "$out.gba"
