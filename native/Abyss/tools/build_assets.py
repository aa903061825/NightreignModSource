"""Build assets/abyss_ui.pak from the game's own menu atlases.

Source: the game's menu/01_common_h.tpf.dcx + .sblytbnd.dcx (vanilla/menu/, extracted locally),
unpacked with WitchyBND into a temp folder. DDS -> PNG via texconv, sliced by the .layout sub-texture
rects, then packed as raw RGBA8 (straight alpha), with our own sprites (EXTRA) appended.

Pak layout (little endian):
  char[4] 'AWPK', u32 version=1, u32 count
  count * { char name[48], u32 w, u32 h, u32 offset }   (offset from file start)
  RGBA8 pixel blobs
"""
import os, re, shutil, struct, subprocess, sys, tempfile
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
import paths  # noqa: E402

VANILLA_MENU = os.path.join(paths.ROOT, "vanilla", "menu")
TEXCONV = paths.TEXCONV
OUT = os.path.join(os.path.dirname(__file__), "..", "assets", "abyss_ui.pak")

# atlas -> [(sprite name without .png, scale)]   (atlases are authored for 3840x2160)
WANT = {
    "SB_Common_0": [("MENU_Cmn_bg_03", 1.0)],
    "SB_Common_1": [("MENU_Cmn_Gradation_00", 1.0)],
    "SB_FE_0": [("MENU_FE_bg_00", 1.0), ("MENU_FE_Warning", 1.0), ("MENU_FE_LockOn_01", 1.0),
                ("MENU_FE_LockOn_00", 1.0), ("MENU_FE_Magic_00", 1.0), ("MENU_FE_Magic_02", 1.0),
                ("MENU_FE_Panel_03", 1.0)],
    "SB_In_Game_0": [("MENU_In_Cursor_03", 1.0), ("MENU_In_Cursor_05", 1.0), ("MENU_In_Cursor_07", 1.0),
                     ("MENU_In_Cursor_00", 1.0), ("MENU_In_bg_17", 1.0), ("MENU_In_bg_31", 1.0),
                     ("MENU_In_bg_25", 1.0), ("MENU_In_Circle_00", 1.0), ("MENU_In_Circle_01", 1.0)],
    "SB_In_Game_1": [("MENU_TopBg", 0.5), ("MENU_In_Title_00", 1.0), ("MENU_In_Cursor_09", 1.0),
                     ("MENU_In_Cursor_13", 1.0), ("MENU_In_Cursor_19", 1.0), ("MENU_In_Cursor_21", 1.0),
                     ("MENU_In_Cursor_22", 1.0), ("MENU_In_Line_00", 1.0), ("MENU_In_Line_02", 0.5),
                     ("MENU_In_RaritySlot_02", 1.0), ("MENU_In_RaritySlot_03", 1.0),
                     ("MENU_In_RaritySlot_10", 1.0), ("MENU_In_Motif_07", 1.0), ("MENU_In_Motif_08", 1.0),
                     ("MENU_In_Mark_01", 0.5)],
    "SB_KeyTop_0": [("KG_Key_Enter", 1.0), ("KG_Key_Esc", 1.0), ("KG_Key_Space", 1.0),
                    ("KG_Key_F", 1.0), ("KG_Mouse_Left", 1.0), ("KG_Key_Arrow_U", 1.0),
                    ("KG_Key_Arrow_D", 1.0), ("KG_Key_Q", 1.0), ("KG_Key_E", 1.0)],
    "SB_KG_0": [("KG_XboxSeries_L_UD", 1.0), ("KG_XboxSeries_L_LR", 1.0)],
}


# Our own sprites (tools/import_abyss_icon.py), packed alongside the game's. Three sizes because the
# overlay samples without mipmaps.
_A = os.path.join(os.path.dirname(__file__), "..", "assets")
EXTRA = [("ABYSS_ICON", os.path.join(_A, "abyss_icon.png")),
         ("ABYSS_ICON_M", os.path.join(_A, "abyss_icon_m.png")),
         ("ABYSS_ICON_S", os.path.join(_A, "abyss_icon_s.png"))]
# 深渊等级 icons (tools/import_rank_icons.py): Ⅰ..Ⅸ and 深渊漫步者, each with a small copy
EXTRA += [(f"RANK_{n}", os.path.join(_A, "rank", f"rank_{n}.png")) for n in range(1, 10)]
EXTRA += [(f"RANK_{n}_S", os.path.join(_A, "rank", f"rank_{n}_s.png")) for n in range(1, 10)]
EXTRA += [("RANK_WALKER", os.path.join(_A, "rank", "walker.png")), ("RANK_WALKER_S", os.path.join(_A, "rank", "walker_s.png"))]


def unpack_menu(tmp):
    """WitchyBND-unpack the game's 01_common_h atlas + layout into tmp; returns (tpf dir, layout dir)."""
    for f in ("01_common_h.tpf.dcx", "01_common_h.sblytbnd.dcx"):
        src = os.path.join(VANILLA_MENU, f)
        if not os.path.exists(src):
            raise SystemExit(f"missing {src}: extract this archive from your game into vanilla/menu first")
        shutil.copy(src, os.path.join(tmp, f))
        subprocess.run([paths.WITCHY, "--passive", os.path.join(tmp, f)], cwd=tmp, env=paths.witchy_env(),
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    tpf, lay = os.path.join(tmp, "01_common_h-tpf-dcx"), os.path.join(tmp, "01_common_h-sblytbnd-dcx")
    if not (os.path.isdir(tpf) and os.path.isdir(lay)):
        raise SystemExit("WitchyBND did not unpack the menu atlas")
    return tpf, lay


def main():
    tmp = tempfile.mkdtemp(prefix="awpk_")
    tpf, lay = unpack_menu(tmp)
    sprites = []
    for atlas, names in WANT.items():
        subprocess.run([TEXCONV, "-nologo", "-y", "-ft", "png", "-f", "R8G8B8A8_UNORM", "-o", tmp,
                        os.path.join(tpf, atlas + ".dds")], check=True, stdout=subprocess.DEVNULL)
        im = Image.open(os.path.join(tmp, atlas + ".png")).convert("RGBA")
        rects = {m.group(1)[:-4]: tuple(map(int, m.groups()[1:])) for m in re.finditer(
            r'name="([^"]+)" x="(\d+)" width="(\d+)" y="(\d+)" height="(\d+)"',
            open(os.path.join(lay, atlas + ".layout"), encoding="utf-8", errors="ignore").read())}
        for name, scale in names:
            x, w, y, h = rects[name]
            s = im.crop((x, y, x + w, y + h))
            if scale != 1.0:
                s = s.resize((max(1, round(w * scale)), max(1, round(h * scale))), Image.LANCZOS)
            sprites.append((name, s))
    for name, path in EXTRA:
        sprites.append((name, Image.open(path).convert("RGBA")))
    hdr = 12 + len(sprites) * 60
    blob, table, off = bytearray(), bytearray(), hdr
    for name, s in sprites:
        data = s.tobytes()
        table += struct.pack("<48sIII", name.encode(), s.width, s.height, off)
        blob += data
        off += len(data)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "wb") as f:
        f.write(b"AWPK" + struct.pack("<II", 1, len(sprites)) + table + blob)
    print(f"{len(sprites)} sprites, {off / 1048576:.1f} MB -> {os.path.abspath(OUT)}")


if __name__ == "__main__":
    sys.exit(main())
