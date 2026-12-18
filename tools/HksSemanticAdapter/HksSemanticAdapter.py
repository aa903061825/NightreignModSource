#!/usr/bin/env python3
"""Fail-closed, path-driven Nightreign HKS semantic-gap adapter.

This is a small structural Lua 5.1/HKS v14 parser. It does not decompile HKS,
compile source, or copy an external implementation. It records the complete
recursive binary structure and refuses semantic replay/merge when
cross-representation identity is not proven.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable


ADAPTER_VERSION = "0.3.1"
SUPPORTED_GAME_VERSION = "1.3.3.0"
HKS_MAGIC = b"\x1bLua"
HKS_VERSION = 0x51
HKS_FORMAT = 0x0E
HKS_ROOT_OFFSET = 0xEE
HKS_FOOTER_LENGTH = 12
MAX_COUNT = 1_000_000
MAX_RECURSION = 100_000
MAX_PHI_OPTIONS = 32

OPCODE_NAMES = (
    "GETFIELD", "TEST", "CALL_I", "CALL_C", "EQ", "EQ_BK",
    "GETGLOBAL", "MOVE", "SELF", "RETURN", "GETTABLE_S",
    "GETTABLE_N", "GETTABLE", "LOADBOOL", "TFORLOOP", "SETFIELD",
    "SETTABLE_S", "SETTABLE_S_BK", "SETTABLE_N", "SETTABLE_N_BK",
    "SETTABLE", "SETTABLE_BK", "TAILCALL_I", "TAILCALL_C",
    "TAILCALL_M", "LOADK", "LOADNIL", "SETGLOBAL", "JMP", "CALL_M",
    "CALL", "INTRINSIC_INDEX", "INTRINSIC_NEWINDEX", "INTRINSIC_SELF",
    "INTRINSIC_INDEX_LITERAL", "INTRINSIC_NEWINDEX_LITERAL",
    "INTRINSIC_SELF_LITERAL", "TAILCALL", "GETUPVAL", "SETUPVAL",
    "ADD", "ADD_BK", "SUB", "SUB_BK", "MUL", "MUL_BK", "DIV",
    "DIV_BK", "MOD", "MOD_BK", "POW", "POW_BK", "NEWTABLE", "UNM",
    "NOT", "LEN", "LT", "LT_BK", "LE", "LE_BK", "CONCAT", "TESTSET",
    "FORPREP", "FORLOOP", "SETLIST", "CLOSE", "CLOSURE", "VARARG",
    "TAILCALL_I_R1", "CALL_I_R1", "SETUPVAL_R1", "TEST_R1", "NOT_R1",
    "GETFIELD_R1", "SETFIELD_R1", "NEWSTRUCT", "DATA", "SETSLOTN",
    "SETSLOTI", "SETSLOT", "SETSLOTS", "SETSLOTMT", "CHECKTYPE",
    "CHECKTYPES", "GETSLOT", "GETSLOTMT", "SELFSLOT", "SELFSLOTMT",
    "GETFIELD_MM", "CHECKTYPE_D", "GETSLOT_D", "GETGLOBAL_MEM",
)
CALL_OPCODES = {
    "CALL_I", "CALL_C", "TAILCALL_I", "TAILCALL_C", "TAILCALL_M",
    "CALL_M", "CALL", "TAILCALL_I_R1", "CALL_I_R1", "TAILCALL",
}
DISPATCH_CALLEES = {
    "env", "act", "state", "dispatch", "goto", "InvokeEvent",
    "ExecEvent", "ExecEventSync", "ExecEventNoReset",
}
SOURCE_KEYWORDS = {
    "and", "break", "do", "else", "elseif", "end", "false", "for",
    "function", "if", "in", "local", "nil", "not", "or", "repeat",
    "return", "then", "true", "until", "while",
}
BLOCK_OPENERS = {"function", "if", "for", "while", "do", "repeat"}


class ParseFailure(Exception):
    def __init__(self, offset: int, expected: str, observed: bytes, message: str):
        super().__init__(message)
        self.offset = int(offset)
        self.expected = expected
        self.observed = observed
        self.message = message

    def as_dict(self) -> dict[str, Any]:
        return {
            "offset": self.offset,
            "offsetHex": f"0x{self.offset:X}",
            "expected": self.expected,
            "observedHex": self.observed.hex(" "),
            "message": self.message,
        }


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def bounded_bytes(data: bytes, offset: int, size: int = 48) -> bytes:
    return data[max(0, offset - 8):min(len(data), offset + size)]


def json_safe_float(value: float, raw: bytes) -> Any:
    if math.isfinite(value):
        return value
    return {"nonFinite": str(value), "rawHex": raw.hex(" ")}


class BigEndianReader:
    def __init__(self, data: bytes):
        self.data = data
        self.pos = 0

    @property
    def remaining(self) -> int:
        return len(self.data) - self.pos

    def _need(self, size: int, expected: str) -> None:
        if size < 0 or self.pos + size > len(self.data):
            raise ParseFailure(
                self.pos,
                expected,
                bounded_bytes(self.data, self.pos),
                f"Field of {size} bytes exceeds file length {len(self.data)}.",
            )

    def read_bytes(self, size: int, expected: str) -> bytes:
        self._need(size, expected)
        start = self.pos
        self.pos += size
        return self.data[start:self.pos]

    def read_u8(self, expected: str) -> int:
        return self.read_bytes(1, expected)[0]

    def read_i32(self, expected: str) -> int:
        return struct.unpack(">i", self.read_bytes(4, expected))[0]

    def read_u32(self, expected: str) -> int:
        return struct.unpack(">I", self.read_bytes(4, expected))[0]

    def read_u64(self, expected: str) -> int:
        return struct.unpack(">Q", self.read_bytes(8, expected))[0]

    def read_float(self, size: int, expected: str) -> tuple[float, bytes]:
        raw = self.read_bytes(size, expected)
        if size == 4:
            return struct.unpack(">f", raw)[0], raw
        if size == 8:
            return struct.unpack(">d", raw)[0], raw
        raise ParseFailure(
            self.pos - len(raw),
            "LuaNumberSize 4 or 8",
            raw,
            f"Unsupported LuaNumberSize {size}.",
        )

    def pad(self, alignment: int) -> dict[str, Any]:
        target = (self.pos + alignment - 1) // alignment * alignment
        raw = self.read_bytes(target - self.pos, f"{alignment}-byte alignment padding")
        return {
            "offset": target - len(raw),
            "length": len(raw),
            "hex": raw.hex(" "),
            "nextOffset": target,
        }

    def read_count(self, name: str, minimum_bytes: int = 1) -> int:
        offset = self.pos
        value = self.read_i32(name)
        if value < 0:
            raise ParseFailure(
                offset,
                f"non-negative bounded {name}",
                bounded_bytes(self.data, offset),
                f"{name} is negative ({value}).",
            )
        if value > MAX_COUNT or value > len(self.data):
            raise ParseFailure(
                offset,
                f"{name} <= {min(MAX_COUNT, len(self.data))}",
                bounded_bytes(self.data, offset),
                f"{name} is unbounded or implausible ({value}).",
            )
        if minimum_bytes > 0 and value > self.remaining // minimum_bytes:
            raise ParseFailure(
                offset,
                f"{name} entries bounded by remaining bytes",
                bounded_bytes(self.data, offset),
                f"{name}={value} cannot fit in {self.remaining} remaining bytes.",
            )
        return value

    def read_lua_string(self, field: str, size_minus_one: bool = True) -> dict[str, Any]:
        start = self.pos
        length = self.read_u64(f"{field} UTF-8 length")
        if length == 0:
            return {
                "value": None,
                "lengthField": 0,
                "sizeMinusOneArgument": size_minus_one,
                "offset": start,
                "contentOffset": None,
                "terminatorOffset": None,
                "rawHex": self.data[start:self.pos].hex(" "),
            }
        if length > len(self.data) or length - 1 > self.remaining - 1:
            raise ParseFailure(
                start,
                f"{field} UTF-8 string length bounded by file",
                bounded_bytes(self.data, start),
                f"{field} length {length} cannot fit in the remaining bytes.",
            )
        content_offset = self.pos
        payload = self.read_bytes(int(length - 1), f"{field} UTF-8 payload")
        terminator_offset = self.pos
        terminator = self.read_u8(f"{field} NUL terminator")
        if terminator != 0:
            raise ParseFailure(
                terminator_offset,
                f"{field} NUL terminator",
                bounded_bytes(self.data, terminator_offset),
                f"{field} terminator is 0x{terminator:02X}, not zero.",
            )
        try:
            value = payload.decode("utf-8", errors="strict")
        except UnicodeDecodeError as exc:
            raise ParseFailure(
                content_offset + exc.start,
                f"{field} valid UTF-8",
                bounded_bytes(self.data, content_offset + exc.start),
                f"{field} contains invalid UTF-8: {exc.reason}.",
            ) from exc
        return {
            "value": value,
            "lengthField": length,
            "sizeMinusOneArgument": size_minus_one,
            "offset": start,
            "contentOffset": content_offset,
            "terminatorOffset": terminator_offset,
            "rawHex": self.data[start:self.pos].hex(" "),
        }


def decode_instruction(word: int) -> dict[str, Any]:
    opcode = (word & 0xFF000000) >> 25
    a = word & 0xFF
    c = (word & 0x1FF00) >> 8
    b = (word & 0x1FE0000) >> 17
    bx = (word & 0x1FFFF00) >> 8
    opcode_name = OPCODE_NAMES[opcode] if opcode < len(OPCODE_NAMES) else f"OP_{opcode}"
    jump_offset = None
    if opcode_name in {"JMP", "FORPREP", "FORLOOP", "TFORLOOP"}:
        # HKS LuaQ keeps Bx unsigned in the decoded operand.  JumpOffset in
        # the local HKS format applies a signed 16-bit interpretation when a
        # control-flow target is requested; this is intentionally separate
        # from Lua 5.1's sBx bias and from the published Bx field.
        signed16 = bx & 0xFFFF
        jump_offset = signed16 - 0x10000 if signed16 & 0x8000 else signed16
    return {
        "word": word,
        "wordHex": f"{word:08X}",
        "opcode": opcode,
        "opcodeName": opcode_name,
        "A": a,
        "B": b,
        "C": c,
        "Bx": bx,
        # HksDecompiler keeps Bx as an unsigned int and applies its own
        # 16-bit sign logic only when resolving a jump. Do not publish the
        # Lua 5.1 bias here; this adapter has not proven JumpOffset semantics.
        "sBx": None,
        "sBxStatus": "UNVERIFIED_HKS_JUMPOFFSET",
        "jumpOffset": jump_offset,
    }


class HksCompiledParser:
    def __init__(self, data: bytes, requested_version: str):
        self.data = data
        self.requested_version = requested_version
        self.reader = BigEndianReader(data)
        self.function_count = 0
        self.max_functions = min(MAX_COUNT, max(1, len(data) // 8))

    def parse_header(self) -> dict[str, Any]:
        start = self.reader.pos
        magic = self.reader.read_bytes(4, "HKS magic 1B 4C 75 61")
        version = self.reader.read_u8("HKS Lua version 0x51")
        format_byte = self.reader.read_u8("HKS format byte 0x0E")
        endian = self.reader.read_u8("HKS endian marker")
        int_size = self.reader.read_u8("HKS int size")
        long_size = self.reader.read_u8("HKS long size")
        instruction_size = self.reader.read_u8("HKS instruction size")
        number_size = self.reader.read_u8("HKS LuaNumberSize")
        is_integral = self.reader.read_u8("HKS integral marker")
        if magic != HKS_MAGIC:
            raise ParseFailure(
                start,
                "HKS magic 1B 4C 75 61",
                magic,
                "The input does not have the HKS LuaFile magic.",
            )
        if version != HKS_VERSION or format_byte != HKS_FORMAT:
            raise ParseFailure(
                start + 4,
                "HKS header Version 0x51 followed by format 0x0E",
                self.data[start:start + 6],
                f"Observed version 0x{version:02X}, format 0x{format_byte:02X}.",
            )
        if int_size != 4 or long_size != 8 or instruction_size != 4:
            raise ParseFailure(
                start + 6,
                "HKS int=4, long=8, instruction=4",
                self.data[start + 6:start + 12],
                "The local LuaFile HKS field sizes are not satisfied.",
            )
        if number_size not in (4, 8):
            raise ParseFailure(
                start + 10,
                "HKS LuaNumberSize 4 or 8",
                self.data[start + 10:start + 11],
                f"Unsupported LuaNumberSize {number_size}.",
            )
        if HKS_ROOT_OFFSET > len(self.data):
            raise ParseFailure(
                HKS_ROOT_OFFSET,
                "file containing fixed HKS root offset 0xEE",
                bounded_bytes(self.data, HKS_ROOT_OFFSET),
                "The file ends before the HKS MainFunction root.",
            )
        self.reader.pos = HKS_ROOT_OFFSET
        return {
            "magicHex": magic.hex(" "),
            "versionByte": version,
            "formatByte": format_byte,
            "endiannessField": endian,
            "readerEndianness": "big",
            "intSize": int_size,
            "longSize": long_size,
            "instructionSize": instruction_size,
            "luaNumberSize": number_size,
            "isIntegral": is_integral,
            "rootOffset": HKS_ROOT_OFFSET,
            "preRootLength": HKS_ROOT_OFFSET - 12,
            "preRootSha256": sha256_bytes(self.data[12:HKS_ROOT_OFFSET]),
        }

    def _constant(self, index: int, number_size: int) -> dict[str, Any]:
        start = self.reader.pos
        type_id = self.reader.read_u8(f"constant {index} type")
        result: dict[str, Any] = {
            "index": index,
            "offset": start,
            "typeId": type_id,
        }
        if type_id == 0:
            result["type"] = "nil"
        elif type_id == 1:
            bool_offset = self.reader.pos
            value = self.reader.read_u8(f"constant {index} boolean")
            if value not in (0, 1):
                raise ParseFailure(
                    bool_offset,
                    f"constant {index} boolean byte 0 or 1",
                    bounded_bytes(self.data, bool_offset),
                    f"Observed boolean byte 0x{value:02X}.",
                )
            result["type"] = "boolean"
            result["value"] = bool(value)
            result["rawValueHex"] = f"{value:02X}"
        elif type_id == 3:
            value, raw = self.reader.read_float(number_size, f"constant {index} Lua number")
            result["type"] = "number"
            result["value"] = json_safe_float(value, raw)
            result["rawValueHex"] = raw.hex(" ")
        elif type_id == 4:
            string_info = self.reader.read_lua_string(f"constant {index} Lua string")
            result["type"] = "string"
            result["string"] = string_info
            result["value"] = string_info["value"]
        else:
            raise ParseFailure(
                start,
                f"constant {index} type byte 0, 1, 3, or 4",
                bounded_bytes(self.data, start),
                f"Unsupported HKS constant type {type_id}.",
            )
        result["endOffset"] = self.reader.pos
        result["rawSha256"] = sha256_bytes(self.data[start:self.reader.pos])
        return result

    def parse_function(self, parent_id: int | None, depth: int, number_size: int) -> dict[str, Any]:
        if depth > MAX_RECURSION:
            raise ParseFailure(
                self.reader.pos,
                f"recursive HKS function depth <= {MAX_RECURSION}",
                bounded_bytes(self.data, self.reader.pos),
                "Function recursion exceeded the adapter bound.",
            )
        if self.function_count >= self.max_functions:
            raise ParseFailure(
                self.reader.pos,
                f"function count <= {self.max_functions}",
                bounded_bytes(self.data, self.reader.pos),
                "Function count exceeded the file-size-derived adapter bound.",
            )
        function_id = self.function_count
        self.function_count += 1
        start = self.reader.pos
        unknown0 = self.reader.read_i32(f"function {function_id} unk0")
        num_params = self.reader.read_u32(f"function {function_id} NumParams")
        unknown_byte = self.reader.read_u8(f"function {function_id} unk byte")
        num_slots = self.reader.read_u32(f"function {function_id} NumSlots")
        unknown1 = self.reader.read_u32(f"function {function_id} unk1")
        bytecode_count = self.reader.read_count(f"function {function_id} bytecodeCount", 4)
        padding = self.reader.pad(4)
        bytecode_offset = self.reader.pos
        words: list[dict[str, Any]] = []
        for index in range(bytecode_count):
            word_offset = self.reader.pos
            word = self.reader.read_u32(f"function {function_id} bytecode word {index}")
            decoded = decode_instruction(word)
            decoded["offset"] = word_offset
            decoded["index"] = index
            words.append(decoded)
        constants_count = self.reader.read_count(f"function {function_id} constantsCount", 1)
        constants = [self._constant(index, number_size) for index in range(constants_count)]
        unknown_after_constants0 = self.reader.read_i32(f"function {function_id} unk after constants 0")
        unknown_after_constants1 = self.reader.read_i32(f"function {function_id} unk after constants 1")
        local_count = self.reader.read_count(f"function {function_id} LocalVarsCount", 16)
        upvalue_count = self.reader.read_count(f"function {function_id} UpValuesCount", 8)
        line_begin = self.reader.read_i32(f"function {function_id} lineBegin")
        line_end = self.reader.read_i32(f"function {function_id} lineEnd")
        path_info = self.reader.read_lua_string(f"function {function_id} Path")
        name_info = self.reader.read_lua_string(f"function {function_id} Name")
        line_table_offset = self.reader.pos
        line_table = [
            self.reader.read_i32(f"function {function_id} line table {index}")
            for index in range(bytecode_count)
        ]
        locals_info: list[dict[str, Any]] = []
        for index in range(local_count):
            local_offset = self.reader.pos
            local_name = self.reader.read_lua_string(
                f"function {function_id} local {index} name",
                size_minus_one=False,
            )
            local_start = self.reader.read_i32(f"function {function_id} local {index} start")
            local_end = self.reader.read_i32(f"function {function_id} local {index} end")
            locals_info.append({
                "index": index,
                "offset": local_offset,
                "name": local_name,
                "start": local_start,
                "end": local_end,
                "endOffset": self.reader.pos,
            })
        upvalue_names = [
            self.reader.read_lua_string(
                f"function {function_id} upvalue {index} name",
                size_minus_one=True,
            )
            for index in range(upvalue_count)
        ]
        child_count = self.reader.read_count(f"function {function_id} funcCount", 1)
        children = [
            self.parse_function(function_id, depth + 1, number_size)
            for _ in range(child_count)
        ]
        end = self.reader.pos
        return {
            "functionId": function_id,
            "parentFunctionId": parent_id,
            "depth": depth,
            "offset": start,
            "endOffset": end,
            "sizeBytes": end - start,
            "fixed": {
                "unk0": unknown0,
                "numParams": num_params,
                "unkByte": unknown_byte,
                "numSlots": num_slots,
                "unk1": unknown1,
                "bytecodeCount": bytecode_count,
                "padding": padding,
                "constantsCount": constants_count,
                "unkAfterConstants": [
                    unknown_after_constants0,
                    unknown_after_constants1,
                ],
                "localVarsCount": local_count,
                "upValuesCount": upvalue_count,
                "lineBegin": line_begin,
                "lineEnd": line_end,
            },
            "bytecode": {
                "offset": bytecode_offset,
                "count": bytecode_count,
                "instructions": words,
            },
            "constants": constants,
            "path": path_info,
            "name": name_info,
            "lineTable": {
                "offset": line_table_offset,
                "count": len(line_table),
                "values": line_table,
            },
            "locals": locals_info,
            "upvalueNames": upvalue_names,
            "funcCount": child_count,
            "children": children,
        }

    def parse_footer(self) -> dict[str, Any]:
        if self.reader.remaining != HKS_FOOTER_LENGTH:
            raise ParseFailure(
                self.reader.pos,
                "exact 12-byte HKS footer after recursive functions",
                bounded_bytes(self.data, self.reader.pos),
                f"Observed {self.reader.remaining} trailing bytes instead of 12.",
            )
        offset = self.reader.pos
        version = self.reader.read_u32("HKS footer big-endian u32 1")
        zeros = self.reader.read_bytes(8, "HKS footer eight zero bytes")
        if version != 1 or zeros != b"\0" * 8:
            raise ParseFailure(
                offset,
                "HKS footer 00 00 00 01 followed by eight zero bytes",
                self.data[offset:offset + HKS_FOOTER_LENGTH],
                "The fixed local footer does not match.",
            )
        return {
            "offset": offset,
            "length": HKS_FOOTER_LENGTH,
            "version": version,
            "zerosHex": zeros.hex(" "),
            "rawHex": self.data[offset:self.reader.pos].hex(" "),
            "endOffset": self.reader.pos,
        }

    def parse(self) -> tuple[dict[str, Any], dict[str, Any], dict[str, Any], dict[str, Any]]:
        header = self.parse_header()
        root = self.parse_function(None, 0, header["luaNumberSize"])
        footer = self.parse_footer()
        if self.reader.pos != len(self.data):
            raise ParseFailure(
                self.reader.pos,
                "HKS stream ending exactly at EOF after footer",
                bounded_bytes(self.data, self.reader.pos),
                f"Parser stopped with {len(self.data) - self.reader.pos} trailing bytes.",
            )
        semantic = compiled_semantic_ir(root)
        semantic["parserFunctionCount"] = self.function_count
        semantic["replayReady"] = False
        semantic["replayBlocker"] = (
            "Function prototypes and instruction-level call records are mapped, "
            "but callee/data-flow/state identity across compiled V and source "
            "requires a version-matched AST/decompiler or equivalent proof."
        )
        root["functionCount"] = self.function_count
        root["maxDepth"] = max(function["depth"] for function in flatten_functions(root))
        return header, root, semantic, footer


def flatten_functions(function: dict[str, Any]) -> Iterable[dict[str, Any]]:
    yield function
    for child in function.get("children", []):
        yield from flatten_functions(child)


def named_function_summary(functions: list[dict[str, Any]]) -> dict[str, Any]:
    root = next((item for item in functions if item.get("parentFunctionId") is None), None)
    children = [item for item in functions if item.get("parentFunctionId") is not None]
    named = [item for item in children if item.get("name")]
    by_name: dict[str, list[int]] = {}
    for item in named:
        by_name.setdefault(item["name"], []).append(item["id"])
    return {
        "rootExcludedFromNamedCounts": True,
        "rootFunctionId": root["id"] if root else None,
        "rootName": root["name"] if root else None,
        "childFunctionRecords": len(children),
        "namedFunctionRecords": len(named),
        "unnamedChildFunctionRecords": len(children) - len(named),
        "uniqueNamedFunctions": len(by_name),
        "duplicateNamedFunctions": {
            name: ids for name, ids in sorted(by_name.items()) if len(ids) > 1
        },
    }


PROVENANCE_BRANCH_OPCODES = {
    "TEST", "TEST_R1", "EQ", "EQ_BK", "LT", "LT_BK", "LE", "LE_BK",
    "JMP", "FORPREP", "FORLOOP", "TFORLOOP", "TESTSET",
}
PROVENANCE_NO_DEST_OPCODES = {
    "DATA", "JMP", "RETURN", "CLOSE", "SETFIELD", "SETTABLE_S",
    "SETTABLE_S_BK", "SETTABLE_N", "SETTABLE_N_BK", "SETTABLE",
    "SETTABLE_BK", "SETGLOBAL", "SETUPVAL", "SETSLOTN", "SETSLOTI",
    "SETSLOT", "SETSLOTS", "SETSLOTMT", "VARARG",
}


ARITHMETIC_OPCODES = {
    "ADD", "ADD_BK", "SUB", "SUB_BK", "MUL", "MUL_BK", "DIV", "DIV_BK",
    "MOD", "MOD_BK", "POW", "POW_BK", "CONCAT", "LT", "LT_BK", "LE", "LE_BK",
    "EQ", "EQ_BK",
}


def compiled_operand_origin(
    function: dict[str, Any],
    registers: dict[int, dict[str, Any]],
    index: int,
) -> dict[str, Any] | None:
    """Resolve an HKS RK-style register/constant operand when bounded."""
    if index >= 0x100:
        constant_index = index - 0x100
        return {
            "kind": "constant",
            "value": function_constant_value(function, constant_index),
            "constantIndex": constant_index,
        }
    return registers.get(index)


def compiled_expression_origin(
    function: dict[str, Any],
    registers: dict[int, dict[str, Any]],
    instruction: dict[str, Any],
) -> dict[str, Any] | None:
    opcode = instruction["opcodeName"]
    if opcode == "LOADBOOL":
        return {"kind": "constant", "value": bool(instruction["B"]), "literalOpcode": opcode}
    if opcode == "LOADNIL":
        return {"kind": "constant", "value": None, "literalOpcode": opcode}
    if opcode in {"UNM", "NOT", "LEN"}:
        operand = registers.get(instruction["B"])
        return {"kind": "expression", "op": opcode, "args": [operand]} if operand else None
    if opcode in ARITHMETIC_OPCODES:
        if opcode.endswith("_BK"):
            left = {
                "kind": "constant",
                "value": function_constant_value(function, instruction["B"]),
                "constantIndex": instruction["B"],
            }
            right = compiled_operand_origin(function, registers, instruction["C"])
        else:
            left = compiled_operand_origin(function, registers, instruction["B"])
            right = compiled_operand_origin(function, registers, instruction["C"])
        if left is None or right is None:
            return None
        return {"kind": "expression", "op": opcode, "args": [left, right]}
    return None
STATE_HANDLER_RE = re.compile(
    r"_(?:onActivate|onDeactivate|onUpdate|onGenerate|onStart|onEnd|onLoop|onInit)$"
)


def function_constant_value(function: dict[str, Any], index: int) -> Any:
    constants = function.get("constants", [])
    if index < 0 or index >= len(constants):
        return None
    item = constants[index]
    return item.get("value")


def string_constant(function: dict[str, Any], *indices: int) -> str | None:
    for index in indices:
        value = function_constant_value(function, index)
        if isinstance(value, str):
            return value
    return None


def origin_label(origin: dict[str, Any] | None) -> str | None:
    if not origin:
        return None
    if origin.get("kind") == "table" and origin.get("name"):
        return str(origin["name"])
    if origin.get("kind") in {"global", "field", "upvalue", "closure", "parameter", "loop-index", "vararg"}:
        name = origin.get("name")
        return str(name) if name else None
    if origin.get("kind") in {"call-expression", "call-result", "function-ref"}:
        name = origin.get("callee") or origin.get("name")
        return str(name) if name else None
    if origin.get("kind") == "phi":
        options = origin.get("options", [])
        labels = [origin_label(item) for item in options if isinstance(item, dict)]
        if labels and all(label is not None and label == labels[0] for label in labels):
            return labels[0]
    return None


def origin_container_label(origin: dict[str, Any] | None) -> str | None:
    """Return a stable container identity without flattening table values."""
    label = origin_label(origin)
    if label is not None:
        return label
    if isinstance(origin, dict) and origin.get("kind") == "table":
        function_id = origin.get("functionId")
        constructed_at = origin.get("constructedAt")
        if function_id is not None and constructed_at is not None:
            return f"<table:{function_id}:{constructed_at}>"
    return None


def _normalize_canonical_value(value: Any) -> Any:
    """Normalize representation-neutral literal/expression spelling.

    LuaQ emits unary numeric negation as a folded number in several 1.3.3.0
    constants, while the corresponding source writes ``-1`` as a unary AST.
    Folding only this bounded numeric case preserves the distinction between
    a literal and an unproven expression.
    """
    if isinstance(value, float) and math.isfinite(value) and value.is_integer():
        return int(value)
    if isinstance(value, list):
        return [_normalize_canonical_value(item) for item in value]
    if not isinstance(value, dict):
        return value
    normalized = {
        str(key): _normalize_canonical_value(item)
        for key, item in value.items()
    }
    if normalized.get("kind") == "expression":
        op = normalized.get("op")
        if op == "UNM":
            op = "-"
            normalized["op"] = op
        args = normalized.get("args")
        if op == "-" and isinstance(args, list) and len(args) == 1:
            operand = args[0]
            if isinstance(operand, dict) and operand.get("kind") == "literal":
                numeric = operand.get("value")
                if isinstance(numeric, (int, float)) and not isinstance(numeric, bool):
                    return {"kind": "literal", "value": -numeric}
    return normalized


def origin_value(origin: dict[str, Any] | None) -> dict[str, Any] | None:
    """Return a representation-neutral value for bounded provenance.

    Literal constants and source identifiers are deliberately distinct.  A
    compiled GETGLOBAL_MEM('GUARD_DEF0') therefore matches a source symbol
    GUARD_DEF0, while a compiled LOADK('GUARD_DEF0') remains a literal string.
    Tables are only emitted when every element has a bounded value.
    """
    if not isinstance(origin, dict):
        return None
    kind = origin.get("kind")
    if kind == "constant":
        return _normalize_canonical_value({"kind": "literal", "value": origin.get("value")})
    if kind in {"global", "field", "upvalue", "closure", "parameter", "loop-index", "vararg"}:
        name = origin_label(origin)
        return {"kind": "symbol", "name": name} if name else None
    if kind == "function-ref":
        name = origin_label(origin)
        if name:
            return {"kind": "function-ref", "name": name}
        if origin.get("bodyTokenHash"):
            return {"kind": "function-ref", "bodyTokenHash": origin["bodyTokenHash"]}
        if origin.get("compiledFunctionId") is not None:
            return {
                "kind": "function-ref",
                "compiledFunctionId": origin["compiledFunctionId"],
                "childIndex": origin.get("childIndex"),
            }
        return None
    if kind == "phi":
        options = origin.get("options", [])
        if not isinstance(options, list) or not options:
            return None
        values = [origin_value(item) for item in options]
        if any(item is None for item in values):
            return None
        unique: list[dict[str, Any]] = []
        seen: set[str] = set()
        for value in values:
            signature = json.dumps(value, ensure_ascii=False, sort_keys=True, allow_nan=False)
            if signature not in seen:
                seen.add(signature)
                unique.append(value)
        return _normalize_canonical_value({"kind": "phi", "options": unique})
    if kind == "call-result":
        callee = origin.get("callee")
        result_index = origin.get("resultIndex")
        if not callee or not isinstance(result_index, int):
            return None
        return {
            "kind": "expression",
            "op": "call-result",
            "callee": callee,
            "resultIndex": result_index,
        }
    if kind == "call-expression":
        callee = origin.get("callee")
        args = origin.get("args", [])
        if not callee or not isinstance(args, list):
            return None
        values = [origin_value(item) for item in args]
        if any(item is None for item in values):
            return None
        return _normalize_canonical_value({"kind": "expression", "op": "call", "callee": callee, "args": values})
    if kind == "expression":
        args = origin.get("args", [])
        if not isinstance(args, list):
            return None
        values = [origin_value(item) for item in args]
        if any(item is None for item in values):
            return None
        value: dict[str, Any] = {"kind": "expression", "op": origin.get("op"), "args": values}
        if "key" in origin:
            key = origin_value(origin.get("key"))
            if key is None:
                return None
            value["key"] = key
        return _normalize_canonical_value(value)
    if kind == "global-bindings":
        entries = origin.get("entries", {})
        if not isinstance(entries, dict):
            return None
        canonical = {}
        for name, value_origin in sorted(entries.items()):
            value = origin_value(value_origin)
            if value is None:
                return None
            canonical[str(name)] = value
        return _normalize_canonical_value({"kind": "global-bindings", "entries": canonical})
    if kind == "table":
        elements = origin.get("elements")
        if not isinstance(elements, list):
            return None
        values = [origin_value(item) for item in elements]
        if any(item is None for item in values):
            return None
        entries = origin.get("entries", [])
        if not isinstance(entries, list):
            return None
        canonical_entries = []
        for entry in entries:
            if not isinstance(entry, dict):
                return None
            key = origin_value(entry.get("key"))
            value = origin_value(entry.get("value"))
            if key is None or value is None:
                return None
            canonical_entries.append({"key": key, "value": value})
        return _normalize_canonical_value({"kind": "table", "elements": values, "entries": canonical_entries})
    return None


def origin_is_proven(origin: dict[str, Any] | None) -> bool:
    return origin_value(origin) is not None


def initial_parameter_registers(function: dict[str, Any]) -> dict[int, dict[str, Any]]:
    """Seed the entry lattice with the function's named parameter slots."""
    count = int(function.get("fixed", {}).get("numParams", 0))
    locals_info = function.get("locals", [])
    result: dict[int, dict[str, Any]] = {}
    for index in range(count):
        name = None
        if index < len(locals_info):
            name = locals_info[index].get("name", {}).get("value")
        result[index] = {
            "kind": "parameter",
            "name": name or f"arg{index}",
            "parameterIndex": index,
        }
    return result


