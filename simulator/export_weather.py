"""Export the actual weather renderer as a grayscale PNG for the manifest."""
import argparse
import ctypes
from pathlib import Path
import struct
import zlib

import weather_sample

HERE = Path(__file__).resolve().parent


def draw(data, view=0):
    weather_sample.validate(data)
    lib = ctypes.CDLL(str(HERE / "dashboard.dll"))
    fn = lib.draw_weather
    ip = ctypes.POINTER(ctypes.c_int)
    fn.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_longlong, ctypes.c_char_p,
                   ip, ip, ctypes.POINTER(ctypes.c_longlong), ip, ip, ip]
    fn.restype = ctypes.POINTER(ctypes.c_ubyte)
    current, today, times, hours, dates, days = weather_sample.renderer_values(data)
    ints = lambda values: (ctypes.c_int * len(values))(*values)
    ptr = fn(data["battery"], view, data["fetched"], data["location"].encode(), ints(current), ints(today),
             (ctypes.c_longlong * len(times))(*times), ints(hours), ints(dates), ints(days))
    packed = ctypes.string_at(ptr, 960 * 540 // 2)
    pixels = bytearray(960 * 540)
    pixels[0::2] = bytes((x & 15) * 17 for x in packed)
    pixels[1::2] = bytes((x >> 4) * 17 for x in packed)
    return bytes(pixels)


def png(pixels):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xffffffff)
    rows = b"".join(b"\0" + pixels[y*960:(y+1)*960] for y in range(540))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 960, 540, 8, 0, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--view", choices=("fresh", "offline", "unavailable"), default="fresh")
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(png(draw(weather_sample.DEFAULT, ("fresh", "offline", "unavailable").index(args.view))))
