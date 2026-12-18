"""Apply local build adjustments to optional user-supplied source checkouts."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET


def darkscript(root):
    file = root / 'DarkScript3/DarkScript3.csproj'
    project = ET.parse(file)
    group = project.find('PropertyGroup')
    target = group.find('TargetFramework')
    if target.text != 'net6.0-windows':
        raise ValueError('Expected the unmodified net6.0-windows project')
    ref, = [node for node in project.iter('ProjectReference')
            if node.get('Include', '').endswith(r'SoulsFormats\SoulsFormats.csproj')]
    target.text = 'net8.0-windows'
    ref.set('Include', r'..\SoulsFormats\SoulsFormats\SoulsFormats.csproj')
    ET.SubElement(group, 'NoWarn').text = '$(NoWarn);NU1701'
    ET.SubElement(group, 'GenerateResourceWarnOnBinaryFormatterUse').text = 'false'
    ET.indent(project, space='  ')
    project.write(file, encoding='utf-8')


def esdlang(root):
    file = root / 'ESDLang/EzSemble/EzInfixor.cs'
    data = file.read_bytes()
    lines = [line for line in data.splitlines(keepends=True)
             if line.strip() != b'using static SoulsFormats.MSBAC6.Event;']
    if len(lines) + 1 != len(data.splitlines()):
        raise ValueError('Expected a single unused MSBAC6.Event import')
    file.write_bytes(b''.join(lines))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tool', choices=['DarkScript3', 'ESDLang'])
    parser.add_argument('checkout', type=Path)
    args = parser.parse_args()
    (darkscript if args.tool == 'DarkScript3' else esdlang)(args.checkout)
