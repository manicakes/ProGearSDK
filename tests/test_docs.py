#!/usr/bin/env python3
"""Checks the documentation against the code

Names and argument counts in the READMEs, that no header, setting of assets.yaml or make target
is missing, and that none is documented that does not exist.
"""

import re
import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))

import progear_assets  # noqa: E402

LAYERS = ('core', 'hal', 'progear')
HEADERS = [h for d in LAYERS for h in sorted((ROOT / d / 'include').glob('*.h'))]
READMES = [ROOT / 'README.md', ROOT / 'mainpage.md', ROOT / 'CLAUDE.md',
           *sorted(ROOT.glob('*/README.md')), *sorted(ROOT.glob('demos/*/README.md'))]

# From assets.yaml and the Makefile of a game
GENERATED = re.compile(r'(NG(VisualAsset|TilemapAsset|FixImage|DynLightMat)_|NG(PAL|SFX|MUSIC|SONG|FIX|FIXPAL)_'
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

    def test_headers_are_listed(self):
        """In the README of their layer, on the front page of the API documentation, and for Claude"""
        for layer in LAYERS:
            for doc in (ROOT / layer / 'README.md', ROOT / 'mainpage.md', ROOT / 'CLAUDE.md'):
                text = doc.read_text()
                missing = [h.name for h in HEADERS if h.parent.parent.name == layer
                           and not re.search(rf'(?<!\w){re.escape(h.name)}', text)]
                self.assertEqual(missing, [], f'not in {doc.relative_to(ROOT)}')

    def test_make_targets_exist(self):
        def targets(*makefiles):
            return {t for m in makefiles for line in re.findall(r'^([\w .-]+):(?!=)', m.read_text(), re.M)
                    for t in line.split()}

        top = targets(ROOT / 'Makefile')
        game = targets(ROOT / 'mk' / 'game.mk')
        for readme in READMES:
            known = top | game
            if readme.parent.name in LAYERS:
                known = targets(ROOT / 'mk' / 'lib.mk', readme.parent / 'Makefile')
            for block in re.findall(r'```(?:bash|sh)\n(.*?)```', readme.read_text(), re.S):
                for command in re.findall(r'\bmake((?: +[\w=./-]+)*)', re.sub(r'#.*', '', block)):
                    words = re.sub(r'-C +\S+', '', command).split()
                    unknown = [w for w in words if '=' not in w and w[0] != '-' and w not in known]
                    self.assertEqual(unknown, [], f'{readme.relative_to(ROOT)}: make{command}')

    def test_asset_settings(self):
        """Every setting that the asset tool reads is in tools/README.md, and the other way round"""
        definitions = r"(?:\w+_def|config|anim_spec|pal_range|game|dip|spec)"
        code = Path(progear_assets.__file__).read_text()
        read = set(re.findall(rf"\b{definitions}(?:\.get\(|\[)'(\w+)'", code))
        read |= set(re.findall(rf"'(\w+)' (?:not )?in {definitions}\b", code))
        read |= {'map_banks', *progear_assets.SOFT_DIP_KINDS, *progear_assets.BOX_KINDS}
        self.assertGreater(len(read), 40)

        text = (ROOT / 'tools' / 'README.md').read_text()
        missing = [k for k in sorted(read) if not re.search(rf'(?<!\w){k}(?:: |:\n|`)', text)]
        self.assertEqual(missing, [], 'not in tools/README.md')

        # What is below these are names that a game chooses for itself
        named = {'palettes', 'fix_palettes', 'animations', 'lighting_presets', 'collision', 'levels'}

        def settings(value, below=None):
            if isinstance(value, dict):
                for key, inner in value.items():
                    if below not in named:
                        yield key
                    yield from inner if key == 'boxes' else settings(inner, key)
            elif isinstance(value, list):
                for inner in value:
                    yield from settings(inner)

        documented = set()
        for block in re.findall(r'```yaml\n(.*?)```', text, re.S):
            example = yaml.safe_load(block)
            if 'tracks' not in example:             # That is a song
                documented |= set(settings(example))
        self.assertGreater(len(documented), 40)
        self.assertEqual(sorted(documented - read), [], 'the asset tool does not know these')


if __name__ == '__main__':
    unittest.main()
