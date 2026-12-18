"""File identities and read-only overlay resolution used by the adapters."""
from pathlib import Path, PurePosixPath
import hashlib, functools, os, time, json


def read_json(path):
    return json.loads(Path(path).read_text("utf-8-sig"))


def resolved(path):
    return Path(path).resolve()


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False, allow_nan=False)


def identity(value):
    return hashlib.sha256(canonical(value).encode("utf-8")).hexdigest()


_HASH_MEMO = {}


def file_hash(path):
    # One Build hashes the same files 4-5 times (input guard, step store, final state, receipt keys,
    # seal), often through hard-linked views. Remember a digest per physical file (volume + file index,
    # size, mtime) for this process; files written in the last two seconds are not remembered, so a
    # same-size rewrite inside one timestamp tick is still hashed again.
    s = os.stat(path)
    key = (s.st_dev, s.st_ino, s.st_size, s.st_mtime_ns) if s.st_ino else None
    if key in _HASH_MEMO:
        return _HASH_MEMO[key]
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for data in iter(lambda: f.read(1024 * 1024), b""):
            h.update(data)
    digest = h.hexdigest()
    after = os.stat(path)
    if key and (after.st_size, after.st_mtime_ns) == (s.st_size, s.st_mtime_ns) and time.time_ns() - s.st_mtime_ns > 2_000_000_000:
        _HASH_MEMO[key] = digest
    return digest


def relative(path):
    # Pure text normalisation; effective_file calls it ~1000 times per lookup on layered inputs.
    return _relative_text(str(path))


@functools.lru_cache(maxsize=1 << 16)
def _relative_text(path):
    text = path.replace("\\", "/")
    if text.lower().startswith("overlay/"):
        text = text[8:]
    if not text or text.startswith("/") or ":" in text or any(p in (".", "..") for p in text.split("/")) or any(x in text for x in "*?{}"):
        raise ValueError(f"Inexact or unsafe physical path: {path}")
    return str(PurePosixPath(text))


def component_path(root, path):
    text = str(path)
    if text.startswith("@component/"):
        text = text[11:]
    p = Path(text)
    if p.is_absolute():
        return resolved(p)
    result = resolved(root / text)
    if not result.is_relative_to(resolved(root)):
        raise ValueError(f"Component reference escapes its root: {path}")
    return result


def effective_file(project, target, physical, visited=None, _missing=None):
    """A package may use an overlay directory and a list of lower-priority packages."""
    seen = set() if visited is None else visited
    root = (Path(project) / target).resolve()
    if root in seen:
        return None
    seen.add(root)
    manifest = root / "package.json"
    spec = read_json(manifest) if manifest.is_file() else {}
    folder = root / spec.get("overlayDirectory", "overlay" if (root / "overlay").is_dir() else ".")
    file = folder / relative(physical)
    if file.is_file():
        return file
    for layer in reversed(spec.get("preloadPackages", [])):
        if layer.get("packageManifestProjectRelative"):
            source = Path(layer["packageManifestProjectRelative"]).parent
        else:
            source = layer["sourceProjectRelative"]
        result = effective_file(project, source, physical, seen, _missing)
        if result is not None:
            return result
    return None