GLOBAL_BINDINGS_REGISTER = -1


def global_binding_origin(
    registers: dict[int, dict[str, Any]],
    name: str | None,
) -> dict[str, Any] | None:
    if not name:
        return None
    container = registers.get(GLOBAL_BINDINGS_REGISTER)
    if not isinstance(container, dict) or container.get("kind") != "global-bindings":
        return None
    entries = container.get("entries", {})
    value = entries.get(name) if isinstance(entries, dict) else None
    return value if isinstance(value, dict) else None


def set_global_binding(
    registers: dict[int, dict[str, Any]],
    name: str | None,
    origin: dict[str, Any] | None,
) -> None:
    if not name or not isinstance(origin, dict):
        return
    current = registers.get(GLOBAL_BINDINGS_REGISTER)
    entries = dict(current.get("entries", {})) if isinstance(current, dict) else {}
    entries[name] = origin
    registers[GLOBAL_BINDINGS_REGISTER] = {"kind": "global-bindings", "entries": entries}


def update_global_binding_from_container(
    registers: dict[int, dict[str, Any]],
    container: dict[str, Any] | None,
    updated: dict[str, Any] | None,
) -> None:
    if not isinstance(container, dict) or not isinstance(updated, dict):
        return
    name = container.get("name")
    if name:
        set_global_binding(registers, str(name), updated)


