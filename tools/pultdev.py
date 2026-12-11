#!/usr/bin/env python3
"""Talk to Pult over USB (needs pyserial).

  pultdev.py info | irtest | quit
  pultdev.py key enter down ...       keys (enter esc up down left right tab space bs, or letters)
  pultdev.py send P,NEC,4,8           send a signal with the IR LED
  pultdev.py shot OUT.png             screenshot of the device screen

"""
import glob, sys, time, zlib, struct
import serial


def open_port():
    ports = sorted(glob.glob("/dev/ttyACM*"))
    if not ports:
        sys.exit("Cardputer not found on USB")
    s = serial.Serial(ports[0], 115200, timeout=3)
    time.sleep(0.1)
    s.reset_input_buffer()
    return s


def line(s):
    l = s.readline()
    if not l:
        sys.exit("no answer (is Pult running?)")
    return l.decode(errors="replace").strip()


def png(path, w, h, raw):
    rows = b""
    for y in range(h):
        rows += b"\0"
        for x in range(w):
            v = (raw[(y * w + x) * 2] << 8) | raw[(y * w + x) * 2 + 1]
            r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
            rows += bytes(((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)))
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    s = open_port()
    op, args = sys.argv[1], sys.argv[2:]
    if op == "shot":
        s.write(b"shot\n")
        hdr = line(s).split()
        if hdr[0] != "SHOT":
            sys.exit(" ".join(hdr))
        w, h, n = map(int, hdr[1:4])
        raw = b""
        while len(raw) < n:
            c = s.read(n - len(raw))
            if not c:
                sys.exit("screenshot cut short")
            raw += c
        png(args[0] if args else "shot.png", w, h, raw)
    else:
        s.write((" ".join([op] + args) + "\n").encode())
        print(line(s))
        # some commands answer with several lines
        s.timeout = 1.5
        while True:
            try:
                l = s.readline()
            except serial.SerialException:  # the app went away (quit)
                break
            if not l:
                break
            print(l.decode(errors="replace").rstrip())


if __name__ == "__main__":
    main()
