"""生成一份 C[AMSN]_Glow 发光材质（.matbin）。Python 3.11 以上，不需要其他库。

python make_matbin.py 材质名 [-o material] [--color 1 0.86 0.6] [--strength 0.02] [--halo 0.2] [--cloth]

材质名与 FLVER 里的材质文件名一致，不带扩展名，6–96 个字符。
"""
import argparse, pathlib, struct, zlib


def key(text):
    return zlib.adler32(text.encode('utf-16-le'))


def matbin(shader, source, params, samplers):
    head = 56 + 40 * len(params) + 48 * len(samplers)
    data = bytearray()

    def put(raw, align=4):
        while (head + len(data)) % align:
            data.append(0)
        at = head + len(data)
        data.extend(raw)
        return at

    def text(t):
        return put((t + '\0').encode('utf-16-le'), 2)

    h = bytearray(head)
    h[:4] = b'MAB\0'
    struct.pack_into('<iqqIii', h, 4, 2, text(shader + '.spx'), text(source + '.matxml'), key(source + '.matxml'), len(params), len(samplers))
    # 类型号：0 布尔，4 整数，5 两个整数，8–12 一到五个浮点
    fmt = {0: '<?', 4: '<i', 5: '<2i', 8: '<f', 9: '<2f', 10: '<3f', 11: '<4f', 12: '<5f'}
    for i, (name, kind, value) in enumerate(params):
        raw = struct.pack(fmt[kind], *(value if isinstance(value, tuple) else (value,)))
        at = text(name)
        struct.pack_into('<qqIi', h, 56 + 40 * i, at, put(raw), key(name), kind)
    for i, (name, path) in enumerate(samplers):
        at = text(name)
        struct.pack_into('<qqIff', h, 56 + 40 * len(params) + 48 * i, at, text(path), key(name), 0.0, 0.0)
    return bytes(h + data)


def glow(name, color, strength, halo, cloth=False):
    p = 'C_AMSN__Glow_snp_'
    params = [
        ('g_GX_bOverrideCAParam', 0, True), ('g_GX_bMeshDecal', 0, False), ('g_GX_bEnabledEnvIDWriting', 0, False), ('g_GX_PaintDecalSlotNo', 4, 0),
        ('g_GX_bDisableShadowCasting', 0, False), ('g_GX_ShadowCullingMode', 4, 0), ('g_GX_DisplayableLodLevel', 4, 65535), ('g_GX_MaterialID', 4, 0),
        ('g_GX_bDisableDecal', 0, True), ('g_GX_bDisableDepthWrite', 0, False), ('g_GX_bEnableSSR', 0, False), ('g_BlendMode', 4, 0),
        ('g_AlphaRef', 5, (50, 0)), ('g_DiffuseMapColor', 10, (1.0, 1.0, 1.0)), ('g_GlowScale', 11, (halo,) * 4), ('g_BloodAmount', 8, 0.0),
        ('GXFT_PaintDecal_Mat', 0, False), ('GXFT_ValidWet', 0, True), ('GXFT_ClothMatching', 0, True), ('GXFT_Emissive', 0, True),
        (p + '0_color_0', 12, (1.0,) * 5), (p + '0_color_1', 12, (*color, 1.0, 1.0)), (p + '0_float_0', 8, 0.0), (p + '0_float_1', 8, strength),
        ('group_1_CommonUV-UVParam', 9, (1.0, 1.0)), ('g_GX_CameraFadeParamId', 4, 0)]
    samplers = [(p + channel, f'{name}_{suffix}.tif') for channel, suffix in (
        ('Texture2D_2_AlbedoMap_0', 'a'), ('Texture2D_0_MetallicMap_0', 'm'), ('Texture2D_7_NormalMap_4', 'n'), ('Texture2D_1_EmissiveMap', 'e'))]
    return matbin('C[AMSN]_Glow' + ('_cloth' if cloth else ''), name, params, samplers)


if __name__ == '__main__':
    a = argparse.ArgumentParser(description='生成发光材质')
    a.add_argument('name')
    a.add_argument('-o', '--out', default='material')
    a.add_argument('--color', nargs=3, type=float, default=(1.0, 1.0, 1.0), metavar=('R', 'G', 'B'))
    a.add_argument('--strength', type=float, default=0.02)
    a.add_argument('--halo', type=float, default=0.2)
    a.add_argument('--cloth', action='store_true')
    a = a.parse_args()
    if not 6 <= len(a.name) <= 96:
        raise SystemExit('材质名需要 6–96 个字符')
    out = pathlib.Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / (a.name + '.matbin')).write_bytes(glow(a.name, tuple(a.color), a.strength, a.halo, a.cloth))
    print(out / (a.name + '.matbin'))
