"""Validate AWPK tables and image payloads for local asset builds."""
from __future__ import annotations

import hashlib
from pathlib import Path
import re
import struct

HEADER = struct.Struct('<4sII')
ENTRY = struct.Struct('<48sIII')
SAFE_NAME = re.compile(r'[A-Za-z0-9_][A-Za-z0-9_.-]{0,46}\Z')


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_archive(path: Path) -> tuple[bytes, list[dict]]:
    data = path.read_bytes()
    if len(data) < HEADER.size or len(data) > 512 * 1024 * 1024:
        raise ValueError('Invalid AWPK file size')
    magic, version, count = HEADER.unpack_from(data)
    if magic != b'AWPK' or version != 1 or not 0 < count <= 1024:
        raise ValueError('Only AWPK version 1 with a bounded image table is supported')
    cursor = HEADER.size + count * ENTRY.size
    if cursor > len(data):
        raise ValueError('Truncated AWPK table')
    rows, names = [], set()
    for index in range(count):
        raw_name, width, height, offset = ENTRY.unpack_from(data, HEADER.size + index * ENTRY.size)
        terminator = raw_name.find(b'\0')
        if terminator < 0 or any(raw_name[terminator:]):
            raise ValueError('Image name must be NUL terminated and padded')
        name = raw_name[:terminator].decode('ascii', errors='strict')
        if not SAFE_NAME.fullmatch(name) or name.casefold() in names:
            raise ValueError('Unsafe or duplicate AWPK image name')
        names.add(name.casefold())
        if not 0 < width <= 8192 or not 0 < height <= 8192:
            raise ValueError('Invalid AWPK dimensions')
        length = width * height * 4
        if offset != cursor or offset + length > len(data):
            raise ValueError('AWPK v1 must contain contiguous, nonoverlapping RGBA images')
        rows.append(dict(name=name, width=width, height=height, offset=offset,
                         length=length, rgbaSha256=digest(data[offset:offset + length])))
        cursor += length
    if cursor != len(data):
        raise ValueError('Unexpected trailing bytes in AWPK v1')
    return data, rows


