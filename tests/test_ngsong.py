#!/usr/bin/env python3
"""Unit tests for tools/ngsong.py (FM, ADPCM-A Drum, and YM2610 SSG tracks)."""

import os
import sys
import unittest

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools"))

import ngsong  # noqa: E402


class TestNGSong(unittest.TestCase):
    def test_ssg_note_table_a4_and_range(self):
        """SSG period table encodes A4 (~440Hz -> period 284) and stays within 12-bit."""
        tbl = ngsong.build_ssg_note_table()
        self.assertEqual(len(tbl), (ngsong.NOTE_MAX + 1) * 2)
        # Note index 45 = MIDI 69 = A4 (440 Hz): 125000 / 440 = 284.09 -> 284
        a4_lo = tbl[45 * 2]
        a4_hi = tbl[45 * 2 + 1]
        a4_period = a4_lo | (a4_hi << 8)
        self.assertEqual(a4_period, 284)
        # Verify all entries fit in 12-bit positive range
        for i in range(ngsong.NOTE_MAX + 1):
            p = tbl[i * 2] | (tbl[i * 2 + 1] << 8)
            self.assertGreaterEqual(p, 1)
            self.assertLessEqual(p, 4095)

    def test_compile_fm_ssg_drum_song(self):
        """compile_songs emits valid headers for FM (0), Drum (1), and SSG (2) tracks."""
        doc = {
            "name": "test_tri",
            "tempo": 120,
            "ticks_per_beat": 24,
            "instruments": {
                "lead": {
                    "alg": 4,
                    "fb": 3,
                    "ops": [
                        {"mul": 1, "tl": 20, "ar": 31, "dr": 8, "sr": 2, "sl": 2, "rr": 8},
                        {"mul": 1, "tl": 0, "ar": 31, "dr": 8, "sr": 2, "sl": 2, "rr": 8},
                        {"mul": 2, "tl": 24, "ar": 31, "dr": 8, "sr": 2, "sl": 2, "rr": 8},
                        {"mul": 1, "tl": 0, "ar": 31, "dr": 8, "sr": 2, "sl": 2, "rr": 8},
                    ],
                }
            },
            "drums": {"k": 0},
            "tracks": [
                {"name": "fm", "channel": "fm0", "instrument": "lead", "mml": "c4 d4 e4 f4"},
                {"name": "ssg_t", "channel": "ssg0", "mode": "tone", "volume": 12, "mml": "c4 e4 g4 >c4"},
                {"name": "ssg_n", "channel": "ssg2", "mode": "noise", "volume": 8, "mml": "r4 c4 r4 c4"},
                {"name": "kick", "channel": "drum0", "mml": "k4 r4 k4 r4"},
            ],
        }
        blob = ngsong.compile_songs([doc], report=False)

        # Song 0 pointer sits at +0x0000
        song_ptr = int.from_bytes(blob[0:2], "little")
        hdr_off = song_ptr - ngsong.SONG_BASE
        self.assertGreater(hdr_off, 0x20)

        n_tracks = blob[hdr_off + 1]
        self.assertEqual(n_tracks, 4)

        # Track descriptors start at hdr_off + 2, 7 bytes each: (type, ch, inst, ptr, loop)
        tracks = []
        for i in range(n_tracks):
            off = hdr_off + 2 + i * 7
            tracks.append((blob[off], blob[off + 1], blob[off + 2]))

        self.assertEqual(tracks[0], (0, 0, 0))  # FM ch 0, inst 0
        self.assertEqual(tracks[1], (2, 0, 0))  # SSG ch 0, mode 0 (tone)
        self.assertEqual(tracks[2], (2, 2, 1))  # SSG ch 2, mode 1 (noise)
        self.assertEqual(tracks[3], (1, 0, 0))  # Drum ch 0

    def test_invalid_ssg_channel_rejected(self):
        """SSG channels outside 0-2 raise ValueError."""
        doc = {
            "name": "bad",
            "tracks": [{"name": "x", "channel": "ssg3", "mml": "c4"}],
        }
        with self.assertRaises(ValueError):
            ngsong.compile_songs([doc])

    def test_several_songs(self):
        """Each song gets its table entry, and equal instruments are shared."""
        def song(mul):
            ops = [{"mul": 1, "tl": 20}, {"mul": mul, "tl": 0}] * 2
            return {
                "tempo": 120, "ticks_per_beat": 24,
                "instruments": {
                    "bass": {"alg": 4, "fb": 0, "ops": [{"mul": 1, "tl": 0}] * 4},
                    "lead": {"alg": 4, "fb": 0, "ops": ops},
                },
                "tracks": [{"channel": "fm0", "instrument": "lead", "mml": "l4 cdef"}],
            }

        blob = ngsong.compile_songs([song(1), song(2), song(1)])
        starts = [int.from_bytes(blob[2 * i:2 * i + 2], "little") - ngsong.SONG_BASE
                  for i in range(4)]
        self.assertEqual(starts[0], 0x20 + ngsong.INST_RECORD_SIZE * ngsong.MAX_INSTRUMENTS)
        self.assertLess(starts[0], starts[1])
        self.assertLess(starts[1], starts[2])
        self.assertEqual(starts[3], -ngsong.SONG_BASE)  # No song 3
        # Third header byte of the first track: its instrument
        self.assertEqual([blob[start + 4] for start in starts[:3]], [1, 2, 1])

        with self.assertRaises(ValueError):
            ngsong.compile_songs([song(1)] * 17)


if __name__ == "__main__":
    unittest.main()
