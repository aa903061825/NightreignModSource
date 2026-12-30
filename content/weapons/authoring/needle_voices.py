"""Limit simultaneous Needle Piercer voices to two per layer in cs_main.bnk."""
import argparse
import struct
from pathlib import Path

# Container ID, offset within its HIRC record, flags, current instance count.
LAYERS = {
    3210500274: (102, 20, 5),
    3210500267: (70, 0, 0),
    3210500268: (49, 23, 3),
    3210500258: (74, 4, 10),
    3210500260: (64, 4, 5),
}


def edit(data):
    start = 0
    while start + 8 <= len(data):
        tag, length = struct.unpack_from("<4sI", data, start)
        start += 8
        end = start + length
        if end > len(data):
            raise ValueError("Truncated sound bank")
        if tag == b"HIRC":
            break
        start = end
    else:
        raise ValueError("No HIRC section")

    count, = struct.unpack_from("<I", data, start)
    pos = start + 4
    seen = set()
    for _ in range(count):
        kind, size, item = struct.unpack_from("<BII", data, pos)
        following = pos + 5 + size
        if size < 4 or following > end:
            raise ValueError("Invalid HIRC record")
        if item in LAYERS:
            offset, flags, limit = LAYERS[item]
            at = pos + offset
            if (item in seen or kind != 5 or at + 4 > following or
                    data[at] != flags or struct.unpack_from("<H", data, at + 2)[0] != limit):
                raise ValueError(f"Unexpected layer layout for {item}")
            # Override the parent limit. Drop the newest voice when full.
            data[at] = (flags | 13) & ~2
            struct.pack_into("<H", data, at + 2, 2)
            seen.add(item)
        pos = following
    if pos != end or seen != LAYERS.keys():
        raise ValueError("Incomplete layer set")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    bank = edit(bytearray(args.input.read_bytes()))
    with args.output.open("xb") as output:
        output.write(bank)
