#!/usr/bin/env python3
"""The art of Rotten Apple against its style guide, see demos/rottenapple/art/STYLE.md"""

import sys
import unittest
from pathlib import Path

ART = Path(__file__).resolve().parent.parent / 'demos' / 'rottenapple' / 'art'
sys.path.insert(0, str(ART))

try:
    import check
except ImportError:                     # It needs numpy, which the tools do without
    check = None


@unittest.skipIf(check is None, 'numpy is not installed')
class TestArt(unittest.TestCase):
    def test_style(self):
        self.assertEqual(check.problems(), [])


if __name__ == '__main__':
    unittest.main()