def _compiled_function_provenance_linear(
    function: dict[str, Any],
    initial_registers: dict[int, dict[str, Any]] | None = None,
    instruction_indices: Iterable[int] | None = None,
    suppress_control_flow_events: bool = True,
) -> dict[str, Any]:
    registers: dict[int, dict[str, Any]] = dict(initial_registers or {})
    assignments: list[dict[str, Any]] = []
    calls: list[dict[str, Any]] = []
    unresolved_reasons: list[dict[str, Any]] = []
    children = function.get("children", [])

    def set_register(register: int, origin: dict[str, Any], instruction: dict[str, Any]) -> None:
        registers[register] = origin
        assignments.append({
            "instructionIndex": instruction["index"],
            "instructionOffset": instruction["offset"],
            "line": function["lineTable"]["values"][instruction["index"]],
            "targetRegister": register,
            "operation": instruction["opcodeName"],
            "origin": origin,
        })

    def unknown(register: int, instruction: dict[str, Any], reason: str) -> None:
        registers.pop(register, None)
        unresolved_reasons.append({
            "instructionIndex": instruction["index"],
            "instructionOffset": instruction["offset"],
            "line": function["lineTable"]["values"][instruction["index"]],
            "functionId": function["functionId"],
            "functionName": function["name"]["value"],
            "opcode": instruction["opcode"],
            "opcodeName": instruction["opcodeName"],
            "register": register,
            "reason": reason,
        })

    def add_table_entry(
        table: dict[str, Any] | None,
        key: dict[str, Any] | None,
        value: dict[str, Any] | None,
        instruction: dict[str, Any],
    ) -> dict[str, Any] | None:
        if not table or key is None or value is None or origin_value(table) is None:
            return None
        if table.get("kind") != "table":
            table = {
                "kind": "table",
                "name": origin_label(table),
                "proxyOrigin": table,
                "elements": [],
                "entries": [],
                "functionId": function["functionId"],
                "constructedAt": instruction["index"],
            }
        return {
            **table,
            "entries": list(table.get("entries", [])) + [{"key": key, "value": value}],
            "lastEntryAt": instruction["index"],
        }

    selected_indices = set(instruction_indices) if instruction_indices is not None else None
    for instruction in function["bytecode"]["instructions"]:
        if selected_indices is not None and instruction["index"] not in selected_indices:
            continue
        opcode = instruction["opcodeName"]
        line = function["lineTable"]["values"][instruction["index"]]
        if opcode in PROVENANCE_BRANCH_OPCODES:
            # CFG transfer handles the two outgoing edges.  A conditional
            # test does not invalidate unrelated registers; loop opcodes may
            # overwrite their induction tuple, and TESTSET may conditionally
            # define A.  Do not turn every branch into an unresolved proof
            # event.
            if opcode in {"FORPREP", "FORLOOP"}:
                base = instruction["A"]
                # HKS writes the current loop index in A+3.  Its concrete
                # numeric value is path-dependent, but the symbolic identity
                # is exact enough for indexed table/member provenance.
                registers[base + 3] = {
                    "kind": "loop-index",
                    "name": f"for@{function['functionId']}:{base}",
                    "register": base + 3,
                }
            elif opcode == "TESTSET":
                source = registers.get(instruction["B"])
                if source is None:
                    registers.pop(instruction["A"], None)
                else:
                    set_register(instruction["A"], source, instruction)
            if not suppress_control_flow_events:
                unresolved_reasons.append({
                    "instructionIndex": instruction["index"],
                    "instructionOffset": instruction["offset"],
                    "line": line,
                    "functionId": function["functionId"],
                    "functionName": function["name"]["value"],
                    "opcode": instruction["opcode"],
                    "opcodeName": opcode,
                    "register": None,
                    "reason": f"control-flow boundary {opcode} requires CFG transfer",
                })
            continue
        if opcode in ("GETGLOBAL", "GETGLOBAL_MEM"):
            name = string_constant(function, instruction["Bx"], instruction["C"])
            if name is None:
                unknown(instruction["A"], instruction, f"{opcode} constant is not a string")
            else:
                bound = global_binding_origin(registers, name)
                if bound is not None:
                    set_register(
                        instruction["A"],
                        {**bound, "name": name, "globalBindingName": name},
                        instruction,
                    )
                else:
                    set_register(instruction["A"], {"kind": "global", "name": name}, instruction)
            continue
        if opcode == "LOADK":
            value = function_constant_value(function, instruction["Bx"])
            set_register(
                instruction["A"],
                {"kind": "constant", "value": value, "constantIndex": instruction["Bx"]},
                instruction,
            )
            continue
        if opcode == "MOVE":
            origin = registers.get(instruction["B"])
            if origin is None:
                unknown(instruction["A"], instruction, "MOVE source register is unknown")
            else:
                set_register(instruction["A"], {**origin, "copiedFrom": instruction["B"]}, instruction)
            continue
        if opcode in {"LOADBOOL", "LOADNIL", "UNM", "NOT", "LEN"} or opcode in ARITHMETIC_OPCODES:
            expression = compiled_expression_origin(function, registers, instruction)
            if expression is None:
                unknown(instruction["A"], instruction, f"{opcode} operand provenance is unavailable")
            else:
                set_register(instruction["A"], expression, instruction)
            continue
        if opcode in ("GETFIELD", "GETFIELD_R1", "GETFIELD_MM"):
            base = origin_label(registers.get(instruction["B"]))
            field = string_constant(function, instruction["C"], instruction["Bx"])
            if base and field:
                set_register(
                    instruction["A"],
                    {"kind": "field", "name": f"{base}.{field}", "base": base, "field": field},
                    instruction,
                )
            else:
                unknown(instruction["A"], instruction, f"{opcode} base or field is unknown")
            continue
        if opcode in ("SELF", "INTRINSIC_SELF", "INTRINSIC_SELF_LITERAL"):
            base = origin_label(registers.get(instruction["B"]))
            field_index = (
                instruction["C"] - 0x100
                if 0x100 <= instruction["C"] < 0x200
                else instruction["C"]
            )
            field = string_constant(function, field_index, instruction["Bx"])
            if base and field:
                set_register(
                    instruction["A"],
                    {"kind": "field", "name": f"{base}.{field}", "base": base, "field": field},
                    instruction,
                )
            elif field:
                set_register(
                    instruction["A"],
                    {"kind": "field", "name": field, "field": field},
                    instruction,
                )
            else:
                unknown(instruction["A"], instruction, f"{opcode} base or method is unknown")
            continue
        if opcode == "GETUPVAL":
            upvalues = function.get("upvalueNames", [])
            name = upvalues[instruction["B"]]["value"] if instruction["B"] < len(upvalues) else None
            if name:
                set_register(instruction["A"], {"kind": "upvalue", "name": name}, instruction)
            else:
                unknown(instruction["A"], instruction, "GETUPVAL name is unavailable")
            continue
        if opcode == "CLOSURE":
            if 0 <= instruction["Bx"] < len(children):
                child = children[instruction["Bx"]]
                child_name = child["name"]["value"]
                set_register(
                    instruction["A"],
                    {
                        "kind": "function-ref",
                        "name": child_name,
                        "childIndex": instruction["Bx"],
                        "compiledFunctionId": child["functionId"],
                    },
                    instruction,
                )
                continue
            unknown(instruction["A"], instruction, "CLOSURE child identity is unavailable")
            continue
        if opcode == "NEWTABLE":
            # HKS keeps array/hash sizing in B/C.  The actual array values are
            # attached by the following bounded SETLIST instruction.
            set_register(
                instruction["A"],
                {
                    "kind": "table",
                    "functionId": function["functionId"],
                    "elements": [],
                    "entries": [],
                    "arraySlots": instruction["B"],
                    "hashSlots": instruction["C"],
                    "constructedAt": instruction["index"],
                },
                instruction,
            )
            continue
        if opcode == "VARARG":
            # The open vararg sequence is represented symbolically.  SETLIST
            # immediately following a constructor can therefore preserve the
            # table/member shape without inventing a concrete caller value.
            set_register(
                instruction["A"],
                {
                    "kind": "vararg",
                    "name": f"vararg@{function['functionId']}:{instruction['A']}",
                    "register": instruction["A"],
                },
                instruction,
            )
            continue
        if opcode == "SETLIST":
            table = registers.get(instruction["A"])
            count = instruction["B"]
            if table and table.get("kind") == "table" and count == 0:
                # HKS uses B=0 for the open block form: consume the bounded
                # consecutive registers immediately following the table
                # register.  Do not use all live registers; an interrupted or
                # sparse block remains fail-closed.
                cursor = instruction["A"] + 1
                while cursor in registers:
                    cursor += 1
                count = cursor - instruction["A"] - 1
            if table and table.get("kind") == "table" and count > 0:
                elements = [registers.get(instruction["A"] + offset) for offset in range(1, count + 1)]
                if all(item is not None for item in elements):
                    updated = {
                        **table,
                        "elements": list(table.get("elements", [])) + elements,
                        "setListAt": instruction["index"],
                        "setListBlock": instruction["C"],
                    }
                    set_register(instruction["A"], updated, instruction)
                    update_global_binding_from_container(registers, table, updated)
                else:
                    unknown(
                        instruction["A"],
                        instruction,
                        "SETLIST element register has no bounded provenance",
                    )
            else:
                unknown(
                    instruction["A"],
                    instruction,
                    "SETLIST table or bounded element count is unavailable",
                )
            continue
        if opcode in CALL_OPCODES:
            origin = registers.get(instruction["A"])
            callee = origin_label(origin)
            if callee is None:
                resolution = "UNRESOLVED_REGISTER_PROVENANCE"
                unresolved_reasons.append({
                    "instructionIndex": instruction["index"],
                    "instructionOffset": instruction["offset"],
                    "line": line,
                    "functionId": function["functionId"],
                    "functionName": function["name"]["value"],
                    "opcode": instruction["opcode"],
                    "opcodeName": opcode,
                    "register": instruction["A"],
                    "reason": "call target register has no bounded straight-line origin",
                })
            else:
                resolution = "RESOLVED_STRAIGHT_LINE_REGISTER_PROVENANCE"
            kind = (
                "dispatch"
                if callee in DISPATCH_CALLEES
                or (callee is not None and "event" in callee.lower())
                else "call"
            )
            record = {
                "functionId": function["functionId"],
                "instructionIndex": instruction["index"],
                "instructionOffset": instruction["offset"],
                "line": line,
                "opcode": instruction["opcode"],
                "opcodeName": opcode,
                "A": instruction["A"],
                "B": instruction["B"],
                "C": instruction["C"],
                "Bx": instruction["Bx"],
                "callee": callee,
                "calleeOrigin": origin,
                "resolution": resolution,
                "kind": kind,
            }
            calls.append(record)
            if callee is not None:
                arguments = [
                    registers.get(instruction["A"] + offset)
                    for offset in range(1, max(1, instruction["B"]))
                ]
                result_count = max(0, int(instruction.get("C", 0)) - 1)
                if result_count == 0:
                    registers.pop(instruction["A"], None)
                else:
                    for result_index in range(result_count):
                        set_register(
                            instruction["A"] + result_index,
                            {
                                "kind": "call-result",
                                "callee": callee,
                                "resultIndex": result_index,
                                "args": arguments,
                            },
                            instruction,
                        )
            else:
                registers.pop(instruction["A"], None)
            continue
        if opcode == "SETGLOBAL":
            target = string_constant(function, instruction["Bx"], instruction["C"])
            origin = registers.get(instruction["A"])
            assignments.append({
                "instructionIndex": instruction["index"],
                "instructionOffset": instruction["offset"],
                "line": line,
                "functionId": function["functionId"],
                "scope": "top-level" if function["parentFunctionId"] is None else "function",
                "assignmentKind": "global-assignment",
                "target": target,
                "rhsOrigin": origin,
                "rhsCallee": origin_label(origin),
                "rhsValue": origin_value(origin),
                "rhsKind": origin.get("kind") if isinstance(origin, dict) else None,
                "valueProof": "bounded-provenance"
                if target and origin_is_proven(origin)
                else "TARGET_ONLY",
            })
            if target is None or origin is None:
                unresolved_reasons.append({
                    "instructionIndex": instruction["index"],
                    "instructionOffset": instruction["offset"],
                    "line": line,
                    "functionId": function["functionId"],
                    "functionName": function["name"]["value"],
                    "opcode": instruction["opcode"],
                    "opcodeName": opcode,
                    "register": instruction["A"],
                    "reason": "SETGLOBAL target or bounded RHS origin is unavailable",
                })
            elif isinstance(origin, dict) and origin.get("kind") == "table":
                # Preserve object identity and attach the global binding for
                # later member writes (including anonymous function refs).
                bound = {**origin, "name": target}
                registers[instruction["A"]] = bound
                set_global_binding(registers, target, bound)
            continue
        if opcode in ("SETFIELD", "SETFIELD_R1"):
            base_origin = registers.get(instruction["B"])
            base = origin_container_label(base_origin)
            field_index = (
                instruction["C"] - 0x100
                if 0x100 <= instruction["C"] < 0x200
                else instruction["C"]
            )
            field = string_constant(function, field_index, instruction["C"], instruction["Bx"])
            target = f"{base}.{field}" if base and field else None
            origin = registers.get(instruction["A"])
            field_origin = {"kind": "constant", "value": field} if field is not None else None
            updated_table = add_table_entry(base_origin, field_origin, origin, instruction)
            if updated_table is not None:
                registers[instruction["B"]] = updated_table
            assignments.append({
                "instructionIndex": instruction["index"],
                "instructionOffset": instruction["offset"],
                "line": line,
                "functionId": function["functionId"],
                "scope": "top-level" if function["parentFunctionId"] is None else "function",
                "assignmentKind": "field-assignment",
                "target": target,
                "rhsOrigin": origin,
                "rhsCallee": origin_label(origin),
                "rhsValue": origin_value(origin),
                "rhsKind": origin.get("kind") if isinstance(origin, dict) else None,
                "containerOrigin": origin_value(base_origin),
                "keyValue": origin_value(field_origin),
                "valueProof": "bounded-provenance"
                if target and origin_is_proven(origin)
                else "bounded-container-entry"
                if updated_table is not None and origin_is_proven(origin)
                else "TARGET_ONLY",
            })
            if (target is None and updated_table is None) or origin is None:
                unresolved_reasons.append({
                    "instructionIndex": instruction["index"],
                    "instructionOffset": instruction["offset"],
                    "line": line,
                    "functionId": function["functionId"],
                    "functionName": function["name"]["value"],
                    "opcode": instruction["opcode"],
                    "opcodeName": opcode,
                    "register": instruction["A"],
                    "reason": "SETFIELD target or bounded RHS origin is unavailable",
                })
            continue
        if opcode in ("SETTABLE", "SETTABLE_S", "SETTABLE_S_BK", "SETTABLE_N", "SETTABLE_N_BK", "SETTABLE_BK"):
            # LuaQ table writes retain the standard A/B/C layout:
            # R(A)[RK(B)] = RK(C).  The _BK form encodes B as a direct
            # constant index.  Keeping the table object in A is essential
            # for preserving constructor identity across SETLIST/SETTABLE.
            base_origin = registers.get(instruction["A"])
            base = origin_container_label(base_origin)
            key_origin = (
                {
                    "kind": "constant",
                    "value": function_constant_value(function, instruction["B"]),
                    "constantIndex": instruction["B"],
                }
                if opcode.endswith("_BK")
                else compiled_operand_origin(function, registers, instruction["B"])
            )
            key = key_origin.get("value") if key_origin else None
            target = _canonical_member_target(base, key)
            origin = compiled_operand_origin(function, registers, instruction["C"])
            if (
                isinstance(origin, dict)
                and origin.get("kind") == "function-ref"
                and not origin_label(origin)
                and base
                and key is not None
            ):
                origin = {**origin, "name": target}
            updated_table = add_table_entry(base_origin, key_origin, origin, instruction)
            if updated_table is not None:
                registers[instruction["A"]] = updated_table
                update_global_binding_from_container(registers, base_origin, updated_table)
            assignments.append({
                "instructionIndex": instruction["index"],
                "instructionOffset": instruction["offset"],
                "line": line,
                "functionId": function["functionId"],
                "scope": "top-level" if function["parentFunctionId"] is None else "function",
                "assignmentKind": "table-assignment",
                "target": target,
                "rhsOrigin": origin,
                "rhsCallee": origin_label(origin),
                "rhsValue": origin_value(origin),
                "rhsKind": origin.get("kind") if isinstance(origin, dict) else None,
                "containerOrigin": origin_value(base_origin),
                "keyValue": origin_value(key_origin),
                "valueProof": "bounded-provenance" if target and origin_is_proven(origin) else "TARGET_ONLY",
            })
            if target is None or origin is None or updated_table is None:
                unresolved_reasons.append({
                    "instructionIndex": instruction["index"],
                    "instructionOffset": instruction["offset"],
                    "line": line,
                    "functionId": function["functionId"],
                    "functionName": function["name"]["value"],
                    "opcode": instruction["opcode"],
                    "opcodeName": opcode,
                    "register": instruction["A"],
                    "reason": "SETTABLE target or bounded RHS origin is unavailable",
                })
            continue
        if opcode == "SETUPVAL":
            upvalues = function.get("upvalueNames", [])
            target = upvalues[instruction["B"]]["value"] if instruction["B"] < len(upvalues) else None
            origin = registers.get(instruction["A"])
            assignments.append({
                "instructionIndex": instruction["index"],
                "instructionOffset": instruction["offset"],
                "line": line,
                "functionId": function["functionId"],
                "scope": "top-level" if function["parentFunctionId"] is None else "function",
                "assignmentKind": "upvalue-assignment",
                "target": target,
                "rhsOrigin": origin,
                "rhsCallee": origin_label(origin),
                "rhsValue": origin_value(origin),
                "rhsKind": origin.get("kind") if isinstance(origin, dict) else None,
                "valueProof": "bounded-provenance" if target and origin_is_proven(origin) else "TARGET_ONLY",
            })
            continue
        if opcode in PROVENANCE_NO_DEST_OPCODES:
            continue
        if opcode in {"GETTABLE_S", "GETTABLE_N", "GETTABLE"}:
            base_origin = registers.get(instruction["B"])
            base = origin_container_label(base_origin)
            key_origin = compiled_operand_origin(function, registers, instruction["C"])
            key_value = origin_value(key_origin)
            if base and key_value is not None:
                if key_value.get("kind") == "literal":
                    key = _canonical_index_text(key_value.get("value"))
                elif key_value.get("kind") == "symbol":
                    key = str(key_value.get("name"))
                else:
                    key = None
            else:
                key = None
            if base and key is not None:
                set_register(
                    instruction["A"],
                    {"kind": "field", "name": f"{base}.{key}", "base": base, "field": key},
                    instruction,
                )
            elif base_origin and key_origin:
                set_register(
                    instruction["A"],
                    {"kind": "expression", "op": "index", "args": [base_origin], "key": key_origin},
                    instruction,
                )
            else:
                unknown(instruction["A"], instruction, f"{opcode} base or key provenance is unknown")
            continue
        if opcode in {"INTRINSIC_INDEX", "INTRINSIC_NEWINDEX",
                      "INTRINSIC_INDEX_LITERAL", "INTRINSIC_NEWINDEX_LITERAL"}:
            unknown(instruction["A"], instruction, f"{opcode} produces a non-name value")
            continue
        unknown(instruction["A"], instruction, f"unsupported provenance writer {opcode}")
    return {
        "calls": calls,
        "assignments": assignments,
        "unresolved": unresolved_reasons,
        "callCount": len(calls),
        "resolvedCallCount": sum(1 for call in calls if call["callee"] is not None),
        "unresolvedCallCount": sum(1 for call in calls if call["callee"] is None),
        "status": "PASS" if not any(call["callee"] is None for call in calls) else "FAIL",
        "finalRegisters": registers,
    }


def _rk_registers(index: int | None) -> set[int]:
    """Return the register part of an RK operand, if it is a register."""
    return {int(index)} if isinstance(index, int) and 0 <= index < 0x100 else set()


def _instruction_register_uses(function: dict[str, Any], instruction: dict[str, Any]) -> set[int]:
    """Conservative register-use model used only for proof slicing.

    This is deliberately separate from value interpretation.  A register that
    can influence a semantic sink is retained in the backward slice even when
    the value interpreter cannot prove its contents.
    """
    opcode = instruction["opcodeName"]
    a = int(instruction.get("A", 0))
    b = int(instruction.get("B", 0))
    c = int(instruction.get("C", 0))
    uses: set[int] = set()
    if opcode in {"MOVE", "UNM", "NOT", "LEN", "NOT_R1"}:
        uses.add(b)
    elif opcode in ARITHMETIC_OPCODES:
        uses |= _rk_registers(b)
        uses |= _rk_registers(c)
    elif opcode in {"GETFIELD", "GETFIELD_R1", "GETFIELD_MM", "SELF", "INTRINSIC_SELF", "INTRINSIC_SELF_LITERAL"}:
        uses.add(b)
    elif opcode in {"GETTABLE_S", "GETTABLE_N", "GETTABLE"}:
        uses.add(b)
        uses |= _rk_registers(c)
    elif opcode in {"INTRINSIC_INDEX", "INTRINSIC_NEWINDEX", "INTRINSIC_INDEX_LITERAL", "INTRINSIC_NEWINDEX_LITERAL"}:
        uses.add(b)
        uses |= _rk_registers(c)
    elif opcode in {"SETFIELD", "SETFIELD_R1"}:
        uses.add(a)
        uses.add(b)
    elif opcode in {"SETTABLE", "SETTABLE_S", "SETTABLE_S_BK", "SETTABLE_N", "SETTABLE_N_BK", "SETTABLE_BK"}:
        uses.add(a)
        uses |= _rk_registers(b) if not opcode.endswith("_BK") else set()
        uses |= _rk_registers(c)
    elif opcode == "SETLIST":
        uses.add(a)
        count = b
        if count > 0:
            uses.update(range(a + 1, a + count + 1))
    elif opcode in CALL_OPCODES:
        uses.add(a)
        count = b
        if count > 0:
            uses.update(range(a + 1, a + count))
        else:
            # Open argument lists are bounded by the prototype slot count for
            # slicing purposes.  The value interpreter still remains
            # fail-closed for an unbounded SETLIST/open call.
            slot_count = int(function.get("fixed", {}).get("numSlots", a + 1))
            uses.update(range(a + 1, max(a + 1, slot_count)))
    elif opcode in {"RETURN", "TAILCALL", "TAILCALL_I", "TAILCALL_C", "TAILCALL_M", "TAILCALL_I_R1"}:
        uses.add(a)
        if b > 1:
            uses.update(range(a + 1, a + b - 1))
    elif opcode in {"TEST", "TEST_R1"}:
        uses.add(b)
    elif opcode in {"EQ", "EQ_BK", "LT", "LT_BK", "LE", "LE_BK"}:
        uses |= _rk_registers(b)
        uses |= _rk_registers(c)
    elif opcode == "TESTSET":
        uses.add(b)
    elif opcode in {"FORPREP", "FORLOOP", "TFORLOOP"}:
        uses.update(range(a, a + 4))
    elif opcode == "SETGLOBAL":
        uses.add(a)
    elif opcode == "SETUPVAL":
        uses.add(a)
    elif opcode in {"SETSLOTN", "SETSLOTI", "SETSLOT", "SETSLOTS", "SETSLOTMT"}:
        uses.add(a)
        uses |= _rk_registers(b)
        uses |= _rk_registers(c)
    return {register for register in uses if register >= 0}


def _instruction_register_defs(instruction: dict[str, Any]) -> set[int]:
    """Register definitions needed by the conservative backward slice."""
    opcode = instruction["opcodeName"]
    a = int(instruction.get("A", 0))
    if opcode in {
        "LOADK", "LOADBOOL", "LOADNIL", "MOVE", "UNM", "NOT", "LEN", "NOT_R1",
        "GETGLOBAL", "GETGLOBAL_MEM", "GETFIELD", "GETFIELD_R1", "GETFIELD_MM",
        "GETTABLE_S", "GETTABLE_N", "GETTABLE", "SELF", "INTRINSIC_SELF",
        "INTRINSIC_SELF_LITERAL", "GETUPVAL", "CLOSURE", "NEWTABLE", "NEWSTRUCT",
        "CALL_I", "CALL_C", "TAILCALL_I", "TAILCALL_C", "TAILCALL_M", "CALL_M",
        "CALL", "TAILCALL", "TAILCALL_I_R1", "CALL_I_R1",
        "INTRINSIC_INDEX", "INTRINSIC_NEWINDEX", "INTRINSIC_INDEX_LITERAL",
        "INTRINSIC_NEWINDEX_LITERAL",
    } or opcode in ARITHMETIC_OPCODES:
        return {a}
    if opcode == "SETLIST":
        return {a}
    if opcode in {"SETTABLE", "SETTABLE_S", "SETTABLE_S_BK", "SETTABLE_N", "SETTABLE_N_BK", "SETTABLE_BK"}:
        return {a}
    if opcode in {"SETFIELD", "SETFIELD_R1"}:
        return {int(instruction.get("B", 0))}
    if opcode == "TESTSET":
        return {a}
    if opcode in {"FORPREP", "FORLOOP", "TFORLOOP"}:
        return set(range(a, a + 4))
    return set()


def _semantic_sink_descriptors(
    function: dict[str, Any],
    calls: list[dict[str, Any]],
    assignments: list[dict[str, Any]],
) -> list[dict[str, Any]]:
    """List every emitted compiled semantic sink in one prototype."""
    instructions = function.get("bytecode", {}).get("instructions", [])
    by_index = {item["index"]: item for item in instructions}
    sinks: list[dict[str, Any]] = []
    for call in calls:
        instruction = by_index.get(call.get("instructionIndex"))
        if instruction is not None:
            sinks.append({
                "kind": "call" if call.get("kind") != "dispatch" else "dispatch",
                "instructionIndex": instruction["index"],
                # The canonical call-site unit currently proves callee,
                # dispatch kind, occurrence and source/bytecode location.  It
                # does not emit argument-value IR, so argument arithmetic is
                # not allowed to contaminate the call-target proof slice.
                "uses": [int(instruction.get("A", 0))],
                "key": call.get("callee"),
            })
    for assignment in assignments:
        if not assignment.get("assignmentKind"):
            continue
        instruction = by_index.get(assignment.get("instructionIndex"))
        if instruction is not None:
            sinks.append({
                "kind": "assignment",
                "instructionIndex": instruction["index"],
                "uses": sorted(_instruction_register_uses(function, instruction)),
                "key": assignment.get("target"),
            })
    # A return value is part of a function body even when it is not a top-level
    # assignment or call.  Include it as a sink for value-proof attribution.
    for instruction in instructions:
        if instruction["opcodeName"] == "RETURN":
            sinks.append({
                "kind": "return",
                "instructionIndex": instruction["index"],
                "uses": sorted(_instruction_register_uses(function, instruction)),
                "key": f"return@{instruction['index']}",
            })
    deduped: dict[tuple[Any, ...], dict[str, Any]] = {}
    for sink in sinks:
        key = (sink["kind"], sink["instructionIndex"], sink.get("key"))
        deduped[key] = sink
    return list(deduped.values())


def _event_reaches_sink(
    function: dict[str, Any],
    event: dict[str, Any],
    sinks: list[dict[str, Any]],
) -> tuple[bool, dict[str, Any] | None]:
    """Prove a writer event reaches a semantic sink by backward def-use.

    The slice is conservative: it scans all statically ordered definitions
    before each sink and follows register uses.  It never declares an event
    irrelevant merely because a branch was encountered; CFG reachability is
    already checked by the caller, and an event on a sink is always relevant.
    """
    event_index = event.get("instructionIndex")
    event_register = event.get("register")
    if not isinstance(event_index, int):
        return True, {"reason": "event has no instruction index"}
    instructions = function.get("bytecode", {}).get("instructions", [])
    by_index = {item["index"]: item for item in instructions}
    event_instruction = by_index.get(event_index)
    event_defs = _instruction_register_defs(event_instruction) if event_instruction else set()
    for sink in sinks:
        sink_index = sink.get("instructionIndex")
        if not isinstance(sink_index, int):
            continue
        if event_index == sink_index:
            return True, {
                "sinkKind": sink["kind"],
                "sinkKey": sink.get("key"),
                "sinkInstructionIndex": sink_index,
                "relation": "event-is-emitted-sink",
            }
        if event_index > sink_index:
            continue
        tracked = set(sink.get("uses", []))
        for instruction in reversed(instructions):
            index = instruction["index"]
            # The sink's own operand set is the slice seed.  Do not re-expand
            # a CALL sink into its argument registers (the canonical call-site
            # unit proves callee/kind, not argument-value IR), and do not
            # re-expand a RETURN/assignment after its uses were selected.
            if index >= sink_index:
                continue
            definitions = _instruction_register_defs(instruction)
            if index == event_index:
                candidate_registers = event_defs or (
                    {int(event_register)} if isinstance(event_register, int) else set()
                )
                if candidate_registers & tracked:
                    return True, {
                        "sinkKind": sink["kind"],
                        "sinkKey": sink.get("key"),
                        "sinkInstructionIndex": sink_index,
                        "relation": "backward-register-def-use",
                        "trackedRegisters": sorted(tracked),
                    }
            if definitions & tracked:
                # This is a reaching-definition slice: the nearest writer
                # consumes the current tracked value, so older writers of the
                # same register must not be allowed to contaminate the slice.
                tracked = (tracked - definitions) | _instruction_register_uses(function, instruction)
    return False, None


