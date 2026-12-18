"""WitchyBND and texconv settings for build_assets.py. See paths.example.ini."""
import configparser
import os

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
INI = os.path.join(ROOT, "paths.ini")

_cfg = configparser.ConfigParser(interpolation=None)
_cfg.optionxform = str
if os.path.exists(INI):
    _cfg.read(INI, encoding="utf-8")


def _get(key, default=""):
    value = _cfg.get("paths", key, fallback="").strip().strip('"')
    return os.path.expandvars(value) if value else default


def _dir(key, default=""):
    value = _get(key, default)
    return os.path.abspath(os.path.join(ROOT, value)) if value else ""


WITCHY = _dir("witchybnd", os.path.join(ROOT, "deps", "WitchyBND", "WitchyBND.exe"))
WITCHY_APPDATA = _dir("witchybnd_appdata")
TEXCONV = _get("texconv", "texconv")

def witchy_env():
    env = dict(os.environ)
    if WITCHY_APPDATA:
        env["APPDATA"] = WITCHY_APPDATA
    return env


def require(**named):
    """Stop with a readable message when a path a step needs is not configured or missing."""
    for key, path in named.items():
        if not path or not os.path.exists(path):
            raise SystemExit(f"paths.ini: '{key}' is not set or does not exist ({path or 'empty'}) - see paths.example.ini")
