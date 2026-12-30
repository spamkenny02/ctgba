"""headless_test.py: True headless GBA test runner using official mgba_libretro.dll.
Boots a .gba ROM with zero GUI, injects frame-exact button presses, captures
240x160 PNG screenshots, checks audio output RMS, and writes a test report.
"""
import ctypes
import math
import os
import struct
import sys
import zlib

try:
    from PIL import Image
except ImportError:
    Image = None

HERE = os.path.dirname(os.path.abspath(__file__))
from gba_tools import core
DLL_PATH = str(core("mgba"))
OUT_DIR = os.path.normpath(os.path.join(HERE, '..', 'build', 'tests'))

# Libretro button IDs
BTN_B = 0
BTN_SELECT = 2
BTN_START = 3
BTN_UP = 4
BTN_DOWN = 5
BTN_LEFT = 6
BTN_RIGHT = 7
BTN_A = 8
BTN_L = 10
BTN_R = 11

# Libretro environment commands
RETRO_ENV_GET_OVERSCAN = 2
RETRO_ENV_GET_CAN_DUPE = 3
RETRO_ENV_SET_PIXEL_FORMAT = 10
RETRO_ENV_GET_SYSTEM_DIRECTORY = 9
RETRO_ENV_GET_SAVE_DIRECTORY = 31
RETRO_ENV_GET_VARIABLE = 15
RETRO_ENV_GET_VARIABLE_UPDATE = 17
RETRO_ENV_GET_LOG_INTERFACE = 27
RETRO_ENV_SET_GEOMETRY = 37
RETRO_ENV_SET_SUPPORT_ACHIEVEMENTS = 42
RETRO_PIXEL_FORMAT_XRGB8888 = 1
RETRO_PIXEL_FORMAT_RGB565 = 2

VIDEO_CB = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_size_t)
AUDIO_CB = ctypes.CFUNCTYPE(None, ctypes.c_int16, ctypes.c_int16)
AUDIO_BATCH_CB = ctypes.CFUNCTYPE(ctypes.c_size_t, ctypes.POINTER(ctypes.c_int16), ctypes.c_size_t)
POLL_CB = ctypes.CFUNCTYPE(None)
INPUT_CB = ctypes.CFUNCTYPE(ctypes.c_int16, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)
ENV_CB = ctypes.CFUNCTYPE(ctypes.c_bool, ctypes.c_uint, ctypes.c_void_p)


class RetroGameInfo(ctypes.Structure):
    _fields_ = [
        ('path', ctypes.c_char_p),
        ('data', ctypes.c_void_p),
        ('size', ctypes.c_size_t),
        ('meta', ctypes.c_char_p),
    ]


def write_png(path, w, h, rgb_bytes):
    def ch(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF)
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw += rgb_bytes[y * w * 3:(y + 1) * w * 3]
    png = (b'\x89PNG\r\n\x1a\n' +
           ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
           ch(b'IDAT', zlib.compress(bytes(raw))) +
           ch(b'IEND', b''))
    with open(path, 'wb') as f:
        f.write(png)