def _classify_unresolved_events(
    function: dict[str, Any],
    unresolved: list[dict[str, Any]],
    calls: list[dict[str, Any]],
    assignments: list[dict[str, Any]],
    cfg_issues: list[dict[str, Any]],
) -> dict[str, Any]:
    """Classify every raw proof event; no event may silently disappear."""
    sinks = _semantic_sink_descriptors(function, calls, assignments)
    normalized: list[dict[str, Any]] = []
    seen: set[tuple[Any, ...]] = set()
    for raw in unresolved:
        event = dict(raw)
        event.setdefault("functionId", function.get("functionId"))
        event.setdefault("functionName", function.get("name", {}).get("value"))
        key = (
            event.get("functionId"), event.get("instructionIndex"),
            event.get("register"), event.get("reason"), event.get("opcodeName"),
        )
        if key in seen:
            continue
        seen.add(key)
        normalized.append(event)
    relevant: list[dict[str, Any]] = []
    ignored: list[dict[str, Any]] = []
    for event in normalized:
        if event.get("cfgIssue") or event.get("reason", "").startswith("control-flow CFG"):
            event["classification"] = "relevant"
            event["proof"] = "CFG construction issue is never irrelevant"
            relevant.append(event)
            continue
        reaches, witness = _event_reaches_sink(function, event, sinks)
        if reaches:
            event["classification"] = "relevant"
            event["sinkWitness"] = witness
            relevant.append(event)
        else:
            ignored_event = {
                **event,
                "classification": "ignored-irrelevant",
                "proof": "backward def-use slice reached no emitted call/assignment/return sink",
                "sinksConsidered": [
                    {
                        "kind": sink["kind"],
                        "key": sink.get("key"),
                        "instructionIndex": sink["instructionIndex"],
                    }
                    for sink in sinks
                ],
            }
            ignored.append(ignored_event)
    return {
        "all": normalized,
        "relevant": relevant,
        "ignored": ignored,
        "sinkCount": len(sinks),
        "sinkSummary": [
            {
                "kind": sink["kind"],
                "key": sink.get("key"),
                "instructionIndex": sink["instructionIndex"],
                "uses": sink.get("uses", []),
            }
            for sink in sinks
        ],
    }


def _hks_jump_target(instruction: dict[str, Any], instruction_count: int) -> int | None:
    offset = instruction.get("jumpOffset")
    if offset is None:
        return None
    # The HKS VM has already advanced past the current instruction and the
    # conditional-slot convention reserves the following word.  Local
    # 1.3.3.0 samples verify that the target is index + 2 + signed16(Bx):
    # EaseInOutVal's conditional jumps land on the post-body instruction,
    # while Bx=0 jumps over the slot rather than to itself.  This is kept
    # separate from the published unsigned Bx and unverified sBx fields.
    target = instruction["index"] + 2 + int(offset)
    return target if 0 <= target < instruction_count else None


def _cfg_successors(
    instruction: dict[str, Any],
    instruction_count: int,
) -> tuple[list[int], str | None]:
    index = instruction["index"]
    opcode = instruction["opcodeName"]
    fallthrough = index + 1
    successors: list[int] = []
    issue = None
    if opcode == "JMP":
        target = _hks_jump_target(instruction, instruction_count)
        if target is None:
            issue = "JMP target is unavailable or outside the prototype"
        else:
            successors.append(target)
    elif opcode in {"FORPREP", "FORLOOP", "TFORLOOP"}:
        target = _hks_jump_target(instruction, instruction_count)
        if target is None:
            issue = f"{opcode} target is unavailable or outside the prototype"
        else:
            successors.append(target)
        if fallthrough < instruction_count:
            successors.append(fallthrough)
    elif opcode in {
        "TEST", "TEST_R1", "EQ", "EQ_BK", "LT", "LT_BK", "LE", "LE_BK", "TESTSET",
    }:
        # These HKS tests use the following instruction as the conditional
        # skip slot (normally a JMP).  The two successors are therefore the
        # next instruction and the instruction after it.
        if fallthrough < instruction_count:
            successors.append(fallthrough)
        if index + 2 < instruction_count:
            successors.append(index + 2)
    elif opcode == "LOADBOOL" and instruction.get("C"):
        if fallthrough < instruction_count:
            successors.append(fallthrough)
        if index + 2 < instruction_count:
            successors.append(index + 2)
    elif opcode == "RETURN" or opcode.startswith("TAILCALL"):
        successors = []
    elif fallthrough < instruction_count:
        successors.append(fallthrough)
    return sorted(set(successors)), issue


def _cfg_layout(function: dict[str, Any]) -> dict[str, Any]:
    instructions = function["bytecode"]["instructions"]
    count = len(instructions)
    leaders = {0} if count else set()
    successors_by_index: dict[int, list[int]] = {}
    issues: list[dict[str, Any]] = []
    for instruction in instructions:
        successors, issue = _cfg_successors(instruction, count)
        successors_by_index[instruction["index"]] = successors
        if issue:
            issues.append({
                "functionId": function["functionId"],
                "functionName": function["name"]["value"],
                "instructionIndex": instruction["index"],
                "instructionOffset": instruction["offset"],
                "opcode": instruction["opcode"],
                "opcodeName": instruction["opcodeName"],
                "reason": issue,
            })
        if instruction["opcodeName"] in PROVENANCE_BRANCH_OPCODES or instruction["opcodeName"] == "LOADBOOL":
            leaders.update(successors)
            if instruction["index"] + 1 < count:
                leaders.add(instruction["index"] + 1)
    ordered_leaders = sorted(leaders)
    blocks: list[dict[str, Any]] = []
    block_for_index: dict[int, int] = {}
    for position, start in enumerate(ordered_leaders):
        end = ordered_leaders[position + 1] if position + 1 < len(ordered_leaders) else count
        block_id = len(blocks)
        indices = list(range(start, end))
        blocks.append({"id": block_id, "start": start, "end": end, "indices": indices})
        for index in indices:
            block_for_index[index] = block_id
    for block in blocks:
        last_index = block["indices"][-1] if block["indices"] else None
        block["successors"] = sorted({
            block_for_index[target]
            for target in (successors_by_index.get(last_index, []) if last_index is not None else [])
            if target in block_for_index
        })
    predecessors: dict[int, list[int]] = {block["id"]: [] for block in blocks}
    for block in blocks:
        for successor in block["successors"]:
            predecessors[successor].append(block["id"])
    return {
        "blocks": blocks,
        "blockForIndex": block_for_index,
        "predecessors": predecessors,
        "issues": issues,
    }


def _origin_signature(origin: dict[str, Any] | None) -> str | None:
    value = origin_value(origin)
    if value is None:
        return None
    return json.dumps(value, ensure_ascii=False, sort_keys=True, allow_nan=False)


def _flatten_phi_origins(origin: dict[str, Any] | None) -> list[dict[str, Any]]:
    if not isinstance(origin, dict):
        return []
    if origin.get("kind") != "phi":
        return [origin]
    result: list[dict[str, Any]] = []
    for option in origin.get("options", []):
        result.extend(_flatten_phi_origins(option))
    return result


def _join_register_states(states: list[dict[int, dict[str, Any]]]) -> dict[int, dict[str, Any]]:
    if not states:
        return {}
    result = dict(states[0])
    for register in list(result):
        raw_origins = [state.get(register) for state in states]
        if any(origin is None for origin in raw_origins):
            result.pop(register, None)
            continue
        origins: list[dict[str, Any]] = []
        for raw_origin in raw_origins:
            origins.extend(_flatten_phi_origins(raw_origin))
        if not origins or any(origin_value(origin) is None for origin in origins):
            result.pop(register, None)
            continue
        unique: list[dict[str, Any]] = []
        seen: set[str] = set()
        for origin in origins:
            signature = _origin_signature(origin)
            if signature is None:
                continue
            if signature not in seen:
                seen.add(signature)
                unique.append(origin)
        if not unique:
            result.pop(register, None)
            continue
        if len(unique) > MAX_PHI_OPTIONS:
            result[register] = {
                "kind": "unknown-phi",
                "optionCount": len(unique),
                "reason": f"phi option count exceeds {MAX_PHI_OPTIONS}",
            }
            continue
        if len(unique) > 1:
            result[register] = {
                "kind": "phi",
                "options": unique,
                "merge": "all-reachable-predecessors",
            }
        else:
            result[register] = unique[0]
    return result


def _state_signature(state: dict[int, dict[str, Any]]) -> str:
    return json.dumps({
        str(register): origin_value(origin)
        for register, origin in sorted(state.items())
        if origin_value(origin) is not None
    }, ensure_ascii=False, sort_keys=True, allow_nan=False)


def compiled_function_provenance(function: dict[str, Any]) -> dict[str, Any]:
    """Run bounded forward CFG dataflow and emit only final static outputs."""
    layout = _cfg_layout(function)
    blocks = layout["blocks"]
    if not blocks:
        classified = _classify_unresolved_events(
            function,
            [
                {**issue, "cfgIssue": True}
                for issue in layout["issues"]
            ],
            [],
            [],
            layout["issues"],
        )
        return {
            "calls": [],
            "assignments": [],
            "unresolved": classified["all"],
            "relevantUnresolved": classified["relevant"],
            "ignoredIrrelevant": classified["ignored"],
            "semanticSinks": classified["sinkSummary"],
            "callCount": 0,
            "resolvedCallCount": 0,
            "unresolvedCallCount": 0,
            "unresolvedProofEventCount": len(classified["all"]),
            "relevantUnresolvedProofEventCount": len(classified["relevant"]),
            "ignoredIrrelevantProofEventCount": len(classified["ignored"]),
            "status": "PASS" if not classified["relevant"] else "FAIL",
        }
    entry_state = initial_parameter_registers(function)
    incoming: dict[int, dict[int, dict[int, dict[str, Any]]]] = {
        block["id"]: {} for block in blocks
    }
    outgoing: dict[int, dict[int, dict[str, Any]]] = {}
    pending = [blocks[0]["id"]]
    queued = set(pending)
    while pending:
        block_id = pending.pop(0)
        queued.discard(block_id)
        block = blocks[block_id]
        predecessor_states = list(incoming[block_id].values())
        if block_id == blocks[0]["id"]:
            input_state = _join_register_states([entry_state] + predecessor_states)
        else:
            input_state = _join_register_states(predecessor_states)
        transfer = _compiled_function_provenance_linear(
            function,
            initial_registers=input_state,
            instruction_indices=block["indices"],
            suppress_control_flow_events=True,
        )
        new_output = transfer["finalRegisters"]
        if (
            block_id in outgoing
            and _state_signature(outgoing[block_id]) == _state_signature(new_output)
        ):
            continue
        outgoing[block_id] = new_output
        for successor in block["successors"]:
            incoming[successor][block_id] = new_output
            if successor not in queued:
                pending.append(successor)
                queued.add(successor)
    calls: list[dict[str, Any]] = []
    assignments: list[dict[str, Any]] = []
    unresolved: list[dict[str, Any]] = [
        {**issue, "cfgIssue": True}
        for issue in layout["issues"]
    ]
    for block in blocks:
        block_id = block["id"]
        if block_id not in outgoing:
            continue
        predecessor_states = list(incoming[block_id].values())
        input_state = _join_register_states(
            ([entry_state] if block_id == blocks[0]["id"] else []) + predecessor_states
        )
        result = _compiled_function_provenance_linear(
            function,
            initial_registers=input_state,
            instruction_indices=block["indices"],
            suppress_control_flow_events=True,
        )
        calls.extend(result["calls"])
        assignments.extend(result["assignments"])
        unresolved.extend(result["unresolved"])
    classified = _classify_unresolved_events(
        function,
        unresolved,
        calls,
        assignments,
        layout["issues"],
    )
    relevant = classified["relevant"]
    unresolved_call_count = sum(1 for call in calls if call["callee"] is None)
    return {
        "calls": calls,
        "assignments": assignments,
        "unresolved": classified["all"],
        "relevantUnresolved": relevant,
        "ignoredIrrelevant": classified["ignored"],
        "semanticSinks": classified["sinkSummary"],
        "callCount": len(calls),
        "resolvedCallCount": sum(1 for call in calls if call["callee"] is not None),
        "unresolvedCallCount": unresolved_call_count,
        "unresolvedProofEventCount": len(classified["all"]),
        "relevantUnresolvedProofEventCount": len(relevant),
        "ignoredIrrelevantProofEventCount": len(classified["ignored"]),
        "status": "PASS" if unresolved_call_count == 0 and not relevant else "FAIL",
        "cfg": {
            "blockCount": len(blocks),
            "reachableBlockCount": len(outgoing),
            "edgeCount": sum(len(block["successors"]) for block in blocks),
            "issues": layout["issues"],
        },
    }


def state_handler_name(name: str | None) -> bool:
    return bool(name and STATE_HANDLER_RE.search(name))


def compiled_semantic_ir(root: dict[str, Any]) -> dict[str, Any]:
    functions: list[dict[str, Any]] = []
    call_sites: list[dict[str, Any]] = []
    dispatch: list[dict[str, Any]] = []
    assignments: list[dict[str, Any]] = []
    state_handlers: list[dict[str, Any]] = []
    unresolved_provenance: list[dict[str, Any]] = []
    relevant_unresolved_provenance: list[dict[str, Any]] = []
    ignored_irrelevant_provenance: list[dict[str, Any]] = []
    semantic_sinks: list[dict[str, Any]] = []
    cfg_block_count = 0
    cfg_reachable_block_count = 0
    cfg_edge_count = 0
    cfg_issues: list[dict[str, Any]] = []
    all_functions = list(flatten_functions(root))
    for function in all_functions:
        function_id = function["functionId"]
        name = function["name"]["value"]
        provenance = compiled_function_provenance(function)
        function_record = {
            "id": function_id,
            "parentFunctionId": function["parentFunctionId"],
            "name": name,
            "path": function["path"]["value"],
            "lineBegin": function["fixed"]["lineBegin"],
            "lineEnd": function["fixed"]["lineEnd"],
            "numParams": function["fixed"]["numParams"],
            "numSlots": function["fixed"]["numSlots"],
            "offset": function["offset"],
            "endOffset": function["endOffset"],
            "childFunctionIds": [child["functionId"] for child in function["children"]],
            "callCount": provenance["callCount"],
            "resolvedCallCount": provenance["resolvedCallCount"],
            "unresolvedCallCount": provenance["unresolvedCallCount"],
            "provenanceStatus": provenance["status"],
            "assignmentCount": len(provenance["assignments"]),
            "unresolvedProofEventCount": len(provenance["unresolved"]),
            "relevantUnresolvedProofEventCount": provenance.get("relevantUnresolvedProofEventCount", 0),
            "ignoredIrrelevantProofEventCount": provenance.get("ignoredIrrelevantProofEventCount", 0),
            "semanticSinkCount": len(provenance.get("semanticSinks", [])),
            "cfg": provenance.get("cfg"),
        }
        functions.append(function_record)
        call_sites.extend(provenance["calls"])
        dispatch.extend(call for call in provenance["calls"] if call["kind"] == "dispatch")
        assignments.extend(provenance["assignments"])
        unresolved_provenance.extend(provenance["unresolved"])
        relevant_unresolved_provenance.extend(provenance.get("relevantUnresolved", []))
        ignored_irrelevant_provenance.extend(provenance.get("ignoredIrrelevant", []))
        semantic_sinks.extend({
            **sink,
            "functionId": function_id,
            "functionName": name,
        } for sink in provenance.get("semanticSinks", []))
        if provenance.get("cfg"):
            cfg_block_count += provenance["cfg"].get("blockCount", 0)
            cfg_reachable_block_count += provenance["cfg"].get("reachableBlockCount", 0)
            cfg_edge_count += provenance["cfg"].get("edgeCount", 0)
            cfg_issues.extend(provenance["cfg"].get("issues", []))
        if state_handler_name(name):
            state_handlers.append({
                "functionId": function_id,
                "name": name,
                "lineBegin": function["fixed"]["lineBegin"],
                "lineEnd": function["fixed"]["lineEnd"],
            })
    # A compiled constructor may populate a table before its later SETGLOBAL
    # binding.  Rewrite those table-object identities to the bound global so
    # table-element units compare with source keys instead of leaking an
    # implementation-only `<table:function:instruction>` name.
    table_aliases: dict[str, str] = {}
    for assignment in assignments:
        if assignment.get("assignmentKind") != "global-assignment":
            continue
        origin = assignment.get("rhsOrigin")
        target = assignment.get("target")
        if not isinstance(origin, dict) or origin.get("kind") != "table" or not target:
            continue
        function_id = origin.get("functionId", assignment.get("functionId"))
        constructed_at = origin.get("constructedAt")
        if function_id is not None and constructed_at is not None:
            table_aliases[f"<table:{function_id}:{constructed_at}>"] = str(target)
    for assignment in assignments:
        target = assignment.get("target")
        if not isinstance(target, str):
            continue
        for table_identity, alias in table_aliases.items():
            if target == table_identity or target.startswith(table_identity + "["):
                assignment["target"] = alias + target[len(table_identity):]
                break
    return {
        "functions": functions,
        "functionSummary": named_function_summary(functions),
        "states": [],
        "stateHandlers": state_handlers,
        "dispatch": dispatch,
        "callSites": call_sites,
        "assignments": assignments,
        "provenance": {
            "status": "PASS"
            if all(call["callee"] is not None for call in call_sites)
            and not relevant_unresolved_provenance
            and not cfg_issues
            else "FAIL",
            "resolvedCallSites": sum(1 for call in call_sites if call["callee"] is not None),
            "unresolvedCallSites": sum(1 for call in call_sites if call["callee"] is None),
            "unresolvedProofEvents": unresolved_provenance,
            "unresolvedProofEventCount": len(unresolved_provenance),
            "relevantUnresolvedProofEvents": relevant_unresolved_provenance,
            "relevantUnresolvedProofEventCount": len(relevant_unresolved_provenance),
            "ignoredIrrelevantProofEvents": ignored_irrelevant_provenance,
            "ignoredIrrelevantProofEventCount": len(ignored_irrelevant_provenance),
            "semanticSinkCount": len(semantic_sinks),
            "semanticSinks": semantic_sinks,
            "controlFlowBoundaryCount": sum(
                1 for item in unresolved_provenance if str(item.get("reason", "")).startswith("control-flow boundary")
            ),
            "cfg": {
                "blockCount": cfg_block_count,
                "reachableBlockCount": cfg_reachable_block_count,
                "edgeCount": cfg_edge_count,
                "issueCount": len(cfg_issues),
                "issues": cfg_issues,
            },
            "method": "CFG worklist + phi register lattice + backward def-use sink slicing; irrelevant events retain witnesses",
        },
        "mappingStatus": "FULL_SEMANTIC_SINK_PROVENANCE" if all(
            call["callee"] is not None for call in call_sites
        ) and not relevant_unresolved_provenance and not cfg_issues else "PROVENANCE_PARTIAL",
    }


@dataclass
class Token:
    kind: str
    value: str
    line: int
    column: int
    start: int
    end: int
    index: int = -1


def _advance_position(fragment: str, line: int, column: int) -> tuple[int, int]:
    count = fragment.count("\n")
    if count:
        return line + count, len(fragment.rsplit("\n", 1)[1]) + 1
    return line, column + len(fragment)


