#!/usr/bin/env python3
"""Checks the code in the READMEs against the headers: names and argument counts"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HEADERS = [h for d in ('core', 'hal', 'progear') for h in sorted((ROOT / d / 'include').glob('*.h'))]
READMES = [ROOT / 'README.md', *sorted(ROOT.glob('*/README.md')), *sorted(ROOT.glob('demos/*/README.md'))]

# From assets.yaml and the Makefile of a game
GENERATED = re.compile(r'(NG(VisualAsset|TilemapAsset|FixImage)_|NG(PAL|SFX|MUSIC|SONG|FIX|FIXPAL)_'
                       r'|NG_SOFT_DIP_|NG_LIGHTING_PREBAKED_|NG_DEBUG)')
NAME = re.compile(r'\b(?:NG[A-Z0-9_]\w+|ng_[a-z]\w*|FIX\w*)\b')


def arguments(text, start):
    """The arguments of a call whose parenthesis opens at start"""
    depth, parts, current = 0, [], ''
    for c in text[start:]:
        if c in '([{':
            depth += 1
            if depth == 1:
                continue
        elif c in ')]}':
            depth -= 1
            if depth == 0:
                break
        if c == ',' and depth == 1:
            parts.append(current)
            current = ''
        else:
            current += c
    parts.append(current)
    return [p.strip() for p in parts if p.strip() not in ('', 'void')]


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    text = re.sub(r'//[^\n]*', ' ', text)
    return re.sub(r'"(\\.|[^"\\\n])*"|\'(\\.|[^\'\\\n])*\'', '"s"', text)


class Docs(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.names, cls.counts = set(), {}
        for header in HEADERS:
            text = header.read_text()
            cls.names |= set(NAME.findall(text)) | {header.stem}
            text = strip_comments(text)
            # Prototypes, inline functions and macros: a name that a type or #define precedes
            for m in re.finditer(r'(#define\s+|[\w*]\s+\*?|\*)(NG\w+)\(', text):
                before = text[text.rfind('\n', 0, m.start(2)) + 1:m.start(2)]
                if before[:1] in (' ', '\t', '') or 'return' in before:
                    continue
                args = arguments(text, m.end() - 1)
                cls.counts.setdefault(m.group(2), None if '...' in args else len(args))

    def test_names_exist(self):
        for readme in READMES:
            unknown = {n for n in NAME.findall(readme.read_text())
                       if n not in self.names and not GENERATED.match(n)}
            self.assertEqual(sorted(unknown), [], f'in {readme.relative_to(ROOT)}')

    def test_calls_have_the_right_arguments(self):
        checked = 0
        for readme in READMES:
            for block in re.findall(r'```c\n(.*?)```', readme.read_text(), flags=re.S):
                block = strip_comments(block)
                for m in re.finditer(r'\b(NG\w+)\(', block):
                    expected = self.counts.get(m.group(1))
                    if expected is None:
                        continue
                    found = arguments(block, m.end() - 1)
                    checked += 1
                    self.assertEqual(len(found), expected,
                                     f'{readme.relative_to(ROOT)}: {m.group(1)}({", ".join(found)})')
        self.assertGreater(checked, 100)


if __name__ == '__main__':
    unittest.main()