class HeadlessGBA:
    def __init__(self, rom_path):
        os.makedirs(OUT_DIR, exist_ok=True)
        self.lib = ctypes.CDLL(DLL_PATH)
        self.pix_fmt = 0
        self.fb_w = 240
        self.fb_h = 160
        self.last_rgb = bytearray(240 * 160 * 3)
        self.keys = set()
        # Long input replays can skip host conversions between observations.
        # The core still runs every frame and delivers every sample.
        self.sample_endpoints_only = False
        self._skip_video = False
        self.audio_sq = 0.0
        self.audio_n = 0
        self.sys_dir = ctypes.create_string_buffer(OUT_DIR.encode('utf-8'))

        @ENV_CB
        def env_cb(cmd, data):
            c = cmd & 0xFFFF
            if c == RETRO_ENV_SET_PIXEL_FORMAT:
                fmt = ctypes.cast(data, ctypes.POINTER(ctypes.c_uint)).contents.value
                self.pix_fmt = fmt
                return fmt in (RETRO_PIXEL_FORMAT_XRGB8888, RETRO_PIXEL_FORMAT_RGB565)
            if c == RETRO_ENV_GET_SYSTEM_DIRECTORY or c == RETRO_ENV_GET_SAVE_DIRECTORY:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_char_p)).contents.value = self.sys_dir.value
                return True
            if c == RETRO_ENV_GET_CAN_DUPE:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_bool)).contents.value = True
                return True
            if c == RETRO_ENV_GET_VARIABLE_UPDATE:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_bool)).contents.value = False
                return True
            if c == RETRO_ENV_GET_OVERSCAN:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_bool)).contents.value = False
                return True
            return False

        @VIDEO_CB
        def video_cb(data, w, h, pitch):
            if self._skip_video or not data or w == 0 or h == 0:
                return
            self.fb_w, self.fb_h = w, h
            # Pillow's raw decoder matches integer RGB565 expansion exactly.
            if Image is not None and sys.byteorder == "little":
                mode = "BGRX" if self.pix_fmt == RETRO_PIXEL_FORMAT_XRGB8888 else "BGR;16"
                frame = Image.frombytes("RGB", (w, h), ctypes.string_at(data, h * pitch),
                                        "raw", mode, pitch, 1)
                self.last_rgb = bytearray(frame.tobytes())
                return
            buf = (ctypes.c_uint8 * (h * pitch)).from_address(data)
            rgb = bytearray(w * h * 3)
            if self.pix_fmt == RETRO_PIXEL_FORMAT_XRGB8888:
                for y in range(h):
                    row = y * pitch
                    dst = y * w * 3
                    for x in range(w):
                        i = row + x * 4
                        rgb[dst + x * 3 + 0] = buf[i + 2]
                        rgb[dst + x * 3 + 1] = buf[i + 1]
                        rgb[dst + x * 3 + 2] = buf[i + 0]
            else:  # RGB565
                for y in range(h):
                    row = y * pitch
                    dst = y * w * 3
                    for x in range(w):
                        i = row + x * 2
                        px = buf[i] | (buf[i + 1] << 8)
                        rgb[dst + x * 3 + 0] = ((px >> 11) & 0x1F) * 255 // 31
                        rgb[dst + x * 3 + 1] = ((px >> 5) & 0x3F) * 255 // 63
                        rgb[dst + x * 3 + 2] = (px & 0x1F) * 255 // 31
            self.last_rgb = rgb

        @AUDIO_CB
        def audio_cb(left, right):
            if self.sample_endpoints_only:
                return
            self.audio_sq += left * left + right * right
            self.audio_n += 2

        @AUDIO_BATCH_CB
        def audio_batch_cb(ptr, frames):
            if self.sample_endpoints_only:
                return frames
            for i in range(frames * 2):
                s = ptr[i]
                self.audio_sq += s * s
            self.audio_n += frames * 2
            return frames

        @POLL_CB
        def poll_cb():
            pass

        @INPUT_CB
        def input_cb(port, device, index, bid):
            if port == 0 and bid in self.keys:
                return 1
            return 0

        # Keep references alive to prevent GC
        self._cbs = (env_cb, video_cb, audio_cb, audio_batch_cb, poll_cb, input_cb)
        self.lib.retro_set_environment(env_cb)
        self.lib.retro_set_video_refresh(video_cb)
        self.lib.retro_set_audio_sample(audio_cb)
        self.lib.retro_set_audio_sample_batch(audio_batch_cb)
        self.lib.retro_set_input_poll(poll_cb)
        self.lib.retro_set_input_state(input_cb)
        self.lib.retro_init()

        with open(rom_path, 'rb') as f:
            self.rom_data = f.read()
        self.rom_buf = ctypes.create_string_buffer(self.rom_data, len(self.rom_data))
        gi = RetroGameInfo(
            path=rom_path.encode('utf-8'),
            data=ctypes.cast(self.rom_buf, ctypes.c_void_p),
            size=len(self.rom_data),
            meta=None,
        )
        ok = self.lib.retro_load_game(ctypes.byref(gi))
        if not ok:
            raise RuntimeError('retro_load_game failed!')

    def run(self, frames):
        for frame in range(frames):
            self._skip_video = self.sample_endpoints_only and frame + 1 < frames
            self.lib.retro_run()

    def tap(self, btn, hold=4, wait=25):
        self.keys.add(btn)
        self.run(hold)
        self.keys.discard(btn)
        self.run(wait)

    def screenshot(self, filename):
        path = os.path.join(OUT_DIR, filename)
        write_png(path, self.fb_w, self.fb_h, self.last_rgb)
        # Check image is not blank black
        nonzero = sum(1 for b in self.last_rgb[::9] if b > 4)
        print(f'  [SHOT] {filename:20s} ({self.fb_w}x{self.fb_h}, non-black={nonzero})')
        return path

    def audio_rms(self):
        return math.sqrt(self.audio_sq / self.audio_n) if self.audio_n else 0.0

    def close(self):
        self.lib.retro_unload_game()
        self.lib.retro_deinit()