def lex_hks(text: str) -> list[Token]:
    tokens: list[Token] = []
    i = 0
    line = 1
    column = 1
    length = len(text)

    def add(kind: str, value: str, start: int, start_line: int, start_column: int) -> None:
        tokens.append(Token(kind, value, start_line, start_column, start, i, len(tokens)))

    while i < length:
        ch = text[i]
        if ch.isspace():
            start = i
            while i < length and text[i].isspace():
                i += 1
            line, column = _advance_position(text[start:i], line, column)
            continue
        if text.startswith("--", i):
            start_line, start_column = line, column
            start = i
            i += 2
            if i < length and text[i] == "[":
                match = re.match(r"\[(=*)\[", text[i:])
                if match:
                    opener = match.group(0)
                    closer = "]" + match.group(1) + "]"
                    i += len(opener)
                    close = text.find(closer, i)
                    if close < 0:
                        raise ParseFailure(
                            start,
                            "closed HKS long comment",
                            text.encode("utf-8")[max(0, start - 8):start + 32],
                            "Unterminated long comment.",
                        )
                    i = close + len(closer)
                    line, column = _advance_position(text[start:i], start_line, start_column)
                    continue
            close = text.find("\n", i)
            i = length if close < 0 else close
            line, column = _advance_position(text[start:i], start_line, start_column)
            continue
        if ch == "[":
            match = re.match(r"\[(=*)\[", text[i:])
            if match:
                start_line, start_column = line, column
                start = i
                opener = match.group(0)
                closer = "]" + match.group(1) + "]"
                i += len(opener)
                close = text.find(closer, i)
                if close < 0:
                    raise ParseFailure(
                        start,
                        "closed HKS long string",
                        text.encode("utf-8")[max(0, start - 8):start + 32],
                        "Unterminated long string.",
                    )
                i = close + len(closer)
                value = text[start:i]
                add("string", value, start, start_line, start_column)
                line, column = _advance_position(value, start_line, start_column)
                continue
        if ch in "'\"":
            start_line, start_column = line, column
            start = i
            quote = ch
            i += 1
            escaped = False
            closed = False
            while i < length:
                current = text[i]
                if escaped:
                    escaped = False
                    i += 1
                elif current == "\\":
                    escaped = True
                    i += 1
                elif current == quote:
                    i += 1
                    closed = True
                    break
                else:
                    i += 1
            if not closed:
                raise ParseFailure(
                    start,
                    "closed quoted HKS string",
                    text.encode("utf-8")[max(0, start - 8):min(len(text.encode("utf-8")), start + 40)],
                    "Unterminated quoted string.",
                )
            value = text[start:i]
            add("string", value, start, start_line, start_column)
            line, column = _advance_position(value, start_line, start_column)
            continue
        if ch.isalpha() or ch == "_":
            start_line, start_column = line, column
            start = i
            i += 1
            while i < length and (text[i].isalnum() or text[i] == "_"):
                i += 1
            value = text[start:i]
            add("keyword" if value in SOURCE_KEYWORDS else "ident", value, start, start_line, start_column)
            column += len(value)
            continue
        if ch.isdigit() or (ch == "." and i + 1 < length and text[i + 1].isdigit()):
            start_line, start_column = line, column
            start = i
            if text.startswith(("0x", "0X"), i):
                i += 2
                while i < length and (text[i].isdigit() or text[i].lower() in "abcdef"):
                    i += 1
            else:
                i += 1
                while i < length and (text[i].isalnum() or text[i] in "._+-"):
                    if text[i] in "+-" and text[i - 1] not in "eE":
                        break
                    i += 1
            value = text[start:i]
            add("number", value, start, start_line, start_column)
            column += len(value)
            continue
        start_line, start_column = line, column
        start = i
        matched = next(
            (operator for operator in ("...", "::", "==", "~=", "<=", ">=", "->", "=>")
             if text.startswith(operator, i)),
            None,
        )
        value = matched or ch
        i += len(value)
        add("symbol", value, start, start_line, start_column)
        column += len(value)
    return tokens


def matching_index(tokens: list[Token], start: int, opening: str, closing: str) -> int:
    depth = 0
    for index in range(start, len(tokens)):
        if tokens[index].value == opening:
            depth += 1
        elif tokens[index].value == closing:
            depth -= 1
            if depth == 0:
                return index
    token = tokens[start] if start < len(tokens) else None
    offset = token.start if token else 0
    raise ParseFailure(
        offset,
        f"matching {closing} for {opening}",
        b"",
        f"Unclosed delimiter {opening}.",
    )


def validate_source_blocks(tokens: list[Token]) -> dict[int, int]:
    stack: list[tuple[str, int]] = []
    function_end: dict[int, int] = {}
    for index, token in enumerate(tokens):
        value = token.value
        if value in ("for", "while"):
            # In Lua/HKS, the do terminating a for/while header is not a
            # second block. Keep a header marker until that token arrives so
            # a loop contributes exactly one closure obligation.
            stack.append((f"{value}_header", index))
        elif value == "do":
            if stack and stack[-1][0] in ("for_header", "while_header"):
                kind, opener = stack.pop()
                stack.append((kind.removesuffix("_header"), opener))
            else:
                stack.append(("do", index))
        elif value in ("function", "if", "repeat"):
            stack.append((value, index))
        elif value == "end":
            if not stack or stack[-1][0] == "repeat":
                raise ParseFailure(
                    token.start,
                    "matching HKS block opener before end",
                    token.value.encode("utf-8"),
                    "Unmatched end token.",
                )
            kind, opener = stack.pop()
            if kind.endswith("_header"):
                raise ParseFailure(
                    token.start,
                    f"{kind[:-7]} header followed by do before end",
                    token.value.encode("utf-8"),
                    f"Unclosed {kind[:-7]} header; expected do before end.",
                )
            if kind == "function":
                function_end[opener] = index
        elif value == "until":
            if not stack or stack[-1][0] != "repeat":
                raise ParseFailure(
                    token.start,
                    "repeat opener before until",
                    token.value.encode("utf-8"),
                    "Unmatched until token.",
                )
            stack.pop()
    if stack:
        opener = tokens[stack[-1][1]]
        raise ParseFailure(
            opener.start,
            "closed HKS block at EOF",
            opener.value.encode("utf-8"),
            f"Unclosed {opener.value} block.",
        )
    return function_end


def parse_function_declarations(tokens: list[Token], function_end: dict[int, int]) -> tuple[list[dict[str, Any]], set[int]]:
    declarations: list[dict[str, Any]] = []
    name_token_indices: set[int] = set()
    for index, token in enumerate(tokens):
        if token.value != "function":
            continue
        end_index = function_end.get(index)
        if end_index is None:
            raise ParseFailure(
                token.start,
                "function token with matched end",
                token.value.encode("utf-8"),
                "Function boundary was not produced by the block validator.",
            )
        cursor = index + 1
        parts: list[str] = []
        used_name_indices: list[int] = []
        if cursor < len(tokens) and tokens[cursor].kind == "ident":
            parts.append(tokens[cursor].value)
            used_name_indices.append(cursor)
            cursor += 1
            while cursor + 1 < len(tokens) and tokens[cursor].value in (".", ":") and tokens[cursor + 1].kind == "ident":
                parts.extend([tokens[cursor].value, tokens[cursor + 1].value])
                used_name_indices.extend([cursor, cursor + 1])
                cursor += 2
        name = "".join(parts) if parts else f"<anonymous@{token.line}>"
        if parts:
            name_token_indices.update(used_name_indices)
        open_index = next(
            (candidate for candidate in range(cursor, min(end_index + 1, cursor + 3))
             if tokens[candidate].value == "("),
            None,
        )
        if open_index is None:
            raise ParseFailure(
                token.start,
                "function parameter list",
                token.value.encode("utf-8"),
                f"Function {name} has no parameter list.",
            )
        close_index = matching_index(tokens, open_index, "(", ")")
        params: list[str] = []
        depth = 0
        for param_index in range(open_index + 1, close_index):
            current = tokens[param_index]
            if current.value == "(":
                depth += 1
            elif current.value == ")":
                depth -= 1
            elif depth == 0 and current.kind in ("ident", "keyword") and current.value != "...":
                previous = tokens[param_index - 1].value if param_index > open_index + 1 else ","
                if previous == "," or param_index == open_index + 1:
                    params.append(current.value)
        previous_value = tokens[index - 1].value if index > 0 else None
        assignment_target = None
        declaration_kind = "named"
        if not parts:
            declaration_kind = "anonymous"
            if previous_value == "=" and index >= 2:
                target_end = index - 2
                if tokens[target_end].kind == "ident":
                    target_start = target_end
                    while (
                        target_start >= 2
                        and tokens[target_start - 1].value in (".", ":")
                        and tokens[target_start - 2].kind == "ident"
                    ):
                        target_start -= 2
                    assignment_target = "".join(
                        tokens[item].value for item in range(target_start, target_end + 1)
                    )
                    name = assignment_target
                    name_token_indices.update(range(target_start, target_end + 1))
        elif previous_value == "local":
            declaration_kind = "local"
        body_tokens = tokens[close_index + 1:end_index]
        body_canonical = "\x1f".join(
            f"{item.kind}:{item.value}" for item in body_tokens
        ).encode("utf-8")
        declarations.append({
            "tokenIndex": index,
            "name": name,
            "line": token.line,
            "column": token.column,
            "start": token.start,
            "end": tokens[end_index].end,
            "startIndex": index,
            "endIndex": end_index,
            "bodyStartIndex": close_index + 1,
            "bodyEndIndex": end_index,
            "parameters": params,
            "declarationKind": declaration_kind,
            "assignmentTarget": assignment_target,
            "bodyTokenCount": len(body_tokens),
            "bodyTokenHash": sha256_bytes(body_canonical),
        })
    declarations.sort(key=lambda item: item["tokenIndex"])
    for function_id, declaration in enumerate(declarations):
        declaration["id"] = function_id
        parents = [
            candidate for candidate in declarations
            if candidate["startIndex"] < declaration["startIndex"]
            and candidate["endIndex"] > declaration["endIndex"]
        ]
        parent = min(parents, key=lambda item: item["endIndex"] - item["startIndex"]) if parents else None
        declaration["parentFunctionId"] = parent["id"] if parent else None
    return declarations, name_token_indices


def enclosing_function(declarations: list[dict[str, Any]], token_index: int) -> int | None:
    matches = [
        declaration for declaration in declarations
        if declaration["startIndex"] < token_index < declaration["endIndex"]
    ]
    if not matches:
        return None
    return min(matches, key=lambda item: item["endIndex"] - item["startIndex"])["id"]


def source_call_sites(tokens: list[Token], declarations: list[dict[str, Any]], name_indices: set[int]) -> list[dict[str, Any]]:
    calls: list[dict[str, Any]] = []
    for index, token in enumerate(tokens):
        if token.kind != "ident" or index in name_indices:
            continue
        if index > 0 and tokens[index - 1].value in (".", ":"):
            continue
        cursor = index
        parts = [token.value]
        while (
            cursor + 2 < len(tokens)
            and tokens[cursor + 1].value in (".", ":")
            and tokens[cursor + 2].kind == "ident"
        ):
            parts.extend([tokens[cursor + 1].value, tokens[cursor + 2].value])
            cursor += 2
        if cursor + 1 >= len(tokens) or tokens[cursor + 1].value != "(":
            continue
        if index > 0 and tokens[index - 1].value == "function":
            continue
        callee = "".join(parts)
        close_index = matching_index(tokens, cursor + 1, "(", ")")
        calls.append({
            "callee": callee,
            "line": token.line,
            "column": token.column,
            "tokenIndex": index,
            "callEndIndex": close_index,
            "sourceStart": token.start,
            "sourceEnd": tokens[close_index].end,
            "functionId": enclosing_function(declarations, index),
            "kind": "dispatch" if callee in DISPATCH_CALLEES or "event" in callee.lower() else "call",
        })
    return calls


def _source_literal_value(token: Token) -> dict[str, Any] | None:
    if token.kind == "string":
        value = token.value
        if len(value) >= 2 and value[0] in "'\"" and value[-1] == value[0]:
            inner = value[1:-1]
            if "\\" in inner:
                try:
                    inner = bytes(inner, "utf-8").decode("unicode_escape")
                except UnicodeDecodeError:
                    return None
            return {"kind": "literal", "value": inner}
        return {"kind": "literal", "value": value}
    if token.kind == "number":
        try:
            if any(marker in token.value.lower() for marker in (".", "e", "x")):
                value: Any = float.fromhex(token.value) if token.value.lower().startswith("0x") else float(token.value)
            else:
                value = int(token.value, 10)
            return {"kind": "literal", "value": value}
        except ValueError:
            return None
    if token.value == "true":
        return {"kind": "literal", "value": True}
    if token.value == "false":
        return {"kind": "literal", "value": False}
    if token.value == "nil":
        return {"kind": "literal", "value": None}
    return None


def _source_symbol_value(tokens: list[Token]) -> dict[str, Any] | None:
    if not tokens or any(item.kind != "ident" and item.value != "." for item in tokens):
        return None
    if tokens[0].kind != "ident" or tokens[-1].kind != "ident":
        return None
    for index, item in enumerate(tokens):
        if index % 2 == 0 and item.kind != "ident":
            return None
        if index % 2 == 1 and item.value != ".":
            return None
    return {"kind": "symbol", "name": "".join(item.value for item in tokens)}


def _split_source_expression(tokens: list[Token]) -> list[list[Token]]:
    parts: list[list[Token]] = []
    current: list[Token] = []
    depth = 0
    for token in tokens:
        if token.value in ("(", "[", "{"):
            depth += 1
        elif token.value in (")", "]", "}"):
            depth -= 1
        if token.value == "," and depth == 0:
            parts.append(current)
            current = []
        else:
            current.append(token)
    if current:
        parts.append(current)
    return parts


def _source_key_value(tokens: list[Token]) -> dict[str, Any] | None:
    if len(tokens) >= 2 and tokens[0].value == "[" and tokens[-1].value == "]":
        value, _ = source_rhs_value(tokens[1:-1])
        return value
    literal = _source_literal_value(tokens[0]) if len(tokens) == 1 else None
    return literal or _source_symbol_value(tokens)


def _source_top_level_operator(tokens: list[Token], operators: set[str]) -> int | None:
    depth = 0
    candidate = None
    for index, token in enumerate(tokens):
        if token.value in ("(", "[", "{"):
            depth += 1
        elif token.value in (")", "]", "}"):
            depth -= 1
        elif depth == 0 and token.value in operators:
            candidate = index
    return candidate


def source_rhs_value(rhs_tokens: list[Token]) -> tuple[dict[str, Any] | None, str]:
    """Build a bounded source value/AST for literals, tables, calls and operators."""
    if not rhs_tokens:
        return None, "EMPTY_RHS"
    if rhs_tokens[0].value == "(" and rhs_tokens[-1].value == ")":
        return source_rhs_value(rhs_tokens[1:-1])
    if rhs_tokens[0].value == "{" and rhs_tokens[-1].value == "}":
        elements: list[dict[str, Any]] = []
        entries: list[dict[str, Any]] = []
        for part in _split_source_expression(rhs_tokens[1:-1]):
            if not part:
                return None, "EMPTY_TABLE_ELEMENT"
            equal_index = _source_top_level_operator(part, {"="})
            if equal_index is not None:
                key = _source_key_value(part[:equal_index])
                value, proof = source_rhs_value(part[equal_index + 1:])
                if key is None or value is None:
                    return None, "UNSUPPORTED_TABLE_ENTRY"
                entries.append({"key": key, "value": value})
                if not proof.startswith("source-bounded"):
                    return None, "UNSUPPORTED_TABLE_ENTRY_VALUE"
            else:
                value, proof = source_rhs_value(part)
                if value is None:
                    return None, "UNSUPPORTED_TABLE_ELEMENT"
                elements.append(value)
                if not proof.startswith("source-bounded"):
                    return None, "UNSUPPORTED_TABLE_ELEMENT_VALUE"
        return {"kind": "table", "elements": elements, "entries": entries}, "source-bounded-table"
    if rhs_tokens[0].value == "function":
        token_hash = sha256_bytes("\x1f".join(item.kind + ":" + item.value for item in rhs_tokens).encode("utf-8"))
        return {"kind": "function-ref", "name": None, "bodyTokenHash": token_hash}, "source-bounded-function-ref"
    literal = _source_literal_value(rhs_tokens[0]) if len(rhs_tokens) == 1 else None
    if literal is not None:
        return literal, "source-bounded-literal"
    symbol = _source_symbol_value(rhs_tokens)
    if symbol is not None:
        return symbol, "source-bounded-symbol"
    if len(rhs_tokens) >= 3 and rhs_tokens[0].kind == "ident":
        callee_end = 0
        while (
            callee_end + 2 < len(rhs_tokens)
            and rhs_tokens[callee_end + 1].value in (".", ":")
            and rhs_tokens[callee_end + 2].kind == "ident"
        ):
            callee_end += 2
        if callee_end + 1 >= len(rhs_tokens) or rhs_tokens[callee_end + 1].value != "(":
            callee_end = -1
        close = (
            matching_index(rhs_tokens, callee_end + 1, "(", ")")
            if callee_end >= 0
            else -1
        )
        callee = _source_symbol_value(rhs_tokens[:callee_end + 1]) if callee_end >= 0 else None
        if callee is not None and close == len(rhs_tokens) - 1:
            args: list[dict[str, Any]] = []
            for part in _split_source_expression(rhs_tokens[callee_end + 2:close]):
                value, proof = source_rhs_value(part)
                if value is None or not proof.startswith("source-bounded"):
                    return None, "UNSUPPORTED_CALL_ARGUMENT"
                args.append(value)
            return {
                "kind": "expression",
                "op": "call",
                "callee": callee["name"],
                "args": args,
            }, "source-bounded-call"
    binary_index = _source_top_level_operator(
        rhs_tokens,
        {"+", "-", "*", "/", "%", "^", "..", "==", "~=", "<", ">", "<=", ">=", "and", "or"},
    )
    if binary_index is not None and 0 < binary_index < len(rhs_tokens) - 1:
        left, left_proof = source_rhs_value(rhs_tokens[:binary_index])
        right, right_proof = source_rhs_value(rhs_tokens[binary_index + 1:])
        if left is not None and right is not None and left_proof.startswith("source-bounded") and right_proof.startswith("source-bounded"):
            return {
                "kind": "expression",
                "op": rhs_tokens[binary_index].value,
                "args": [left, right],
            }, "source-bounded-expression"
    if rhs_tokens[0].value in {"-", "not", "#"}:
        operand, proof = source_rhs_value(rhs_tokens[1:])
        if operand is not None and proof.startswith("source-bounded"):
            return {"kind": "expression", "op": rhs_tokens[0].value, "args": [operand]}, "source-bounded-expression"
    return None, "SOURCE_TOKEN_EXPRESSION_ONLY"


def _canonical_index_text(value: Any) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, float) and value.is_integer():
        return str(int(value))
    return str(value)


def _canonical_member_target(base: str | None, key: Any) -> str | None:
    if not base or key is None:
        return None
    text = _canonical_index_text(key)
    if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", text):
        return f"{base}.{text}"
    return f"{base}[{text}]"


def source_block_depths(tokens: list[Token]) -> list[int]:
    """Return lexical Lua block depth before each token.

    Parentheses/braces are tracked separately by source_assignments.  This
    stack covers function/if/do/while/for/repeat so assignments in a root
    control block or a function body cannot masquerade as chunk-level units.
    """
    stack: list[tuple[str, int]] = []
    depths: list[int] = []
    for index, token in enumerate(tokens):
        depths.append(len(stack))
        value = token.value
        if value in ("for", "while"):
            stack.append((f"{value}_header", index))
        elif value == "do":
            if stack and stack[-1][0] in ("for_header", "while_header"):
                kind, opener = stack.pop()
                stack.append((kind[:-7], opener))
            else:
                stack.append(("do", index))
        elif value in ("function", "if", "repeat"):
            stack.append((value, index))
        elif value == "end":
            if stack and stack[-1][0] != "repeat":
                stack.pop()
        elif value == "until":
            if stack and stack[-1][0] == "repeat":
                stack.pop()
    return depths


def _lhs_segments(tokens: list[Token], left_end: int) -> list[tuple[int, int]]:
    """Split a statement LHS into symbol/dotted/indexed segments."""
    if left_end < 0:
        return []
    segments: list[tuple[int, int]] = []
    segment_end = left_end
    delimiter_depth = 0
    cursor = left_end
    while cursor >= 0:
        if (
            delimiter_depth == 0
            and tokens[cursor].line < tokens[left_end].line
        ):
            break
        value = tokens[cursor].value
        if value in (")", "]", "}"):
            delimiter_depth += 1
        elif value in ("(", "[", "{"):
            delimiter_depth = max(0, delimiter_depth - 1)
        elif delimiter_depth == 0 and value == ",":
            segments.append((cursor + 1, segment_end))
            segment_end = cursor - 1
        elif delimiter_depth == 0 and value in (
            ";", "local", "return", "then", "do", "else", "elseif", "end", "repeat",
        ):
            break
        cursor -= 1
    if segment_end >= cursor + 1:
        segments.append((cursor + 1, segment_end))
    segments.reverse()
    return segments


def source_assignment_target(tokens: list[Token], left_end: int, left_start: int = 0) -> str:
    if left_end < 0:
        return "<complex>"
    boundary = max(0, left_start)
    if tokens[left_end].kind == "ident":
        cursor = left_end
        while (
            cursor - 2 >= boundary
            and tokens[cursor - 1].value in (".", ":")
            and tokens[cursor - 2].kind == "ident"
        ):
            cursor -= 2
        return "".join(tokens[item].value for item in range(cursor, left_end + 1))
    if tokens[left_end].value == "]":
        depth = 0
        open_index = None
        for cursor in range(left_end, boundary - 1, -1):
            if tokens[cursor].value == "]":
                depth += 1
            elif tokens[cursor].value == "[":
                depth -= 1
                if depth == 0:
                    open_index = cursor
                    break
        if open_index is not None:
            base = source_assignment_target(tokens, open_index - 1, left_start)
            key_value, _ = source_rhs_value(tokens[open_index + 1:left_end])
            if base != "<complex>" and key_value is not None:
                if key_value.get("kind") == "literal":
                    key = _canonical_index_text(key_value.get("value"))
                elif key_value.get("kind") == "symbol":
                    key = str(key_value.get("name"))
                else:
                    key = None
                if key is not None:
                    return f"{base}[{key}]"
    return "<complex>"


