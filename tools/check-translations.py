#!/usr/bin/env python3
import ast
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STRING = r'"((?:[^"\\]|\\.)*)"'


def parse_po(path):
    entries = {}
    for block in re.split(r"\n\s*\n", path.read_text()):
        fields, field = {}, None
        for line in block.splitlines():
            match = re.match(r"(msgctxt|msgid|msgstr)\s+" + STRING, line)
            if match:
                field = match[1]
                fields[field] = ast.literal_eval(f'"{match[2]}"')
            elif field and line.startswith('"'):
                fields[field] += ast.literal_eval(line)
        if fields.get("msgid"):
            key = fields.get("msgctxt"), fields["msgid"]
            if key in entries:
                sys.exit(f"{path.name}: duplicate {key}")
            entries[key] = fields.get("msgstr", "")
    return entries


def main():
    qml = (ROOT / "plasmoid/ui/main.qml").read_text()
    used = {(None, ast.literal_eval(f'"{m}"')) for m in re.findall(r"\bi18n\(" + STRING, qml)}
    used |= {(ast.literal_eval(f'"{c}"'), ast.literal_eval(f'"{m}"'))
             for c, m in re.findall(r"\bi18nc\(" + STRING + r",\s*" + STRING, qml)}
    failed = False
    for path in sorted((ROOT / "po").glob("*.po")):
        entries = parse_po(path)
        missing = sorted(str(key[1]) for key in used if not entries.get(key))
        unused = sorted(str(key[1]) for key in entries if key not in used)
        for title, texts in (("not translated", missing), ("not used", unused)):
            for text in texts:
                print(f"{path.name}: {title}: {text}")
        failed = failed or bool(missing or unused)

    known = set(re.findall(r'case "([^"]+)": return i18n', qml))
    pattern = (r'(?:option\([^()]*?,\s*|(?:choice|toggle|slider|color|actionButton)\(\s*QStringLiteral\((?:[^()]|\([^()]*\))*\)[^,]*,\s*'
               r'(?:QStringLiteral\("[^"]*"\)|\w+),\s*|return |_error = |error = )QStringLiteral\("([A-Z][^"%]+)"\)')
    for path in sorted(set((ROOT / "daemon").glob("*.cpp")) - {ROOT / "daemon/GamepadSource.cpp"}):
        for text in re.findall(pattern, path.read_text()):
            if text not in known and " " in text:
                print(f"{path.name}: the widget cannot translate: {text}")
                failed = True
    sys.exit(failed)


if __name__ == "__main__":
    main()