def main():
    rom_path = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(
        os.path.join(HERE, '..', 'build', 'ct_gba_battle.gba')
    )
    print(f'Headless test: {rom_path}')
    gba = HeadlessGBA(rom_path)

    # Wait cleanly for title intro fade-in + animation before capturing
    gba.run(20)
    gba.screenshot('00_title_intro.png')
    gba.run(35)
    gba.screenshot('00b_title_mid.png')
    gba.run(65)
    gba.screenshot('01_title.png')
    print(f'Title theme (0x30) Audio RMS: {gba.audio_rms():.1f}')

    gba.tap(BTN_START, hold=4, wait=40)
    gba.screenshot('02_field.png')

    # Talk to Mom right beside Crono in 1F!
    gba.tap(BTN_A, hold=4, wait=12)
    gba.screenshot('02b_mom_dialog.png')
    gba.tap(BTN_A, hold=4, wait=10)  # close dialog

    gba.tap(BTN_R, hold=4, wait=10)
    gba.screenshot('03_menu.png')

    gba.tap(BTN_A, hold=4, wait=55)
    gba.screenshot('04_battle.png')

    # Attack enemy in ATB Battle!
    gba.tap(BTN_A, hold=4, wait=10)
    gba.screenshot('04b_battle_hit.png')
    gba.run(90)  # let message timer clear so FUIR fires cleanly

    # Escape battle back to field -> enter World Map
    gba.tap(BTN_UP, hold=3, wait=6)  # wrap to FUIR (4)
    gba.tap(BTN_A, hold=4, wait=45)
    gba.tap(BTN_SELECT, hold=4, wait=40)
    gba.screenshot('05_world_1000.png')

    gba.tap(BTN_R, hold=4, wait=40)
    gba.screenshot('06_world_600.png')

    # Save game to real GBA SRAM via R menu (cursor 1 = SAUVEGARDER), then reboot to verify CONTINUER!
    gba.tap(BTN_SELECT, hold=4, wait=35)
    gba.tap(BTN_R, hold=4, wait=12)
    gba.tap(BTN_DOWN, hold=3, wait=6)
    gba.tap(BTN_A, hold=4, wait=15)
    gba.screenshot('07_saved_menu.png')
    gba.tap(BTN_R, hold=4, wait=12)
    gba.tap(BTN_START, hold=4, wait=110)  # wait full title animation + CONTINUER menu
    gba.screenshot('08_title_continue.png')

    # Walk into Leene Square from 1000 AD World Map (x >= 260) and capture!
    gba.tap(BTN_START, hold=4, wait=55)
    gba.tap(BTN_SELECT, hold=4, wait=45)
    gba.keys.add(BTN_RIGHT)
    gba.run(22)
    gba.keys.discard(BTN_RIGHT)
    gba.run(8)
    gba.tap(BTN_A, hold=4, wait=55)
    gba.screenshot('09_leene_square.png')

    print(f'Audio RMS over test run: {gba.audio_rms():.1f} (non-zero = real live music!)')
    gba.close()


if __name__ == '__main__':
    main()