def source_assignments(
    tokens: list[Token],
    declarations: list[dict[str, Any]],
) -> list[dict[str, Any]]:
    assignments: list[dict[str, Any]] = []
    delimiter_depth = 0
    block_depths = source_block_depths(tokens)
    for index, token in enumerate(tokens):
        if token.value in ("(", "[", "{"):
            delimiter_depth += 1
            continue
        if token.value in (")", "]", "}"):
            delimiter_depth = max(0, delimiter_depth - 1)
            continue
        if token.value != "=":
            continue
        # Equals signs inside keyed/nested table constructors are table
        # entries.  Only statement-level equals signs become assignment
        # units; the RHS parser consumes the nested entries recursively.
        if delimiter_depth != 0:
            continue
        if index == 0 or tokens[index - 1].value in {"=", "<", ">", "~"}:
            continue
        left_end = index - 1
        lhs_segments = _lhs_segments(tokens, left_end)
        if not lhs_segments:
            lhs_segments = [(left_end, left_end)]
        targets = [
            source_assignment_target(tokens, segment_end, segment_start)
            for segment_start, segment_end in lhs_segments
        ]
        if not targets:
            targets = ["<complex>"]
        rhs_index = index + 1
        rhs_end = rhs_index
        depth = 0
        while rhs_end < len(tokens):
            value = tokens[rhs_end].value
            if value in ("(", "[", "{"):
                depth += 1
            elif value in (")", "]", "}"):
                if depth == 0:
                    break
                depth -= 1
            if (
                rhs_end > rhs_index
                and depth == 0
                and tokens[rhs_end].line > token.line
                and value not in (")", "]", "}")
            ):
                break
            if depth == 0 and value in ("end", "else", "elseif", "until"):
                break
            rhs_end += 1
        rhs_tokens = tokens[rhs_index:rhs_end]
        rhs_canonical = "\x1f".join(
            f"{item.kind}:{item.value}" for item in rhs_tokens
        ).encode("utf-8")
        rhs_callees = [
            rhs_tokens[item].value
            for item in range(len(rhs_tokens) - 1)
            if (
                rhs_tokens[item].kind == "ident"
                and rhs_tokens[item + 1].value == "("
            )
        ]
        rhs_callee = None
        rhs_kind = "expression"
        if rhs_index < len(tokens) and tokens[rhs_index].value == "function":
            rhs_kind = "function"
        elif (
            rhs_index + 1 < len(tokens)
            and tokens[rhs_index].kind == "ident"
            and tokens[rhs_index + 1].value == "("
        ):
            rhs_kind = "call"
            rhs_callee = tokens[rhs_index].value
        rhs_value, rhs_value_proof = source_rhs_value(rhs_tokens)
        function_id = enclosing_function(declarations, index)
        for target in targets:
            per_target_value = rhs_value if len(targets) == 1 else None
            per_target_proof = (
                rhs_value_proof
                if len(targets) == 1
                else "SOURCE_MULTI_ASSIGNMENT_UNPROVEN"
            )
            assignments.append({
                "line": token.line,
                "column": token.column,
                "sourceStart": token.start,
                "sourceEnd": tokens[rhs_end - 1].end if rhs_end > rhs_index else token.end,
                "functionId": function_id,
                "scope": "top-level" if function_id is None else "function",
                "blockDepth": block_depths[index],
                "assignmentKind": (
                    "dispatch-assignment"
                    if (
                        target.startswith("Event_")
                        or target.startswith("State")
                        or "Dispatch" in target
                    )
                    else "assignment"
                ),
                "target": target,
                "rhsKind": rhs_kind,
                "rhsCallee": rhs_callee,
                "rhsCallees": rhs_callees,
                "rhsValue": per_target_value,
                "valueProof": per_target_proof,
                "rhsTokenCount": len(rhs_tokens),
                "rhsTokenHash": sha256_bytes(rhs_canonical),
                "rhsStartIndex": rhs_index,
                "rhsEndIndex": rhs_end,
                "tokenIndex": index,
                "lhsTargetCount": len(targets),
            })
    return assignments


def source_semantic_ir(path: Path, expected_version: str) -> dict[str, Any]:
    raw = path.read_bytes()
    try:
        text = raw.decode("utf-8-sig", errors="strict")
    except UnicodeDecodeError as exc:
        return {
            "adapterVersion": ADAPTER_VERSION,
            "representation": "utf8-hks-source",
            "path": str(path.resolve()),
            "length": len(raw),
            "sha256": sha256_bytes(raw),
            "requestedGameVersion": expected_version,
            "status": "FAIL",
            "failure": {
                "offset": exc.start,
                "offsetHex": f"0x{exc.start:X}",
                "expected": "UTF-8 HKS source",
                "observedHex": bounded_bytes(raw, exc.start).hex(" "),
                "message": str(exc),
            },
        }
    text_lines = text.splitlines()
    base: dict[str, Any] = {
        "adapterVersion": ADAPTER_VERSION,
        "representation": "utf8-hks-source",
        "path": str(path.resolve()),
        "length": len(raw),
        "sha256": sha256_bytes(raw),
        "requestedGameVersion": expected_version,
        "status": "FAIL",
        "sourceHeader": text_lines[:8],
        "declaredVersion": next(
            (int(match.group(1)) for match in re.finditer(r"(?im)^\s*--\s*Version\s+(\d+)", text)),
            None,
        ),
        "semantic": {
            "functions": [],
            "functionSummary": {},
            "states": [],
            "stateHandlers": [],
            "dispatch": [],
            "callSites": [],
            "assignments": [],
        },
        "validation": None,
        "mapping": {
            "confidence": "source-only; not a compiled-V equivalence claim",
        },
    }
    try:
        tokens = lex_hks(text)
        function_end = validate_source_blocks(tokens)
        declarations, name_indices = parse_function_declarations(tokens, function_end)
        calls = source_call_sites(tokens, declarations, name_indices)
        assignments = source_assignments(tokens, declarations)
        states: list[dict[str, Any]] = []
        for index, token in enumerate(tokens[:-1]):
            if token.value == "state" and tokens[index + 1].kind == "ident":
                if index + 2 >= len(tokens) or tokens[index + 2].value != "(":
                    states.append({
                        "id": len(states),
                        "name": tokens[index + 1].value,
                        "line": token.line,
                        "column": token.column,
                        "functionId": enclosing_function(declarations, index),
                    })
        named = [item for item in declarations if not item["name"].startswith("<anonymous@")]
        state_handlers = [
            {
                "functionId": item["id"],
                "name": item["name"],
                "line": item["line"],
                "start": item["start"],
                "end": item["end"],
            }
            for item in named
            if state_handler_name(item["name"])
        ]
        by_name: dict[str, list[int]] = {}
        for item in named:
            by_name.setdefault(item["name"], []).append(item["id"])
        duplicate_names = {
            name: ids for name, ids in sorted(by_name.items()) if len(ids) > 1
        }
        invalid_call_lines = [
            call for call in calls
            if call["line"] < 1 or call["line"] > len(text_lines)
        ]
        base["semantic"] = {
            "functions": declarations,
            "functionSummary": {
                "functionOccurrences": len(declarations),
                "namedFunctionRecords": len(named),
                "uniqueNamedFunctions": len(by_name),
                "duplicateNamedFunctions": duplicate_names,
            },
            "states": states,
            "stateHandlers": state_handlers,
            "dispatch": [call for call in calls if call["kind"] == "dispatch"],
            "callSites": calls,
            "assignments": assignments,
        }
        base["validation"] = {
            "tokenCount": len(tokens),
            "functionCount": len(declarations),
            "functionBoundaryCount": len(function_end),
            "duplicateFunctionNames": duplicate_names,
            "invalidCallSiteLines": invalid_call_lines,
            "sourceLineCount": len(text_lines),
            "status": (
                "PASS_WITH_DUPLICATE_NAMES"
                if duplicate_names and not invalid_call_lines
                else "PASS"
                if not duplicate_names and not invalid_call_lines
                else "FAIL"
            ),
        }
        if invalid_call_lines:
            base["failure"] = {
                "offset": invalid_call_lines[0]["sourceStart"],
                "offsetHex": f"0x{invalid_call_lines[0]['sourceStart']:X}",
                "expected": "call-site line inside source line table",
                "observedHex": "",
                "message": "A call-site line is outside the source line range.",
            }
            return base
        base["status"] = "PASS"
        return base
    except ParseFailure as failure:
        base["failure"] = failure.as_dict()
        return base


def parse_compiled(path: Path, expected_version: str) -> dict[str, Any]:
    data = path.read_bytes()
    base: dict[str, Any] = {
        "adapterVersion": ADAPTER_VERSION,
        "representation": "compiled-hks-luaq",
        "path": str(path.resolve()),
        "length": len(data),
        "sha256": sha256_bytes(data),
        "requestedGameVersion": expected_version,
        "status": "FAIL",
        "header": None,
        "root": None,
        "semantic": None,
        "footer": None,
        "failure": None,
    }
    try:
        if expected_version != SUPPORTED_GAME_VERSION:
            raise ParseFailure(
                0,
                f"supported adapter game version {SUPPORTED_GAME_VERSION}",
                expected_version.encode("utf-8"),
                "This HKS v14 adapter is intentionally version-scoped.",
            )
        parser = HksCompiledParser(data, expected_version)
        header, root, semantic, footer = parser.parse()
        base["header"] = header
        base["root"] = root
        base["semantic"] = semantic
        base["footer"] = footer
        base["status"] = "PASS"
        base["eofOffset"] = len(data)
        return base
    except ParseFailure as failure:
        base["failure"] = failure.as_dict()
        return base


def parse_any(path: Path, version: str) -> dict[str, Any]:
    data = path.read_bytes()
    if data.startswith(HKS_MAGIC):
        return parse_compiled(path, version)
    return source_semantic_ir(path, version)


def write_json(path: Path, value: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(value, ensure_ascii=False, indent=2, sort_keys=True, allow_nan=False) + "\n",
        encoding="utf-8",
    )


def function_name_mapping(vanilla: dict[str, Any], author: dict[str, Any], current: dict[str, Any] | None) -> dict[str, Any]:
    def unique_names(ir: dict[str, Any]) -> dict[str, list[int]]:
        result: dict[str, list[int]] = {}
        for function in ir.get("semantic", {}).get("functions", []):
            # Compiled IR contains the synthetic root; source IR does not.
            # Cross-representation names are always child/function identities.
            if function.get("parentFunctionId") is None:
                continue
            name = function.get("name")
            if name and not name.startswith("<anonymous@"):
                result.setdefault(name, []).append(function["id"])
        return result

    maps = {
        "vanilla": unique_names(vanilla),
        "author": unique_names(author),
        "current": unique_names(current) if current else {},
    }
    common = sorted(set(maps["vanilla"]) & set(maps["author"]))
    unresolved = sorted(set(maps["author"]) - set(maps["vanilla"]))
    ambiguous = sorted(name for name, ids in maps["vanilla"].items() if len(ids) != 1)
    return {
        "vanillaNamedFunctions": len(maps["vanilla"]),
        "authorNamedFunctions": len(maps["author"]),
        "currentNamedFunctions": len(maps["current"]),
        "nameIntersectionCount": len(common),
        "authorNamesAbsentFromV": unresolved,
        "ambiguousVNames": ambiguous,
        "directFunctionNameMapping": not unresolved and not ambiguous,
    }


def _is_compiled_ir(ir: dict[str, Any]) -> bool:
    return ir.get("representation") == "compiled-hks-luaq"


def _callee_terminal(value: str | None) -> str | None:
    if value is None:
        return None
    if ":" in value:
        return value.rsplit(":", 1)[1]
    return value


def _callee_equal(left: str | None, right: str | None) -> bool:
    if left == right:
        return True
    return (
        left is not None
        and right is not None
        and _callee_terminal(left) == _callee_terminal(right)
        and (":" in left or ":" in right)
    )


def _ir_units(ir: dict[str, Any]) -> tuple[dict[str, dict[str, Any]], dict[int, str]]:
    compiled = _is_compiled_ir(ir)
    units: dict[str, dict[str, Any]] = {}
    id_to_key: dict[int, str] = {}
    occurrence_by_name: dict[str, int] = {}
    for function in ir.get("semantic", {}).get("functions", []):
        if compiled and function.get("parentFunctionId") is None:
            continue
        name = function.get("name")
        if not name or str(name).startswith("<anonymous@"):
            continue
        occurrence = occurrence_by_name.get(name, 0)
        occurrence_by_name[name] = occurrence + 1
        key = f"{name}#{occurrence}"
        units[key] = {
            "key": key,
            "name": name,
            "occurrence": occurrence,
            "id": function["id"],
            "lineBegin": function.get("lineBegin", function.get("line")),
            "lineEnd": function.get("lineEnd", function.get("end")),
            "bodyTokenHash": function.get("bodyTokenHash"),
            "bodyTokenCount": function.get("bodyTokenCount"),
            "calls": [],
            "dispatch": [],
        }
        id_to_key[function["id"]] = key
    for call in ir.get("semantic", {}).get("callSites", []):
        key = id_to_key.get(call.get("functionId"))
        if key is not None:
            units[key]["calls"].append(call)
    for unit in units.values():
        unit["calls"].sort(
            key=lambda item: (
                item.get(
                    "instructionIndex",
                    item.get("callEndIndex", item.get("tokenIndex", 0)),
                ),
                item.get("sourceStart", item.get("instructionOffset", 0)),
            )
        )
        unit["dispatch"] = [
            call for call in unit["calls"] if call.get("kind") == "dispatch"
        ]
        unit["callCount"] = len(unit["calls"])
        unit["dispatchCount"] = len(unit["dispatch"])
    return units, id_to_key


def _top_level_calls(ir: dict[str, Any], id_to_key: dict[int, str]) -> list[dict[str, Any]]:
    nested_function_ids = {
        function["id"]
        for function in ir.get("semantic", {}).get("functions", [])
        if (
            _is_compiled_ir(ir)
            and function.get("parentFunctionId") is not None
        )
        or (
            not _is_compiled_ir(ir)
            and function.get("id") is not None
        )
    }
    return sorted(
        [
            call for call in ir.get("semantic", {}).get("callSites", [])
            if call.get("functionId") not in nested_function_ids
        ],
        key=lambda item: (
            item.get(
                "instructionIndex",
                item.get("callEndIndex", item.get("tokenIndex", 0)),
            ),
            item.get("sourceStart", item.get("instructionOffset", 0)),
        ),
    )


def _top_level_assignment_units(
    ir: dict[str, Any],
    id_to_key: dict[int, str],
) -> dict[str, dict[str, Any]]:
    nested_function_ids = {
        function["id"]
        for function in ir.get("semantic", {}).get("functions", [])
        if (
            _is_compiled_ir(ir)
            and function.get("parentFunctionId") is not None
        )
        or (
            not _is_compiled_ir(ir)
            and function.get("id") is not None
        )
    }
    function_names = {
        str(function.get("name"))
        for function in ir.get("semantic", {}).get("functions", [])
        if function.get("name") and not str(function.get("name")).startswith("<anonymous@")
    }

    def canonical_kind(item: dict[str, Any]) -> str:
        target = str(item.get("target") or "")
        if item.get("assignmentKind") == "dispatch-assignment" or target.startswith(("Event_", "State_")):
            return "dispatch-assignment"
        return "assignment"

    assignments = [
        item
        for item in ir.get("semantic", {}).get("assignments", [])
        if item.get("target")
        and item.get("functionId") not in nested_function_ids
        and (
            _is_compiled_ir(ir)
            or item.get("blockDepth", 0) == 0
        )
        and not (
            _is_compiled_ir(ir)
            and item.get("assignmentKind") in {"table-assignment", "field-assignment"}
        )
        and not (
            not _is_compiled_ir(ir)
            and item.get("rhsKind") == "function"
        )
        and not (
            _is_compiled_ir(ir)
            and isinstance(item.get("rhsOrigin"), dict)
            and item["rhsOrigin"].get("kind") in {"closure", "function-ref"}
            and item.get("target") in function_names
        )
    ]
    assignments.sort(
        key=lambda item: (
            item.get("instructionIndex", item.get("tokenIndex", 0)),
            item.get("sourceStart", item.get("instructionOffset", 0)),
        )
    )
    occurrences: dict[str, int] = {}
    units: dict[str, dict[str, Any]] = {}
    for assignment in assignments:
        target = str(assignment["target"])
        occurrence = occurrences.get(target, 0)
        occurrences[target] = occurrence + 1
        key = f"top-assignment:{target}#{occurrence}"
        origin = assignment.get("rhsOrigin")
        units[key] = {
            "key": key,
            "target": target,
            "occurrence": occurrence,
            "assignmentKind": canonical_kind(assignment),
            "rhsKind": assignment.get("rhsKind"),
            "rhsCallee": assignment.get("rhsCallee"),
            "rhsCallees": assignment.get("rhsCallees", []),
            "rhsValue": _normalize_canonical_value(assignment.get("rhsValue")),
            "rhsTokenHash": assignment.get("rhsTokenHash"),
            "rhsTokenCount": assignment.get("rhsTokenCount"),
            "rhsOrigin": origin,
            "rhsOriginName": origin_label(origin) if isinstance(origin, dict) else None,
            "valueProof": assignment.get("valueProof"),
            "line": assignment.get("line"),
        }
    return units


def _table_element_units(
    ir: dict[str, Any],
    id_to_key: dict[int, str],
) -> dict[str, dict[str, Any]]:
    """Emit first-level table-member units with nested values kept intact."""
    compiled = _is_compiled_ir(ir)
    candidates: list[dict[str, Any]] = []
    if compiled:
        for item in ir.get("semantic", {}).get("assignments", []):
            function_id = item.get("functionId")
            if function_id in id_to_key:
                continue
            if item.get("assignmentKind") == "table-assignment" and item.get("target"):
                candidates.append(item)
            elif item.get("assignmentKind") == "global-assignment":
                value = item.get("rhsValue")
                if isinstance(value, dict) and value.get("kind") == "table":
                    base = item.get("target")
                    for index, element in enumerate(value.get("elements", [])):
                        target = _canonical_member_target(base, index)
                        if target:
                            candidates.append({
                                **item,
                                "target": target,
                                "rhsValue": element,
                                "assignmentKind": "table-element",
                            })
                    for entry in value.get("entries", []):
                        key_value = entry.get("key", {}).get("value") if isinstance(entry.get("key"), dict) else None
                        target = _canonical_member_target(base, key_value)
                        if target:
                            candidates.append({
                                **item,
                                "target": target,
                                "rhsValue": entry.get("value"),
                                "assignmentKind": "table-element",
                            })
    else:
        for item in _top_level_assignment_units(ir, id_to_key).values():
            target = item.get("target")
            value = item.get("rhsValue")
            if isinstance(target, str) and ("." in target or "[" in target):
                candidates.append({**item, "assignmentKind": "table-element"})
            if not isinstance(value, dict) or value.get("kind") != "table":
                continue
            for index, element in enumerate(value.get("elements", [])):
                child_target = _canonical_member_target(target, index)
                if child_target:
                    candidates.append({
                        **item,
                        "target": child_target,
                        "rhsValue": element,
                        "assignmentKind": "table-element",
                    })
            for entry in value.get("entries", []):
                key_value = entry.get("key", {}).get("value") if isinstance(entry.get("key"), dict) else None
                child_target = _canonical_member_target(target, key_value)
                if child_target:
                    candidates.append({
                        **item,
                        "target": child_target,
                        "rhsValue": entry.get("value"),
                        "assignmentKind": "table-element",
                    })
    occurrences: dict[str, int] = {}
    units: dict[str, dict[str, Any]] = {}
    for item in sorted(candidates, key=lambda value: (
        str(value.get("target")),
        value.get("instructionIndex", value.get("tokenIndex", 0)),
        value.get("line", 0),
    )):
        target = item.get("target")
        if not target:
            continue
        occurrence = occurrences.get(str(target), 0)
        occurrences[str(target)] = occurrence + 1
        key = f"table-element:{target}#{occurrence}"
        units[key] = {
            "key": key,
            "unitType": "table-element",
            "target": target,
            "occurrence": occurrence,
            "assignmentKind": item.get("assignmentKind"),
            "rhsValue": _normalize_canonical_value(item.get("rhsValue")),
            "keyValue": item.get("keyValue"),
            "valueProof": item.get("valueProof"),
            "line": item.get("line"),
        }
    return units


def _assignment_target_family(target: str | None) -> str | None:
    if not isinstance(target, str) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", target):
        return None
    if "_" not in target:
        return None
    return target.rsplit("_", 1)[0]


