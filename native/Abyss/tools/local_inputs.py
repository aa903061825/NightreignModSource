"""Paths for optional effect generators. Defaults refer to the source distribution."""
import os
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[3]
TOOLS = PROJECT / 'tools'
CLI = Path(os.environ.get('ABYSS_REGULATION_CLI', TOOLS / 'Nightreign-Regulation-CLI/dist/win-x64/nr-regulation.exe')).resolve()
DEFS = Path(os.environ.get('ABYSS_DEFS', CLI.parent / 'schemas/NR/Defs')).resolve()
EMEDF = Path(os.environ.get('ABYSS_EMEDF', TOOLS / 'DarkScript3/DarkScript3/Resources/nr-common.emedf.json')).resolve()

def required_path(key):
    if not os.environ.get(key):
        raise ValueError(f'Set {key} to a local path.')
    return Path(os.environ[key]).resolve(strict=True)

def effective_file(root, name):
    file = root / name
    if not file.is_file():
        raise FileNotFoundError(file)
    return file

def resolve_pwsh():
    return 'pwsh'
