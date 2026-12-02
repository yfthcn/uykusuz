#!/usr/bin/env python3
"""Validates the embedded language files (resources/lang/*.json).

The rules match Translator::sanitize in the app; a key rejected here is
rejected there too (and falls back to en). CI runs this script so a broken
translation never enters the repository. Every embedded language must be
complete.

  python3 tools/check_lang.py

Standard library only.
"""
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
REFERENCE = ROOT / "resources" / "lang" / "en.json"
EMBEDDED = ROOT / "resources" / "lang"

FORMAT = 1              # Translator::kFormat
MAX_BYTES = 256 * 1024  # Translator::kMaxFileBytes
MAX_NAME = 40
CODE_RE = re.compile(r"\A[a-z]{2,3}(_[A-Z]{2})?\Z")
PH_RE = re.compile(r"%(\d+)")


def placeholders(s):
    return {int(m) for m in PH_RE.findall(s)}


def has_control(s):
    for ch in s:
        o = ord(ch)
        if ch in "\n\t":
            continue
        if o < 0x20 or o == 0x7F or 0x80 <= o < 0xA0:
            return True
    return False


def load(path):
    raw = path.read_bytes()
    if len(raw) > MAX_BYTES:
        raise ValueError(f"{path.name}: {len(raw)} bayt > {MAX_BYTES}")
    data = json.loads(raw.decode("utf-8"))
    if not isinstance(data, dict):
        raise ValueError(f"{path.name}: JSON nesnesi değil")
    return raw, data


def check(path, ref):
    """Returns the list of errors."""
    errors = []
    code = path.stem
    if not CODE_RE.match(code):
        return [f"{path.name}: geçersiz dil kodu '{code}'"]
    try:
        raw, data = load(path)
    except (ValueError, UnicodeDecodeError) as e:
        return [str(e)]

    name = data.get("_name")
    if not isinstance(name, str) or not name or len(name) > MAX_NAME or "<" in name:
        errors.append(f"{path.name}: _name eksik/geçersiz")
    fmt = data.get("_format", 1)
    if fmt != FORMAT:
        errors.append(f"{path.name}: _format {fmt} (beklenen {FORMAT})")

    for key, val in data.items():
        if key.startswith("_"):
            continue
        where = f"{path.name}:{key}"
        if key not in ref:
            errors.append(f"{where}: en.json'da olmayan anahtar")
            continue
        if not isinstance(val, str) or not val:
            errors.append(f"{where}: boş ya da metin değil")
            continue
        if "<" in val:
            errors.append(f"{where}: '<' içeriyor (zengin metin olarak çizilir)")
        if has_control(val):
            errors.append(f"{where}: kontrol karakteri içeriyor")
        if placeholders(val) != placeholders(ref[key]):
            errors.append(
                f"{where}: yer tutucular {sorted(placeholders(val))} "
                f"≠ en {sorted(placeholders(ref[key]))}")

    missing = sorted(k for k in ref if k not in data)
    if missing:
        errors.append(
            f"{path.name}: {len(missing)} anahtar eksik (en'e düşer): {', '.join(missing[:8])}")
    return errors


def main():
    _, ref = load(REFERENCE)
    ref = {k: v for k, v in ref.items() if not k.startswith("_")}

    errors = []
    for path in sorted(EMBEDDED.glob("*.json")):
        if path != REFERENCE:
            errors += check(path, ref)

    for e in errors:
        print("HATA :", e)
    if errors:
        return 1
    print("dil dosyaları geçerli")
    return 0


if __name__ == "__main__":
    sys.exit(main())