def _assignment_families_compatible(left: str, right: str) -> tuple[bool, str | None]:
    left_family = _assignment_target_family(left)
    right_family = _assignment_target_family(right)
    if left_family is None or right_family is None:
        return False, None
    if left_family == right_family and left_family.count("_") >= 1:
        return True, left_family
    # Some decompilers concatenate the final semantic token differently
    # (ISENABLE_TRANCEEND versus ISENABLE_TRANCESTOP).  Accept only a shared
    # multi-token prefix, never a one-token broad family such as ISENABLE.
    common = ""
    for left_char, right_char in zip(left, right):
        if left_char != right_char:
            break
        common += left_char
    common = common.rstrip("_")
    if common.count("_") >= 1 and (
        common == left_family
        or common == right_family
        or common.startswith(left_family + "_")
        or common.startswith(right_family + "_")
    ):
        return True, common
    return False, None


def _derive_assignment_target_aliases(
    left_units: dict[str, dict[str, Any]],
    right_units: dict[str, dict[str, Any]],
) -> list[dict[str, Any]]:
    """Find representation-name aliases by exact value + enum family.

    Compiled HKS constants and decompiled source frequently use different
    descriptive suffixes (for example DAMAGE_ELEMENT_BLIGHT versus
    DAMAGE_ELEMENT_ROT).  An alias is accepted only when the family and the
    complete canonical RHS value identify exactly one right-side declaration;
    it is emitted as evidence rather than silently treated as equal text.
    """
    left_targets = {
        str(item.get("target"))
        for item in left_units.values()
        if item.get("target")
    }
    right_items = list(right_units.values())
    aliases: list[dict[str, Any]] = []
    for target in sorted(left_targets):
        if any(item.get("target") == target for item in right_items):
            continue
        family = _assignment_target_family(target)
        if family is None:
            continue
        left_values = {
            json.dumps(item.get("rhsValue"), ensure_ascii=False, sort_keys=True, allow_nan=False)
            for item in left_units.values()
            if item.get("target") == target
        }
        if len(left_values) != 1:
            continue
        left_value_signature = next(iter(left_values))
        candidates = [
            item for item in right_items
            if isinstance(item.get("target"), str)
            and _assignment_families_compatible(target, item["target"])[0]
            and json.dumps(item.get("rhsValue"), ensure_ascii=False, sort_keys=True, allow_nan=False)
            == left_value_signature
        ]
        candidate_targets = sorted({str(item.get("target")) for item in candidates if item.get("target")})
        if len(candidate_targets) != 1:
            continue
        compatible, compatible_family = _assignment_families_compatible(target, candidate_targets[0])
        if not compatible:
            continue
        aliases.append({
            "fromTarget": target,
            "toTarget": candidate_targets[0],
            "family": compatible_family or family,
            "rhsValue": json.loads(left_value_signature),
            "candidateCount": len(candidate_targets),
            "proof": "exact canonical RHS value and unique assignment-family candidate",
        })
    return aliases


def _alias_lookup(records: list[dict[str, Any]]) -> dict[str, str]:
    return {str(item["fromTarget"]): str(item["toTarget"]) for item in records}


def _apply_assignment_aliases(
    units: dict[str, dict[str, Any]],
    aliases: dict[str, str],
) -> dict[str, dict[str, Any]]:
    if not aliases:
        return units
    result: dict[str, dict[str, Any]] = {}
    occurrences: dict[tuple[str, str], int] = {}
    for key, item in sorted(units.items()):
        target = item.get("target")
        if not isinstance(target, str):
            result[key] = item
            continue
        canonical_target = aliases.get(target, target)
        namespace = "top-assignment" if key.startswith("top-assignment:") else "table-element" if key.startswith("table-element:") else "other"
        occurrence_key = (namespace, canonical_target)
        occurrence = occurrences.get(occurrence_key, 0)
        occurrences[occurrence_key] = occurrence + 1
        updated = dict(item)
        if canonical_target != target:
            updated["originalTarget"] = target
            updated["targetAlias"] = canonical_target
            updated["target"] = canonical_target
        if key.startswith("top-assignment:"):
            new_key = f"top-assignment:{canonical_target}#{occurrence}"
        elif key.startswith("table-element:"):
            new_key = f"table-element:{canonical_target}#{occurrence}"
        else:
            new_key = key
        updated["key"] = new_key
        result[new_key] = updated
    return result


def _compare_top_level_assignments(
    left: dict[str, Any],
    right: dict[str, Any],
    left_ids: dict[int, str],
    right_ids: dict[int, str],
    label: str,
) -> dict[str, Any]:
    left_units = _top_level_assignment_units(left, left_ids)
    right_units = _top_level_assignment_units(right, right_ids)
    target_alias_records = _derive_assignment_target_aliases(left_units, right_units)
    left_units = _apply_assignment_aliases(left_units, _alias_lookup(target_alias_records))
    left_keys = set(left_units)
    right_keys = set(right_units)
    common = sorted(left_keys & right_keys)
    left_only = sorted(left_keys - right_keys)
    right_only = sorted(right_keys - left_keys)
    kind_mismatches = []
    source_value_mismatches = []
    semantic_value_mismatches = []
    unproven_value_units = []
    for key in common:
        litem = left_units[key]
        ritem = right_units[key]
        if litem.get("assignmentKind") != ritem.get("assignmentKind"):
            kind_mismatches.append({
                "key": key,
                "left": litem.get("assignmentKind"),
                "right": ritem.get("assignmentKind"),
            })
        if (
            litem.get("rhsTokenHash")
            and ritem.get("rhsTokenHash")
            and litem["rhsTokenHash"] != ritem["rhsTokenHash"]
        ):
            source_value_mismatches.append({
                "key": key,
                "leftRhsTokenHash": litem["rhsTokenHash"],
                "rightRhsTokenHash": ritem["rhsTokenHash"],
                "leftRhsCallees": litem.get("rhsCallees", []),
                "rightRhsCallees": ritem.get("rhsCallees", []),
            })
        left_value = litem.get("rhsValue")
        right_value = ritem.get("rhsValue")
        if left_value is not None and right_value is not None and left_value != right_value:
            semantic_value_mismatches.append({
                "key": key,
                "leftRhsValue": left_value,
                "rightRhsValue": right_value,
            })
        if left_value is None or right_value is None:
            unproven_value_units.append({
                "key": key,
                "target": litem.get("target"),
                "leftValueProof": litem.get("valueProof"),
                "rightValueProof": ritem.get("valueProof"),
                "leftRhsTokenHash": litem.get("rhsTokenHash"),
                "rightRhsTokenHash": ritem.get("rhsTokenHash"),
            })
    event_targets = sorted({
        item["target"] for item in left_units.values()
        if item["target"].startswith("Event_")
    } | {
        item["target"] for item in right_units.values()
        if item["target"].startswith("Event_")
    })
    event_coverage = [
        {
            "target": target,
            "leftOccurrences": sum(1 for item in left_units.values() if item["target"] == target),
            "rightOccurrences": sum(1 for item in right_units.values() if item["target"] == target),
            "leftPresent": any(item["target"] == target for item in left_units.values()),
            "rightPresent": any(item["target"] == target for item in right_units.values()),
        }
        for target in event_targets
    ]
    missing_left_event_targets = [
        item["target"] for item in event_coverage
        if item["leftPresent"] and not item["rightPresent"]
    ]
    return {
        "label": label,
        "leftAssignmentCount": len(left_units),
        "rightAssignmentCount": len(right_units),
        "commonAssignmentOccurrences": len(common),
        "leftOnlyAssignmentUnits": left_only,
        "rightOnlyAssignmentUnits": right_only,
        "kindMismatches": kind_mismatches,
        "sourceValueMismatches": source_value_mismatches,
        "semanticValueMismatches": semantic_value_mismatches,
        "unprovenValueUnits": unproven_value_units,
        "eventAssignmentCoverage": event_coverage,
        "missingLeftEventTargets": missing_left_event_targets,
        "targetAliases": target_alias_records,
        "status": "PASS" if not missing_left_event_targets and not kind_mismatches and not unproven_value_units else "CHANGED",
    }


def _call_sequence_mismatches(
    left_calls: list[dict[str, Any]],
    right_calls: list[dict[str, Any]],
    limit: int = 64,
) -> list[dict[str, Any]]:
    mismatches: list[dict[str, Any]] = []
    for index, (left, right) in enumerate(zip(left_calls, right_calls)):
        if (
            not _callee_equal(left.get("callee"), right.get("callee"))
            or left.get("kind") != right.get("kind")
        ):
            mismatches.append({
                "index": index,
                "left": {
                    "callee": left.get("callee"),
                    "kind": left.get("kind"),
                    "line": left.get("line"),
                    "instructionIndex": left.get("instructionIndex"),
                    "tokenIndex": left.get("tokenIndex"),
                },
                "right": {
                    "callee": right.get("callee"),
                    "kind": right.get("kind"),
                    "line": right.get("line"),
                    "instructionIndex": right.get("instructionIndex"),
                    "tokenIndex": right.get("tokenIndex"),
                },
            })
            if len(mismatches) >= limit:
                break
    return mismatches


def _compare_ir_pair(
    left: dict[str, Any],
    right: dict[str, Any],
    label: str,
    compare_source_body: bool,
) -> dict[str, Any]:
    left_units, left_ids = _ir_units(left)
    right_units, right_ids = _ir_units(right)
    left_keys = set(left_units)
    right_keys = set(right_units)
    common_keys = sorted(left_keys & right_keys)
    left_only = sorted(left_keys - right_keys)
    right_only = sorted(right_keys - left_keys)
    count_changed: list[dict[str, Any]] = []
    same_count_sequence_mismatches: list[dict[str, Any]] = []
    dispatch_mismatches: list[dict[str, Any]] = []
    body_changed: list[dict[str, Any]] = []
    for key in common_keys:
        lunit = left_units[key]
        runit = right_units[key]
        if lunit["callCount"] != runit["callCount"]:
            count_changed.append({
                "key": key,
                "name": lunit["name"],
                "occurrence": lunit["occurrence"],
                "leftCallCount": lunit["callCount"],
                "rightCallCount": runit["callCount"],
                "leftDispatchCount": lunit["dispatchCount"],
                "rightDispatchCount": runit["dispatchCount"],
            })
        else:
            mismatch = _call_sequence_mismatches(lunit["calls"], runit["calls"])
            if mismatch:
                same_count_sequence_mismatches.append({
                    "key": key,
                    "name": lunit["name"],
                    "occurrence": lunit["occurrence"],
                    "mismatches": mismatch,
                })
        dispatch_mismatch = _call_sequence_mismatches(
            lunit["dispatch"], runit["dispatch"]
        )
        if len(lunit["dispatch"]) != len(runit["dispatch"]) or dispatch_mismatch:
            dispatch_mismatches.append({
                "key": key,
                "name": lunit["name"],
                "occurrence": lunit["occurrence"],
                "leftDispatchCount": len(lunit["dispatch"]),
                "rightDispatchCount": len(runit["dispatch"]),
                "mismatches": dispatch_mismatch,
            })
        if (
            compare_source_body
            and lunit.get("bodyTokenHash")
            and runit.get("bodyTokenHash")
            and lunit["bodyTokenHash"] != runit["bodyTokenHash"]
        ):
            body_changed.append({
                "key": key,
                "name": lunit["name"],
                "occurrence": lunit["occurrence"],
                "leftBodyTokenHash": lunit["bodyTokenHash"],
                "rightBodyTokenHash": runit["bodyTokenHash"],
                "leftBodyTokenCount": lunit.get("bodyTokenCount"),
                "rightBodyTokenCount": runit.get("bodyTokenCount"),
            })
    left_top = _top_level_calls(left, left_ids)
    right_top = _top_level_calls(right, right_ids)
    top_mismatches = _call_sequence_mismatches(left_top, right_top)
    return {
        "label": label,
        "leftPath": left.get("path"),
        "rightPath": right.get("path"),
        "leftFunctionCount": len(left_units),
        "rightFunctionCount": len(right_units),
        "commonFunctionOccurrences": len(common_keys),
        "leftOnlyFunctionOccurrences": left_only,
        "rightOnlyFunctionOccurrences": right_only,
        "leftOnlyNames": sorted({left_units[key]["name"] for key in left_only}),
        "rightOnlyNames": sorted({right_units[key]["name"] for key in right_only}),
        "leftTotalCallSites": len(left.get("semantic", {}).get("callSites", [])),
        "rightTotalCallSites": len(right.get("semantic", {}).get("callSites", [])),
        "leftTopLevelCallSites": len(left_top),
        "rightTopLevelCallSites": len(right_top),
        "topLevelSequenceMismatches": top_mismatches,
        "sameCallCountFunctions": len(common_keys) - len(count_changed),
        "callCountChangedFunctions": count_changed,
        "sameCountSequenceMismatches": same_count_sequence_mismatches,
        "dispatchSequenceMismatches": dispatch_mismatches,
        "bodyChangedFunctions": body_changed,
        "status": (
            "PASS"
            if not top_mismatches
            and not same_count_sequence_mismatches
            and not dispatch_mismatches
            and not count_changed
            and not left_only
            and not right_only
            else "PASS_WITH_CHANGES"
        ),
    }


def _state_keys(ir: dict[str, Any], id_to_key: dict[int, str]) -> set[str]:
    return {
        id_to_key[item["functionId"]]
        for item in ir.get("semantic", {}).get("stateHandlers", [])
        if item.get("functionId") in id_to_key
    }


def _canonical_call(call: dict[str, Any]) -> dict[str, Any]:
    callee = call.get("callee")
    return {
        "callee": callee,
        "terminal": _callee_terminal(callee),
        "kind": call.get("kind"),
    }


def _canonical_call_sequence(calls: list[dict[str, Any]]) -> list[dict[str, Any]]:
    return [_canonical_call(call) for call in calls]


def _canonical_unit_equal(left: dict[str, Any] | None, right: dict[str, Any] | None) -> bool:
    if left is None or right is None:
        return left is right
    if left.get("unitType") != right.get("unitType"):
        return False
    if left.get("unitType") == "function":
        l_calls = left.get("calls", [])
        r_calls = right.get("calls", [])
        if len(l_calls) != len(r_calls):
            return False
        for l_call, r_call in zip(l_calls, r_calls):
            if l_call.get("kind") != r_call.get("kind") or not _callee_equal(
                l_call.get("callee"), r_call.get("callee")
            ):
                return False
        return bool(left.get("stateHandler")) == bool(right.get("stateHandler"))
    if left.get("unitType") == "top-call":
        return (
            left.get("kind") == right.get("kind")
            and _callee_equal(left.get("callee"), right.get("callee"))
        )
    if left.get("unitType") == "top-assignment":
        if (
            left.get("target") != right.get("target")
            or left.get("assignmentKind") != right.get("assignmentKind")
        ):
            return False
        if left.get("rhsValue") is None or right.get("rhsValue") is None:
            return False
        return left.get("rhsValue") == right.get("rhsValue")
    if left.get("unitType") == "table-element":
        return (
            left.get("target") == right.get("target")
            and left.get("rhsValue") is not None
            and right.get("rhsValue") is not None
            and left.get("rhsValue") == right.get("rhsValue")
        )
    return left == right


def _canonical_unit_map(ir: dict[str, Any]) -> tuple[dict[str, dict[str, Any]], dict[int, str]]:
    """Build the replay map keyed by function name#occurrence and top-level units."""
    units, id_to_key = _ir_units(ir)
    state_keys = _state_keys(ir, id_to_key)
    result: dict[str, dict[str, Any]] = {}
    for key, unit in units.items():
        result[key] = {
            "unitType": "function",
            "key": key,
            "name": unit.get("name"),
            "occurrence": unit.get("occurrence"),
            "calls": _canonical_call_sequence(unit.get("calls", [])),
            "dispatch": _canonical_call_sequence(unit.get("dispatch", [])),
            "stateHandler": key in state_keys,
            "lineBegin": unit.get("lineBegin"),
            "lineEnd": unit.get("lineEnd"),
            "bodyTokenHash": unit.get("bodyTokenHash"),
            "bodyTokenCount": unit.get("bodyTokenCount"),
        }
    for occurrence, call in enumerate(_top_level_calls(ir, id_to_key)):
        key = f"top-call#{occurrence}"
        result[key] = {
            "unitType": "top-call",
            "key": key,
            "occurrence": occurrence,
            **_canonical_call(call),
            "line": call.get("line"),
        }
    for key, assignment in _top_level_assignment_units(ir, id_to_key).items():
        result[key] = {
            "unitType": "top-assignment",
            "key": key,
            "target": assignment.get("target"),
            "occurrence": assignment.get("occurrence"),
            "assignmentKind": assignment.get("assignmentKind"),
            "rhsKind": assignment.get("rhsKind"),
            "rhsCallee": assignment.get("rhsCallee"),
            "rhsCallees": assignment.get("rhsCallees", []),
            "rhsValue": assignment.get("rhsValue"),
            "rhsTokenHash": assignment.get("rhsTokenHash"),
            "rhsTokenCount": assignment.get("rhsTokenCount"),
            "valueProof": assignment.get("valueProof"),
            "line": assignment.get("line"),
        }
    for key, element in _table_element_units(ir, id_to_key).items():
        result[key] = {
            "unitType": "table-element",
            "key": key,
            "target": element.get("target"),
            "occurrence": element.get("occurrence"),
            "assignmentKind": element.get("assignmentKind"),
            "rhsValue": element.get("rhsValue"),
            "keyValue": element.get("keyValue"),
            "valueProof": element.get("valueProof"),
            "line": element.get("line"),
        }
    return result, id_to_key


def _edge_delta(
    left: dict[str, dict[str, Any]],
    right: dict[str, dict[str, Any]],
    edge: str,
) -> list[dict[str, Any]]:
    changes: list[dict[str, Any]] = []
    for key in sorted(set(left) | set(right)):
        before = left.get(key)
        after = right.get(key)
        if not _canonical_unit_equal(before, after):
            changes.append({
                "key": key,
                "edge": edge,
                "operation": "add" if before is None else "delete" if after is None else "replace",
                "before": before,
                "after": after,
            })
    return changes


def _materialize_hks_delta(
    vanilla_map: dict[str, dict[str, Any]],
    repo_map: dict[str, dict[str, Any]],
    author_map: dict[str, dict[str, Any]],
    source_body_delta_keys: set[str],
) -> dict[str, Any]:
    """Materialize V->R and R->A operations, then replay them onto V."""
    r_minus_v = _edge_delta(vanilla_map, repo_map, "R-V")
    a_minus_r = _edge_delta(repo_map, author_map, "A-R")
    records: list[dict[str, Any]] = []
    for key in sorted(set(vanilla_map) | set(repo_map) | set(author_map) | source_body_delta_keys):
        before_v = vanilla_map.get(key)
        repo_value = repo_map.get(key)
        after_a = author_map.get(key)
        edge_vr = not _canonical_unit_equal(before_v, repo_value)
        edge_ra = not _canonical_unit_equal(repo_value, after_a)
        body_delta = key in source_body_delta_keys
        if not edge_vr and not edge_ra and not body_delta:
            continue
        operations: list[str] = []
        if edge_vr:
            operations.append("R-V")
        if edge_ra:
            operations.append("A-R")
        if body_delta:
            operations.append("source-body-delta")
        records.append({
            "key": key,
            "beforeV": before_v,
            "repoR": repo_value,
            "afterA": after_a,
            "operations": operations,
            "netOperation": "add" if before_v is None and after_a is not None
            else "delete" if before_v is not None and after_a is None
            else "replace" if not _canonical_unit_equal(before_v, after_a)
            else "no-canonical-change-source-body-only",
            "sourceBodyDelta": body_delta,
        })
    replay_map = dict(vanilla_map)
    for record in records:
        key = record["key"]
        if record["afterA"] is None:
            replay_map.pop(key, None)
        else:
            replay_map[key] = record["afterA"]
    missing: list[str] = []
    extra: list[str] = []
    mismatched: list[dict[str, Any]] = []
    for key in sorted(set(replay_map) | set(author_map)):
        replay_value = replay_map.get(key)
        author_value = author_map.get(key)
        if replay_value is None and author_value is not None:
            missing.append(key)
        elif replay_value is not None and author_value is None:
            extra.append(key)
        elif not _canonical_unit_equal(replay_value, author_value):
            mismatched.append({
                "key": key,
                "replayed": replay_value,
                "author": author_value,
            })
    return {
        "formula": "D_hks = (R - V) union (A - R); replay applies the materialized A target unit to V",
        "rMinusV": r_minus_v,
        "aMinusR": a_minus_r,
        "units": records,
        "dUnitCount": len(records),
        "replay": {
            "missingUnitsAfterReplay": missing,
            "extraUnitsAfterReplay": extra,
            "mismatchedUnitsAfterReplay": mismatched,
            "status": "PASS" if not missing and not extra and not mismatched else "FAIL",
        },
    }


