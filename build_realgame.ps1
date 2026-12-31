$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$devkitPro = if ($env:DEVKITPRO -and (Test-Path $env:DEVKITPRO)) { $env:DEVKITPRO } else { "D:\devkitPro" }
$cc = Join-Path $devkitPro "devkitARM\bin\arm-none-eabi-gcc.exe"
$ar = Join-Path $devkitPro "devkitARM\bin\arm-none-eabi-ar.exe"
$objcopy = Join-Path $devkitPro "devkitARM\bin\arm-none-eabi-objcopy.exe"
$size = Join-Path $devkitPro "devkitARM\bin\arm-none-eabi-size.exe"
$gbafix = Join-Path $devkitPro "tools\bin\gbafix.exe"
$libtoncInc = Join-Path $devkitPro "libtonc\include"
$libtoncLib = Join-Path $devkitPro "libtonc\lib"

$cflags = @(
    "-mcpu=arm7tdmi", "-mtune=arm7tdmi", "-mthumb", "-mthumb-interwork",
    "-O2", "-Wall", "-std=gnu11", "-ffunction-sections", "-fdata-sections",
    "-I$root\include", "-I$root\..\ct\src", "-I$root\build\sound", "-I$root\build\title_sampled", "-I$libtoncInc", "-DDATA_ONLY"
)

$objs = @(
    "build/real_main.o", "build/gba_state.o", "build/gba_video.o", "build/gba_input.o",
    "build/gba_data.o", "build/gba_picture.o", "build/gba_tunnel.o", "build/gba_core_bridge.o", "build/gba_native_stubs.o",
    "build/gba_realgame_shims.o", "build/gba_sprite_list.o", "build/gba_field_rom.o", "build/gba_ui.o", "build/party_rom.o",
    "build/gba_title_screen.o", "build/gba_title_samples.o", "build/title_assets.o", "build/title_logo.o",
    "build/gba_data_pack.o", "build/gba_data_index.o", "build/gba_datapack_rom.o",
    "build/gba_music.o", "build/gba_sound_tables.o", "build/sound_rom.o",
    "build/ct_flow.o", "build/ct_game.o",
    "build/sys_obj/circle_window.o", "build/sys_obj/four_corner_window.o", "build/sys_obj/window_wipe.o",
    "build/world_obj/text_codes.o", "build/world_obj/text_digits.o", "build/world_obj/text_glyphs.o",
    "build/world_obj/text_inserts.o", "build/world_obj/text_reader.o", "build/world_obj/text_start.o",
    "-Wl,--start-group",
    "build/libct_field.a", "build/libct_battle.a", "build/libct_btlgfx.a", "build/libct_menu.a", "build/libct_world.a", "build/libct_scene.a", "build/libct_data.a",
    "-Wl,--end-group", "-Wl,--wrap=BattleGiveBackPoints", "-Wl,--wrap=FieldSpritesShow,--wrap=BattleGfxShowScreen", "-Wl,--wrap=MapSetTile,--wrap=MapCopyBlock,--wrap=MapLayersLoad,--wrap=MapTreasuresPlane"
)

Push-Location $root
try {
    & python "tools/build_title_samples.py"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc -mcpu=arm7tdmi -mthumb -c src/gba_title_samples.S -o build/gba_title_samples.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    foreach ($src in @("real_main", "gba_state", "gba_video", "gba_ui", "gba_data_pack", "gba_data_index", "gba_picture", "gba_tunnel", "gba_core_bridge", "gba_native_stubs", "gba_realgame_shims", "gba_sprite_list", "gba_title_screen", "gba_scene_compact", "gba_music", "gba_field_rom")) {
        & $cc @cflags -c "src/$src.c" -o "build/$src.o"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    & $cc -mcpu=arm7tdmi -mthumb -c src/gba_datapack_rom.S -o build/gba_datapack_rom.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $ar r build/libct_scene.a build/gba_scene_compact.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc @cflags -c "src/gba_race.c" -o "build/race_load.o"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc @cflags -DSceneRaceShowScroll=gba_native_SceneRaceShowScroll -c "../ct/src/scene/race_view.c" -o "build/race_view.o"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $ar r build/libct_scene.a build/race_load.o build/race_view.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc @cflags -DSceneMapPut=gba_native_SceneMapPut -c "../ct/src/scene/scene_video.c" -o "build/scene_video.o"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $ar r build/libct_scene.a build/scene_video.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc @cflags -include "include/gba_field_lines.h" -c "../ct/src/field/screen_lines.c" -o "build/screen_lines.o"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $ar r build/libct_field.a build/screen_lines.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc @cflags -c "src/gba_battle_lines.c" -o "build/btlgfx_screen_state.o"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $ar r build/libct_btlgfx.a build/btlgfx_screen_state.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    foreach ($windowSource in @("circle_window", "four_corner_window", "window_wipe")) {
        & $cc @cflags -include "include/gba_window_bounds.h" -c "../ct/src/system/$windowSource.c" -o "build/sys_obj/$windowSource.o"
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
    & $cc @cflags -include "include/gba_map_load_guard.h" -c "../ct/src/world/map_load.c" -o "build/map_load.o"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $ar r build/libct_world.a build/map_load.o
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cc "-specs=gba_ct.specs" -mthumb -mthumb-interwork "-Wl,-Map,build/ct_gba_realgame.map" @objs "-L$libtoncLib" -ltonc -lm -o build/ct_gba_realgame.elf
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $size build/ct_gba_realgame.elf
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $objcopy -O binary build/ct_gba_realgame.elf build/ct_gba_realgame.gba
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $gbafix build/ct_gba_realgame.gba
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