def _assignment_inventory(ir: dict[str, Any], id_to_key: dict[int, str]) -> dict[str, Any]:
    units = _top_level_assignment_units(ir, id_to_key)
    proven = [key for key, item in units.items() if item.get("rhsValue") is not None]
    unproven = [
        {
            "key": key,
            "target": item.get("target"),
            "valueProof": item.get("valueProof"),
            "rhsTokenHash": item.get("rhsTokenHash"),
            "rhsTokenCount": item.get("rhsTokenCount"),
            "line": item.get("line"),
        }
        for key, item in units.items()
        if item.get("rhsValue") is None
    ]
    proof_counts: dict[str, int] = {}
    for item in units.values():
        proof = str(item.get("valueProof"))
        proof_counts[proof] = proof_counts.get(proof, 0) + 1
    return {
        "targetedTopLevelAssignmentOccurrences": len(units),
        "comparableRhsValueOccurrences": len(proven),
        "unprovenOrTokenOnlyOccurrences": len(unproven),
        "proofCounts": dict(sorted(proof_counts.items())),
        "unprovenUnits": unproven,
    }


def _input_summary(ir: dict[str, Any]) -> dict[str, Any]:
    result = {
        "path": ir.get("path"),
        "representation": ir.get("representation"),
        "status": ir.get("status"),
        "sha256": ir.get("sha256"),
        "failure": ir.get("failure"),
    }
    if _is_compiled_ir(ir):
        result.update({
            "parserFunctionCount": ir.get("root", {}).get("functionCount"),
            "rootBytecodeCount": ir.get("root", {}).get("fixed", {}).get("bytecodeCount"),
            "functionSummary": ir.get("semantic", {}).get("functionSummary"),
            "footer": ir.get("footer"),
            "provenance": ir.get("semantic", {}).get("provenance"),
            "unresolvedProofEventCount": ir.get("semantic", {}).get("provenance", {}).get("unresolvedProofEventCount"),
        })
    else:
        result.update({
            "functionSummary": ir.get("semantic", {}).get("functionSummary"),
            "validation": ir.get("validation"),
        })
    return result


def audit(args: argparse.Namespace) -> int:
    vanilla = parse_any(Path(args.vanilla), args.version)
    repo = parse_any(Path(args.repo), args.version)
    author = parse_any(Path(args.author), args.version)
    current = parse_any(Path(args.current), args.version)
    report_path = Path(args.report)
    d_manifest_path = report_path.with_name(report_path.stem + "-d-manifest.json")
    report: dict[str, Any] = {
        "adapterVersion": ADAPTER_VERSION,
        "operation": "audit",
        "requestedGameVersion": args.version,
        "externalDependencies": [],
        "dEmitted": False,
        "dManifestPath": str(d_manifest_path.resolve()),
        "status": "BLOCKED",
        "inputs": {
            "vanillaCompiled": _input_summary(vanilla),
            "repoSource": _input_summary(repo),
            "authorSource": _input_summary(author),
            "currentSource": _input_summary(current),
        },
        "anchor": {},
        "delta": {},
        "threeWay": {},
        "failure": [],
    }
    inputs = [vanilla, repo, author, current]
    if any(item.get("status") != "PASS" for item in inputs):
        report["failure"].append("One or more HKS input IRs failed structural validation.")
        write_json(Path(args.report), report)
        return 2
    if not _is_compiled_ir(vanilla):
        report["failure"].append("Vanilla input is not compiled HKS LuaQ; no V semantic anchor.")
        write_json(Path(args.report), report)
        return 2
    v_units, v_ids = _ir_units(vanilla)
    r_units, r_ids = _ir_units(repo)
    a_units, a_ids = _ir_units(author)
    c_units, c_ids = _ir_units(current)
    v_r = _compare_ir_pair(vanilla, repo, "compiled V -> repo R", False)
    r_a = _compare_ir_pair(repo, author, "repo R -> author A", True)
    r_c = _compare_ir_pair(repo, current, "repo R -> current C", True)
    v_r_assignments = _compare_top_level_assignments(
        vanilla, repo, v_ids, r_ids, "compiled V -> repo R top-level assignments"
    )
    r_a_assignments = _compare_top_level_assignments(
        repo, author, r_ids, a_ids, "repo R -> author A top-level assignments"
    )
    r_c_assignments = _compare_top_level_assignments(
        repo, current, r_ids, c_ids, "repo R -> current C top-level assignments"
    )
    v_assignment_inventory = _assignment_inventory(vanilla, v_ids)
    r_assignment_inventory = _assignment_inventory(repo, r_ids)
    a_assignment_inventory = _assignment_inventory(author, a_ids)
    c_assignment_inventory = _assignment_inventory(current, c_ids)
    v_state = _state_keys(vanilla, v_ids)
    r_state = _state_keys(repo, r_ids)
    a_state = _state_keys(author, a_ids)
    c_state = _state_keys(current, c_ids)
    state_vr = {
        "vanillaCount": len(v_state),
        "repoCount": len(r_state),
        "vanillaOnly": sorted(v_state - r_state),
        "repoOnly": sorted(r_state - v_state),
        "status": "PASS" if v_state == r_state else "FAIL",
    }
    state_ra = {
        "repoCount": len(r_state),
        "authorCount": len(a_state),
        "repoOnly": sorted(r_state - a_state),
        "authorOnly": sorted(a_state - r_state),
        "status": "PASS" if r_state == a_state else "CHANGED",
    }
    state_rc = {
        "repoCount": len(r_state),
        "currentCount": len(c_state),
        "repoOnly": sorted(r_state - c_state),
        "currentOnly": sorted(c_state - r_state),
        "status": "PASS" if r_state == c_state else "CHANGED",
    }
    report["anchor"] = {
        "vToR": v_r,
        "rToA": r_a,
        "rToC": r_c,
        "stateHandlers": {
            "vToR": state_vr,
            "rToA": state_ra,
            "rToC": state_rc,
        },
        "assignments": {
            "vToR": v_r_assignments,
            "rToA": r_a_assignments,
            "rToC": r_c_assignments,
            "inventory": {
                "compiledV": v_assignment_inventory,
                "repoR": r_assignment_inventory,
                "authorA": a_assignment_inventory,
                "currentC": c_assignment_inventory,
            },
        },
        "provenance": vanilla["semantic"].get("provenance"),
        "attribution": {
            "compiledNonRootUnresolvedCallSites": sum(
                1
                for call in vanilla["semantic"].get("callSites", [])
                if call.get("callee") is None and call.get("functionId") in v_ids
            ),
            "compiledRootOrTopLevelUnresolvedCallSites": sum(
                1
                for call in vanilla["semantic"].get("callSites", [])
                if call.get("callee") is None and call.get("functionId") not in v_ids
            ),
            "sourceCallsMissingFunctionAttribution": sum(
                1
                for source in (repo, author, current)
                for call in source["semantic"].get("callSites", [])
                if call.get("line") is None
            ),
        },
    }
    r_only_names = sorted({r_units[key]["name"] for key in v_units.keys() ^ r_units.keys() if key in r_units})
    r_only_helpers = [name for name in r_only_names if name != "global.__index"]
    r_only_synthetic = [name for name in r_only_names if name == "global.__index"]
    a_only_names = r_a["rightOnlyNames"]
    changed_from_r = sorted({
        item["key"] for item in r_a["callCountChangedFunctions"]
    } | {
        item["key"] for item in r_a["sameCountSequenceMismatches"]
    } | {
        item["key"] for item in r_a["bodyChangedFunctions"]
    } | {
        item["key"] for item in r_a["dispatchSequenceMismatches"]
    })
    d_units = sorted(set(r_only_names) | set(a_only_names) | {
        item["name"] for item in v_r["callCountChangedFunctions"]
    } | set(changed_from_r))
    report["delta"] = {
        "formula": "D_hks = (R - V) union (A - R) on canonical function/state/dispatch/call-site units",
        "rOnlyNamedHelpers": r_only_helpers,
        "rOnlySyntheticOrAnonymousSupport": r_only_synthetic,
        "authorOnlyFunctionNamesVsR": a_only_names,
        "vToRChangedCallCountFunctions": v_r["callCountChangedFunctions"],
        "rToAChangedFunctionKeys": changed_from_r,
        "canonicalDUnitNames": d_units,
        "status": "NOT_EMITTED_PENDING_REPLAY_GATE",
    }
    r_a_changed_keys = (
        {item["key"] for item in r_a["callCountChangedFunctions"]}
        | {item["key"] for item in r_a["sameCountSequenceMismatches"]}
        | {item["key"] for item in r_a["bodyChangedFunctions"]}
        | {item["key"] for item in r_a["dispatchSequenceMismatches"]}
        | set(r_a_assignments["leftOnlyAssignmentUnits"])
        | set(r_a_assignments["rightOnlyAssignmentUnits"])
        | {item["key"] for item in r_a_assignments["kindMismatches"]}
        | {item["key"] for item in r_a_assignments["semanticValueMismatches"]}
    )
    r_c_changed_keys = (
        {item["key"] for item in r_c["callCountChangedFunctions"]}
        | {item["key"] for item in r_c["sameCountSequenceMismatches"]}
        | {item["key"] for item in r_c["bodyChangedFunctions"]}
        | {item["key"] for item in r_c["dispatchSequenceMismatches"]}
        | set(r_c_assignments["leftOnlyAssignmentUnits"])
        | set(r_c_assignments["rightOnlyAssignmentUnits"])
        | {item["key"] for item in r_c_assignments["kindMismatches"]}
        | {item["key"] for item in r_c_assignments["semanticValueMismatches"]}
    )
    collision_keys = sorted(r_a_changed_keys & r_c_changed_keys)
    report["threeWay"] = {
        "currentEffectiveOwner": "live current.me3 owner supplied by caller",
        "candidateLast": True,
        "potentialCollisionFunctionKeys": collision_keys,
        "potentialCollisionAssignmentKeys": sorted(r_a_changed_keys & r_c_changed_keys),
        "authorSemanticRule": "A unit only; no whole-file HKS replacement",
        "status": "REQUIRES_EXPLICIT_DECISIONS"
        if collision_keys or (r_a_changed_keys & r_c_changed_keys)
        else "NO_FUNCTION_LEVEL_COLLISION_DETECTED",
    }
    vanilla_map, _ = _canonical_unit_map(vanilla)
    repo_map, _ = _canonical_unit_map(repo)
    author_map, _ = _canonical_unit_map(author)
    current_map, _ = _canonical_unit_map(current)
    assignment_aliases = _alias_lookup(v_r_assignments.get("targetAliases", []))
    if assignment_aliases:
        vanilla_map = _apply_assignment_aliases(vanilla_map, assignment_aliases)
        repo_map = _apply_assignment_aliases(repo_map, {})
        author_map = _apply_assignment_aliases(author_map, {})
        current_map = _apply_assignment_aliases(current_map, {})
    source_body_delta_keys = {item["key"] for item in r_a["bodyChangedFunctions"]}
    materialized = _materialize_hks_delta(
        vanilla_map,
        repo_map,
        author_map,
        source_body_delta_keys,
    )
    materialized["inputs"] = {
        "vanilla": _input_summary(vanilla),
        "repo": _input_summary(repo),
        "author": _input_summary(author),
        "current": _input_summary(current),
    }
    materialized["mapCounts"] = {
        "vanilla": len(vanilla_map),
        "repo": len(repo_map),
        "author": len(author_map),
        "current": len(current_map),
    }
    materialized["currentMapNotUsedForReplay"] = True
    materialized["compiledToSourceAssignmentAliases"] = v_r_assignments.get("targetAliases", [])
    materialized["externalDependencies"] = []
    materialized["status"] = materialized["replay"]["status"]
    write_json(d_manifest_path, {
        "adapterVersion": ADAPTER_VERSION,
        "operation": "hks-d-manifest",
        "requestedGameVersion": args.version,
        "source": "compiled V + local repo/A/C source canonical IR",
        "materialized": materialized,
    })
    failures: list[str] = report["failure"]
    vanilla_provenance = vanilla["semantic"].get("provenance", {})
    if vanilla_provenance.get("status") != "PASS":
        failures.append("Compiled V semantic provenance is not fully proven; see relevant unresolved sink events.")
    raw_unresolved = int(vanilla_provenance.get("unresolvedProofEventCount", 0))
    relevant_unresolved = int(vanilla_provenance.get("relevantUnresolvedProofEventCount", 0))
    ignored_unresolved = int(vanilla_provenance.get("ignoredIrrelevantProofEventCount", 0))
    if raw_unresolved != relevant_unresolved + ignored_unresolved:
        failures.append("Compiled V proof-event classification is incomplete: raw != relevant + ignored.")
    if relevant_unresolved != 0:
        failures.append(
            "Compiled V has unresolved proof events reaching emitted canonical semantic sinks; HKS gate is fail-closed."
        )
    if report["anchor"]["attribution"]["compiledNonRootUnresolvedCallSites"] != 0:
        failures.append("A non-root compiled V call site could not be assigned a bounded target.")
    if report["anchor"]["attribution"]["sourceCallsMissingFunctionAttribution"] != 0:
        failures.append("A source call site lacks a valid source line/function attribution.")
    if v_r["leftOnlyFunctionOccurrences"]:
        failures.append("Compiled V named function occurrence is missing from repo R.")
    if v_r_assignments["leftOnlyAssignmentUnits"]:
        failures.append("A compiled V top-level assignment target occurrence is missing from repo R.")
    if v_r_assignments["missingLeftEventTargets"]:
        failures.append("A compiled V Event assignment target is missing from repo R.")
    if v_r_assignments["unprovenValueUnits"]:
        failures.append(
            "V-to-R top-level assignment RHS values are not fully proven; see anchor.assignments.vToR.unprovenValueUnits."
        )
    if materialized["replay"]["status"] != "PASS":
        failures.append("Materialized canonical HKS D replay does not reproduce author A.")
    report["delta"] = {
        **materialized,
        "rOnlyNamedHelpers": r_only_helpers,
        "rOnlySyntheticOrAnonymousSupport": r_only_synthetic,
        "authorOnlyFunctionNamesVsR": a_only_names,
        "vToRChangedCallCountFunctions": v_r["callCountChangedFunctions"],
        "rToAChangedFunctionKeys": changed_from_r,
        "canonicalDUnitNames": d_units,
        "status": "MATERIALIZED",
    }
    report["replay"] = materialized["replay"]
    report["dEmitted"] = True
    if not failures:
        report["status"] = "PASS"
    else:
        report["status"] = "BLOCKED"
    write_json(Path(args.report), report)
    return 0 if report["status"] == "PASS" else 2


def compare(args: argparse.Namespace) -> int:
    vanilla = parse_any(Path(args.vanilla), args.version)
    author = parse_any(Path(args.author), args.version)
    current = parse_any(Path(args.current), args.version) if args.current else None
    report: dict[str, Any] = {
        "adapterVersion": ADAPTER_VERSION,
        "operation": "compare",
        "requestedGameVersion": args.version,
        "status": "FAIL",
        "vanilla": vanilla,
        "author": author,
        "current": current,
        "delta": None,
        "externalDependencies": [],
        "dEmitted": False,
        "semanticMapping": None,
    }
    if vanilla.get("status") != "PASS":
        report["failure"] = "Compiled V parser failed; no HKS D was emitted."
        write_json(Path(args.report), report)
        return 2
    if author.get("status") != "PASS" or (current is not None and current.get("status") != "PASS"):
        report["failure"] = "A or current C source IR failed structural validation; no HKS D was emitted."
        write_json(Path(args.report), report)
        return 2
    if vanilla.get("representation") == "utf8-hks-source":
        sources = {"vanilla": Path(args.vanilla), "author": Path(args.author)}
        if args.current:
            sources["current"] = Path(args.current)
        units = {}
        for label, path in sources.items():
            source = path.read_text(encoding="utf-8-sig")
            tokens = lex_hks(source)
            declarations, _ = parse_function_declarations(tokens, validate_source_blocks(tokens))
            top = [d for d in declarations if d["parentFunctionId"] is None]
            units[label] = {}
            occurrences = {}
            for d in top:
                name = d["name"]
                occurrence = occurrences.get(name, 0)
                occurrences[name] = occurrence + 1
                units[label][(name, occurrence)] = source[d["start"]:d["end"]]
        def source_tokens(value):
            return None if value is None else [(t.kind, t.value) for t in lex_hks(value)]
        changed = []
        for name in sorted(set(units["vanilla"]) | set(units["author"])):
            before = units["vanilla"].get(name)
            after = units["author"].get(name)
            if source_tokens(before) == source_tokens(after):
                continue
            row = {"name": name[0], "occurrence": name[1], "before": before, "after": after}
            if "current" in units:
                actual = source_tokens(units["current"].get(name))
                row["currentDisposition"] = (
                    "ALREADY_APPLIED" if actual == source_tokens(after) else
                    "SOURCE_PREIMAGE" if actual == source_tokens(before) else "CONFLICT"
                )
            changed.append(row)
        report["status"] = "PASS"
        report["semanticMapping"] = {"representation": "source-to-source", "compiledEquivalenceProven": False}
        report["delta"] = {"functions": changed, "scope": "TOP_LEVEL_FUNCTIONS_ONLY", "topLevelAssignmentsCompared": False}
        report["rule"] = "Source function comparison only; assignments require separate comparison and no merged runtime is emitted."
        write_json(Path(args.report), report)
        return 0
    mapping = function_name_mapping(vanilla, author, current)
    report["semanticMapping"] = {
        "compiledV": vanilla["semantic"]["mappingStatus"],
        "functionNameMapping": mapping,
        "states": {
            "vanilla": vanilla["semantic"]["states"],
            "author": author["semantic"]["states"],
            "current": current["semantic"]["states"] if current else [],
            "status": "not-proven-across-representations",
        },
        "dispatchAndCallSites": {
            "vanillaCount": len(vanilla["semantic"]["callSites"]),
            "authorCount": len(author["semantic"]["callSites"]),
            "currentCount": len(current["semantic"]["callSites"]) if current else 0,
            "status": "compiled targets unresolved; source calls are line-aware only",
        },
    }
    report["status"] = "BLOCKED"
    report["failure"] = (
        "Full LuaQ v14 recursive parsing passed, but cross-representation "
        "function/state/dispatch/call-site replay is not proven. No HKS D "
        "or compiled injection output was emitted."
    )
    report["rule"] = (
        "A compiled V prototype graph must map to A/C semantics with closed "
        "call targets and replay before HKS D can be calculated."
    )
    write_json(Path(args.report), report)
    return 2


def merge(args: argparse.Namespace) -> int:
    vanilla = parse_any(Path(args.vanilla), args.version)
    author = parse_any(Path(args.author), args.version)
    current = parse_any(Path(args.current), args.version)
    report: dict[str, Any] = {
        "adapterVersion": ADAPTER_VERSION,
        "operation": "merge",
        "requestedGameVersion": args.version,
        "status": "FAIL",
        "output": None,
        "externalDependencies": [],
        "dEmitted": False,
        "vanilla": vanilla,
        "author": author,
        "current": current,
    }
    if vanilla.get("status") != "PASS":
        report["failure"] = "Compiled V parser failed; no HKS output was written."
    elif author.get("status") != "PASS" or current.get("status") != "PASS":
        report["failure"] = "A or current C source IR failed structural validation; no HKS output was written."
    else:
        report["status"] = "BLOCKED"
        report["failure"] = (
            "Parser PASS is insufficient: no version-matched source compiler or "
            "closed compiled/source replay proof is available; no HKS output was written."
        )
    write_json(Path(args.report), report)
    return 2


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="Fail-closed local Nightreign HKS semantic adapter")
    sub = parser.add_subparsers(dest="operation", required=True)

    parse_cmd = sub.add_parser("parse")
    parse_cmd.add_argument("--input", required=True)
    parse_cmd.add_argument("--output", required=True)
    parse_cmd.add_argument("--version", required=True)

    compare_cmd = sub.add_parser("compare")
    compare_cmd.add_argument("--vanilla", required=True)
    compare_cmd.add_argument("--author", required=True)
    compare_cmd.add_argument("--current")
    compare_cmd.add_argument("--version", required=True)
    compare_cmd.add_argument("--report", required=True)

    merge_cmd = sub.add_parser("merge")
    merge_cmd.add_argument("--vanilla", required=True)
    merge_cmd.add_argument("--author", required=True)
    merge_cmd.add_argument("--current", required=True)
    merge_cmd.add_argument("--version", required=True)
    merge_cmd.add_argument("--report", required=True)
    merge_cmd.add_argument("--output")

    audit_cmd = sub.add_parser("audit")
    audit_cmd.add_argument("--vanilla", required=True)
    audit_cmd.add_argument("--repo", required=True)
    audit_cmd.add_argument("--author", required=True)
    audit_cmd.add_argument("--current", required=True)
    audit_cmd.add_argument("--version", required=True)
    audit_cmd.add_argument("--report", required=True)

    args = parser.parse_args(argv)
    if args.operation == "parse":
        ir = parse_any(Path(args.input), args.version)
        write_json(Path(args.output), ir)
        print(json.dumps({
            "operation": "parse",
            "status": ir["status"],
            "output": str(Path(args.output).resolve()),
            "functionCount": ir.get("root", {}).get("functionCount") if ir.get("root") else None,
            "failure": ir.get("failure"),
        }, ensure_ascii=False, allow_nan=False))
        return 0 if ir["status"] == "PASS" else 2
    if args.operation == "compare":
        return compare(args)
    if args.operation == "audit":
        return audit(args)
    return merge(args)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
