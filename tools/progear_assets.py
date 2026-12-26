#!/usr/bin/env python3
# This file is part of ProGearSDK.
# Copyright (c) 2024-2025 ProGearSDK contributors
# SPDX-License-Identifier: MIT

"""
progear_assets - ProGearSDK Asset Compiler

Processes visual and audio asset definitions from YAML and generates:
  - C-ROM data (sprite graphics in NeoGeo format)
  - V-ROM data (ADPCM audio samples)
  - C header with asset definitions for the SDK

Usage:
    progear_assets.py assets.yaml -o output_dir

YAML format:
    # Optional: explicit palette definitions for sharing or manual colors
    palettes:
      shared_sprites:
        source: player.png       # extract from image
      custom_ui:
        colors: [0x8000, 0xFFFF, ...]  # manual 16-color array

    visual_assets:
      # Static image (palette auto-generated from image)
      - name: sky
        source: assets/sky.png

      # Animated sprite with shared palette
      - name: ball
        source: assets/ball.png
        frame_size: [16, 16]
        palette: shared_sprites   # reference to palette asset
        animations:
          spin: { frames: [0-15], speed: 1, loop: true }

    # Tiles for the fix layer: fonts, HUD pictures, gauges
    fix_tiles:
      - name: hud_font
        source: assets/hud_font.png   # 8x8 per character, from the space on
        font: true

    # Sound effects (ADPCM-A: 18.5kHz, 6 channels, short samples)
    sound_effects:
      - name: jump
        source: assets/audio/jump.wav
      - name: hit
        source: assets/audio/hit.wav

    # Music (ADPCM-B: variable rate, 1 channel, looping)
    music:
      - name: theme
        source: assets/audio/theme.wav
        sample_rate: 22050   # optional, default 22050
"""

import argparse
import math
import difflib
import os
import sys
import re
import struct
import wave
import xml.etree.ElementTree as ET
from pathlib import Path

try:
    import yaml
except ImportError:
    print("Error: PyYAML required. Install with: pip install pyyaml", file=sys.stderr)
    sys.exit(1)

try:
    from PIL import Image
except ImportError:
    print("Error: Pillow required. Install with: pip install pillow", file=sys.stderr)
    sys.exit(1)

from srom_utils import pixels_to_srom_tile


class ProgearAssetsError(Exception):
    """Custom exception for progear_assets errors."""
    pass


# ============================================================================
# ADPCM Codecs for YM2610
# Based on Yamaha's ADPCM format used in the YM2610 sound chip
# ============================================================================

class ADPCM_A:
    """
    YM2610 ADPCM-A encoder for sound effects.
    Fixed 18.5kHz sample rate, 12-bit samples encoded to 4-bit.
    """
    # Adaptive step sizes for quantization (49 entries)
    STEP_SIZE = [
        16,   17,   19,   21,   23,   25,   28,
        31,   34,   37,   41,   45,   50,   55,
        60,   66,   73,   80,   88,   97,  107,
        118, 130,  143,  157,  173,  190,  209,
        230, 253,  279,  307,  337,  371,  408,
        449, 494,  544,  598,  658,  724,  796,
        876, 963, 1060, 1166, 1282, 1411, 1552
    ]

    # Step adjustment based on magnitude
    STEP_ADJ = [-1, -1, -1, -1, 2, 5, 7, 9]

    def __init__(self):
        self.reset()

    def reset(self):
        self.step_index = 0
        self.sample12 = 0

    def _encode_sample(self, sample12):
        """Encode a 12-bit sample to 4-bit ADPCM."""
        diff = sample12 - self.sample12
        sign = 0b1000 if diff < 0 else 0
        diff = abs(diff)

        magnitude = 0
        threshold = self.STEP_SIZE[self.step_index]

        if diff >= threshold:
            magnitude |= 0b0100
            diff -= threshold
        threshold >>= 1
        if diff >= threshold:
            magnitude |= 0b0010
            diff -= threshold
        threshold >>= 1
        if diff >= threshold:
            magnitude |= 0b0001

        adpcm4 = sign | magnitude

        # Update state by decoding
        self._decode_sample(adpcm4)
        return adpcm4

    def _decode_sample(self, adpcm4):
        """Decode 4-bit ADPCM to update state."""
        step_size = self.STEP_SIZE[self.step_index]
        sign = adpcm4 & 8
        magnitude = adpcm4 & 7

        quantized_diff = ((2 * magnitude + 1) * step_size) >> 3
        if sign:
            quantized_diff = -quantized_diff

        decoded = self.sample12 + quantized_diff
        decoded = max(-2048, min(decoded, 2047))

        new_index = self.step_index + self.STEP_ADJ[magnitude]
        new_index = max(0, min(new_index, 48))

        self.sample12 = decoded
        self.step_index = new_index
        return decoded

    def encode_s16(self, samples):
        """Encode 16-bit signed samples to ADPCM-A."""
        # Convert to 12-bit
        samples12 = [s >> 4 for s in samples]
        return self.encode(samples12)

    def encode(self, samples12):
        """Encode 12-bit samples to ADPCM-A."""
        self.reset()
        # Pad to 512-sample boundary (256 bytes)
        pad_len = ((len(samples12) + 511) // 512) * 512
        padding = [0] * (pad_len - len(samples12))
        adpcms = [self._encode_sample(s) for s in samples12 + padding]
        return adpcms


class ADPCM_B:
    """
    YM2610 ADPCM-B encoder for music.
    Variable sample rate (1.85kHz - 55.5kHz), 16-bit samples.
    """
    # Step adjustment table
    STEP_TABLE = [57, 57, 57, 57, 77, 102, 128, 153]

    def __init__(self):
        self.reset()

    def reset(self):
        self.step_size = 127
        self.sample16 = 0

    def _encode_sample(self, sample16):
        """Encode a 16-bit sample to 4-bit ADPCM."""
        diff = sample16 - self.sample16
        magnitude = (abs(diff) << 16) // (self.step_size << 14)
        magnitude = min(magnitude, 7)
        sign = 0b1000 if diff < 0 else 0

        adpcm4 = sign | magnitude
        self._decode_sample(adpcm4)
        return adpcm4

    def _decode_sample(self, adpcm4):
        """Decode 4-bit ADPCM to update state."""
        sign = adpcm4 & 8
        magnitude = adpcm4 & 7

        quantized_diff = ((2 * magnitude + 1) * self.step_size) >> 3
        if sign:
            quantized_diff = -quantized_diff

        decoded = self.sample16 + quantized_diff
        decoded = max(-32768, min(decoded, 32767))

        new_step = (self.step_size * self.STEP_TABLE[magnitude]) >> 6
        new_step = max(127, min(new_step, 24576))

        self.sample16 = decoded
        self.step_size = new_step
        return decoded

    def encode_s16(self, samples):
        """Encode 16-bit signed samples to ADPCM-B."""
        return self.encode(samples)

    def encode(self, samples16):
        """Encode 16-bit samples to ADPCM-B."""
        self.reset()
        # Pad to 512-sample boundary (256 bytes)
        pad_len = ((len(samples16) + 511) // 512) * 512
        padding = [0] * (pad_len - len(samples16))
        adpcms = [self._encode_sample(s) for s in list(samples16) + padding]
        return adpcms


def load_wav_file(source_path, yaml_dir, target_rate=None):
    """
    Load a WAV file and return samples and sample rate.
    Handles mono conversion and resampling if needed.
    """
    if not os.path.isabs(source_path):
        source_path = os.path.join(yaml_dir, source_path)

    if not os.path.exists(source_path):
        raise ProgearAssetsError(f"Audio file not found: {source_path}")

    try:
        with wave.open(source_path, 'rb') as w:
            channels = w.getnchannels()
            sample_width = w.getsampwidth()
            sample_rate = w.getframerate()
            n_frames = w.getnframes()
            raw_data = w.readframes(n_frames)
    except Exception as e:
        raise ProgearAssetsError(f"Failed to load audio file {source_path}: {e}")

    # Convert to samples (all normalized to 16-bit signed)
    if sample_width == 1:
        # 8-bit unsigned
        samples = struct.unpack(f'{len(raw_data)}B', raw_data)
        samples = [(s - 128) << 8 for s in samples]  # Convert to 16-bit signed
    elif sample_width == 2:
        # 16-bit signed
        samples = struct.unpack(f'<{len(raw_data)//2}h', raw_data)
        samples = list(samples)
    elif sample_width == 3:
        # 24-bit signed - extract high 16 bits
        if len(raw_data) % 3 != 0:
            raise ProgearAssetsError(f"Invalid 24-bit WAV: data length {len(raw_data)} "
                           f"is not divisible by 3")
        n_samples = len(raw_data) // 3
        samples = []
        for i in range(n_samples):
            # Little-endian 24-bit: low, mid, high bytes
            low = raw_data[i * 3]
            mid = raw_data[i * 3 + 1]
            high = raw_data[i * 3 + 2]
            # Combine to 24-bit signed, then take upper 16 bits
            val = low | (mid << 8) | (high << 16)
            if val >= 0x800000:  # Sign extend
                val -= 0x1000000
            samples.append(val >> 8)  # Keep upper 16 bits
    elif sample_width == 4:
        # 32-bit signed - extract high 16 bits
        samples = struct.unpack(f'<{len(raw_data)//4}i', raw_data)
        samples = [s >> 16 for s in samples]
    else:
        raise ProgearAssetsError(f"Unsupported sample width: {sample_width} bytes")

    # Convert stereo to mono
    if channels == 2:
        mono_samples = []
        for i in range(0, len(samples), 2):
            mono_samples.append((samples[i] + samples[i + 1]) // 2)
        samples = mono_samples

    # Resample if needed
    if target_rate and sample_rate != target_rate:
        samples = resample_audio(samples, sample_rate, target_rate)
        sample_rate = target_rate

    return samples, sample_rate, source_path


def resample_audio(samples, src_rate, dst_rate):
    """Simple linear interpolation resampling."""
    if src_rate == dst_rate:
        return samples

    ratio = src_rate / dst_rate
    out_len = int(len(samples) / ratio)
    result = []

    for i in range(out_len):
        src_pos = i * ratio
        src_idx = int(src_pos)
        frac = src_pos - src_idx

        if src_idx + 1 < len(samples):
            sample = int(samples[src_idx] * (1 - frac) + samples[src_idx + 1] * frac)
        else:
            sample = samples[src_idx] if src_idx < len(samples) else 0

        result.append(max(-32768, min(32767, sample)))

    return result


def pack_adpcm(adpcm_nibbles):
    """Pack 4-bit ADPCM nibbles into bytes (2 nibbles per byte)."""
    packed = []
    for i in range(0, len(adpcm_nibbles), 2):
        byte = (adpcm_nibbles[i] << 4) | adpcm_nibbles[i + 1]
        packed.append(byte)
    return bytes(packed)


def calculate_delta_n(sample_rate):
    """
    Calculate Delta-N value for ADPCM-B playback rate.
    Delta-N = (sample_rate / 55555) * 65536
    """
    delta_n = int((sample_rate / 55555.0) * 65536)
    return min(delta_n, 0xFFFF)


def parse_frame_spec(spec):
    """
    Parse a frame specification into a list of frame indices.

    Formats:
        12          -> [12]
        [0, 1, 2]   -> [0, 1, 2]
        [0-3]       -> [0, 1, 2, 3]
        [0-3, 8-11] -> [0, 1, 2, 3, 8, 9, 10, 11]
    """
    if isinstance(spec, int):
        return [spec]

    if isinstance(spec, list):
        result = []
        for item in spec:
            if isinstance(item, int):
                result.append(item)
            elif isinstance(item, str):
                # Parse range like "0-3"
                match = re.match(r'^(\d+)-(\d+)$', item.strip())
                if match:
                    start, end = int(match.group(1)), int(match.group(2))
                    if start > end:
                        raise ProgearAssetsError(f"Invalid frame range '{item}': "
                                       f"start ({start}) > end ({end})")
                    result.extend(range(start, end + 1))
                else:
                    result.append(int(item))
        return result

    if isinstance(spec, str):
        # Single range or number
        match = re.match(r'^(\d+)-(\d+)$', spec.strip())
        if match:
            start, end = int(match.group(1)), int(match.group(2))
            if start > end:
                raise ProgearAssetsError(f"Invalid frame range '{spec}': "
                               f"start ({start}) > end ({end})")
            return list(range(start, end + 1))
        return [int(spec)]

    raise ProgearAssetsError(f"Invalid frame specification: {spec}")


def load_and_validate_image(source_path, yaml_dir):
    """Load image (keeps original format to detect animated GIFs)."""
    # Resolve path relative to YAML file
    if not os.path.isabs(source_path):
        source_path = os.path.join(yaml_dir, source_path)

    if not os.path.exists(source_path):
        raise ProgearAssetsError(f"Source file not found: {source_path}")

    try:
        img = Image.open(source_path)
    except Exception as e:
        raise ProgearAssetsError(f"Failed to load image {source_path}: {e}")

    return img, source_path


def convert_to_rgba(img):
    """
    Convert image to RGBA, properly handling GIF transparency.
    GIF files use palette-based transparency which PIL doesn't automatically
    convert to alpha channel.
    """
    if img.mode == 'RGBA':
        return img

    if img.mode == 'P':
        # Check for transparency info in palette mode
        if 'transparency' in img.info:
            # Convert to RGBA, which will use the transparency info
            return img.convert('RGBA')
        elif 'background' in img.info:
            # GIF with background index - only treat as transparent if the
            # background color is black (common convention for transparency)
            bg_idx = img.info['background']
            pal = img.getpalette()
            bg_r, bg_g, bg_b = pal[bg_idx*3:(bg_idx+1)*3]

            # Only treat as transparent if background is black
            if bg_r == 0 and bg_g == 0 and bg_b == 0:
                indexed = list(img.getdata())
                rgba = img.convert('RGBA')
                pixels = list(rgba.getdata())
                new_pixels = []
                for i, (r, g, b, a) in enumerate(pixels):
                    if indexed[i] == bg_idx:
                        new_pixels.append((r, g, b, 0))  # Make transparent
                    else:
                        new_pixels.append((r, g, b, a))
                rgba.putdata(new_pixels)
                return rgba
            else:
                # Background is not black, just convert normally
                return img.convert('RGBA')
        else:
            # No transparency info - just convert
            return img.convert('RGBA')

    # For other modes, just convert
    return img.convert('RGBA')


def extract_frames(img, frame_width, frame_height, source_path):
    """Extract animation frames from sprite sheet or animated GIF."""
    img_width, img_height = img.size

    # Check if this is an animated GIF
    n_frames = getattr(img, 'n_frames', 1)
    is_animated = n_frames > 1

    if is_animated:
        # Animated GIF: extract each animation frame
        if img_width != frame_width or img_height != frame_height:
            raise ProgearAssetsError(
                f"{source_path}: Animated GIF size {img_width}x{img_height} "
                f"must match frame_size {frame_width}x{frame_height}"
            )

        frames = []
        for i in range(n_frames):
            img.seek(i)
            frame = img.convert('RGBA')
            frames.append(frame.copy())

        return frames, n_frames
    else:
        # Static image: treat as sprite sheet if frame_size differs from image size
        if img.mode != 'RGBA':
            img = convert_to_rgba(img)

        # If frame size matches image size, it's a single frame
        if frame_width == img_width and frame_height == img_height:
            return [img], 1

        # Validate dimensions for sprite sheet
        if img_width % frame_width != 0:
            raise ProgearAssetsError(
                f"{source_path}: Image width {img_width} is not divisible by frame width {frame_width}"
            )
        if img_height % frame_height != 0:
            raise ProgearAssetsError(
                f"{source_path}: Image height {img_height} is not divisible by frame height {frame_height}"
            )

        cols = img_width // frame_width
        rows = img_height // frame_height
        frame_count = cols * rows

        frames = []
        for row in range(rows):
            for col in range(cols):
                x = col * frame_width
                y = row * frame_height
                frame = img.crop((x, y, x + frame_width, y + frame_height))
                frames.append(frame)

        return frames, frame_count


# Box kind names as they appear in assets.yaml -> NGBoxKind bit values
BOX_KINDS = {
    'body': 0x01,
    'hurt': 0x02,
    'hit': 0x04,
    'guard': 0x08,
    'trigger': 0x10,
    'user1': 0x20,
    'user2': 0x40,
    'user3': 0x80,
}


def opaque_bounds(frame):
    """
    Tight bounding box of a frame's opaque pixels, as (x, y, w, h).

    Uses the same alpha >= 128 rule as the tile encoder, so an auto hurtbox
    matches exactly what the player can see. Returns None for a blank frame.
    """
    px = frame.load()
    w, h = frame.size
    min_x, min_y, max_x, max_y = w, h, -1, -1
    for y in range(h):
        for x in range(w):
            if px[x, y][3] >= 128:
                if x < min_x:
                    min_x = x
                if x > max_x:
                    max_x = x
                if y < min_y:
                    min_y = y
                if y > max_y:
                    max_y = y
    if max_x < 0:
        return None
    return (min_x, min_y, max_x - min_x + 1, max_y - min_y + 1)


def parse_box_value(asset_name, frame_index, kind_name, value, frame, frame_w, frame_h):
    """
    Normalise one box entry into a list of (x, y, w, h) tuples.

    Accepts a single [x, y, w, h], a list of them, the string 'auto' (the
    frame's opaque bounds) or 'none' (remove any inherited box of this kind).
    """
    if value is None or (isinstance(value, str) and value.lower() == 'none'):
        return []

    if isinstance(value, str):
        if value.lower() != 'auto':
            raise ProgearAssetsError(
                f"Visual asset '{asset_name}' frame {frame_index}: box '{kind_name}' "
                f"must be [x, y, w, h], 'auto' or 'none', got '{value}'")
        bounds = opaque_bounds(frame)
        if bounds is None:
            return []
        return [bounds]

    # A bare [x, y, w, h] versus a list of them
    if len(value) == 4 and all(isinstance(v, int) for v in value):
        boxes = [tuple(value)]
    else:
        boxes = [tuple(v) for v in value]

    for b in boxes:
        if len(b) != 4:
            raise ProgearAssetsError(
                f"Visual asset '{asset_name}' frame {frame_index}: box '{kind_name}' "
                f"needs 4 values [x, y, w, h], got {len(b)}")
        x, y, bw, bh = b
        if bw <= 0 or bh <= 0:
            raise ProgearAssetsError(
                f"Visual asset '{asset_name}' frame {frame_index}: box '{kind_name}' "
                f"has non-positive size {bw}x{bh}")
        # A box reaching outside the frame still mirrors correctly, but it is
        # nearly always a typo, so say so rather than silently accepting it.
        if x < 0 or y < 0 or x + bw > frame_w or y + bh > frame_h:
            print(f"Warning: '{asset_name}' frame {frame_index} box '{kind_name}' "
                  f"({x},{y},{bw},{bh}) extends outside the {frame_w}x{frame_h} frame",
                  file=sys.stderr)
    return boxes


def build_boxes(asset_name, spec, frames, frame_count, frame_w, frame_h):
    """
    Compile a 'boxes:' section into a flat box array plus a per-frame index.

    Boxes are stored in frame-local pixels from the frame's top-left corner.
    That keeps them independent of the actor's runtime anchor and makes
    mirroring exact (x' = frame_width - x - w).

    Returns (boxes, frame_entries, kinds_union) where boxes is a list of
    (x, y, w, h, kind) and frame_entries is one (first, count, kinds) per frame.
    """
    if not spec:
        return [], [], 0

    default_spec = spec.get('default', {}) or {}
    per_frame = spec.get('frames', {}) or {}

    for key in spec:
        if key not in ('default', 'frames'):
            raise ProgearAssetsError(
                f"Visual asset '{asset_name}': unknown 'boxes' section '{key}' "
                f"(expected 'default' or 'frames')")

    boxes = []
    frame_entries = []
    kinds_union = 0

    for frame_index in range(frame_count):
        frame = frames[frame_index] if frame_index < len(frames) else frames[0]

        # A frame's own entry overrides the default for that kind, so 'hurt:
        # none' on one frame of an invincible roll works as written.
        merged = dict(default_spec)
        override = per_frame.get(frame_index, {}) or {}
        for kind_name, value in override.items():
            merged[kind_name] = value

        first = len(boxes)
        frame_kinds = 0
        for kind_name, value in merged.items():
            if kind_name not in BOX_KINDS:
                raise ProgearAssetsError(
                    f"Visual asset '{asset_name}': unknown box kind '{kind_name}' "
                    f"(expected one of {', '.join(sorted(BOX_KINDS))})")
            bit = BOX_KINDS[kind_name]
            for (x, y, bw, bh) in parse_box_value(asset_name, frame_index, kind_name,
                                                  value, frame, frame_w, frame_h):
                boxes.append((x, y, bw, bh, bit))
                frame_kinds |= bit

        count = len(boxes) - first
        if first > 255 or count > 255:
            raise ProgearAssetsError(
                f"Visual asset '{asset_name}': more than 255 boxes; "
                f"split the asset or reduce box counts")
        frame_entries.append((first, count, frame_kinds))
        kinds_union |= frame_kinds

    return boxes, frame_entries, kinds_union


def get_rgba_pixels(frame):
    """Return RGBA pixel list cleanly across Pillow versions (avoids Pillow 14 warning)."""
    if hasattr(frame, 'get_flattened_data'):
        return list(frame.get_flattened_data())
    return list(frame.getdata())


def build_palette_from_frames(frames, max_colors=16, asset_name=None):
    """
    Build a single palette from all frames.
    Color 0 is always transparent.
    Returns: palette as list of (r5, g5, b5) tuples
    """
    colors = {}
    for frame in frames:
        pixels = get_rgba_pixels(frame)
        for r, g, b, a in pixels:
            if a < 128:
                continue  # Transparent
            # Quantize to 5-bit per channel (NeoGeo native)
            r5 = r >> 3
            g5 = g >> 3
            b5 = b >> 3
            key = (r5, g5, b5)
            colors[key] = colors.get(key, 0) + 1

    # Sort by frequency, take top colors (leave room for transparent)
    sorted_colors = sorted(colors.items(), key=lambda x: -x[1])
    palette = [(-1, -1, -1)]  # Index 0 = transparent (sentinel won't match real colors)
    for color, _ in sorted_colors[:max_colors - 1]:
        palette.append(color)

    if len(sorted_colors) > max_colors - 1:
        name_str = f"'{asset_name}'" if asset_name else "asset"
        print(f"Warning: {name_str} has {len(sorted_colors)} colors but NeoGeo "
              f"only supports {max_colors - 1} (plus transparent). "
              f"Colors will be approximated.", file=sys.stderr)

    return palette


def index_frame_with_palette(frame, palette):
    """Convert frame pixels to palette indices using an existing palette."""
    pixels = get_rgba_pixels(frame)
    indexed = []

    # Build a lookup dict for O(1) palette matching instead of O(n) list search
    palette_lookup = {color: idx for idx, color in enumerate(palette)}

    for r, g, b, a in pixels:
        if a < 128:
            indexed.append(0)  # Transparent
        else:
            r5 = r >> 3
            g5 = g >> 3
            b5 = b >> 3
            key = (r5, g5, b5)

            idx = palette_lookup.get(key)
            if idx is None:
                # Find closest color (fallback for colors not in palette)
                idx = 1
                min_dist = float('inf')
                for i, (pr, pg, pb) in enumerate(palette[1:], 1):
                    dist = (r5-pr)**2 + (g5-pg)**2 + (b5-pb)**2
                    if dist < min_dist:
                        min_dist = dist
                        idx = i
            indexed.append(idx)

    return indexed


def tile_to_crom(tile):
    """
    Convert a 16x16 tile to NeoGeo C-ROM format.
    Returns (c1_data, c2_data) - each 64 bytes.
    """
    c1_data = bytearray(64)
    c2_data = bytearray(64)

    # NeoGeo C-ROM 8x8 block order: Top-Right, Bottom-Right, Top-Left, Bottom-Left.
    # Within each 8-pixel row byte, bit 0 (LSB) is the leftmost pixel and bit 7
    # (MSB) is the rightmost pixel. Encoding in native hardware order means
    # hw h_flip=0 displays tiles unflipped.
    blocks = [
        (8, 0),   # Block 1: top-right
        (8, 8),   # Block 2: bottom-right
        (0, 0),   # Block 3: top-left
        (0, 8),   # Block 4: bottom-left
    ]

    byte_idx = 0
    for block_x, block_y in blocks:
        for row in range(8):
            # Collect 8 pixels left-to-right (LSB = leftmost pixel)
            pixels = []
            for col in range(8):
                x = block_x + col
                y = block_y + row
                pixels.append(tile[y][x])

            # Extract bitplanes
            bp0 = 0
            bp1 = 0
            bp2 = 0
            bp3 = 0
            for i, px in enumerate(pixels):
                bp0 |= ((px >> 0) & 1) << i
                bp1 |= ((px >> 1) & 1) << i
                bp2 |= ((px >> 2) & 1) << i
                bp3 |= ((px >> 3) & 1) << i

            c1_data[byte_idx] = bp0
            c1_data[byte_idx + 1] = bp1
            c2_data[byte_idx] = bp2
            c2_data[byte_idx + 1] = bp3
            byte_idx += 2

    return bytes(c1_data), bytes(c2_data)


def pack_scb1_entry(tile_idx, h_flip=0, v_flip=0, auto_anim=0, palette=0):
    """Pack a 20-bit C-ROM tile index and SCB1 attributes into a u32.

    Format:
      bits 31..16: tile_idx[15:0] (SCB1 word 0)
      bits 15.. 8: optional per-tile palette index (0 = use graphic's palette)
      bits  7.. 4: tile_idx[19:16]
      bits  3.. 2: auto_anim (0=none, 1=4-frame, 2=8-frame)
      bit       1: v_flip
      bit       0: h_flip
    """
    attr_lo = (
        (((tile_idx >> 16) & 0x0F) << 4)
        | ((auto_anim & 0x03) << 2)
        | ((v_flip & 1) << 1)
        | (h_flip & 1)
    )
    return ((tile_idx & 0xFFFF) << 16) | ((palette & 0xFF) << 8) | attr_lo


def pack_columns(tilemap, width, height, palette=None):
    """Reorder the row-major frames of a tilemap by columns, and put the palette in.

    Entries of assets with a palette per tile already have theirs (palette=None).
    """
    per_frame = width * height
    out = []
    for frame in range(0, len(tilemap), per_frame):
        for col in range(width):
            for row in range(height):
                entry = tilemap[frame + row * width + col]
                if palette is not None:
                    entry = (entry & 0xFFFF00FF) | (palette << 8)
                out.append(entry)
    return out


MAX_TRIMMED_COLUMNS = 12    # See MAX_SIMPLE_COLS in graphic_internal.h
MAX_TRIMMED_ROWS = 16


def trim_axis(start, length, size):
    """Tiles that cover pixels [start, start + length) of a frame that has size pixels.

    Returns (first pixel, tiles). Whole tiles of the frame if they are not more than
    needed, because other frames may then share them.
    """
    needed = (length + 15) // 16
    aligned = start // 16 * 16
    if (start + length - aligned + 15) // 16 == needed:
        return aligned, needed
    return min(start, size - needed * 16), needed


def trim_frames(name, frames):
    """Find the part of each frame that is not empty.

    Returns [(x, y, columns, rows), ...] with x and y in pixels.
    """
    shapes = []
    for number, frame in enumerate(frames):
        x, y, w, h = opaque_bounds(frame) or (0, 0, 1, 1)
        x, columns = trim_axis(x, w, frame.size[0])
        y, rows = trim_axis(y, h, frame.size[1])
        if columns > MAX_TRIMMED_COLUMNS or rows > MAX_TRIMMED_ROWS:
            raise ProgearAssetsError(
                f"Visual asset '{name}': frame {number} is {columns * 16}x{rows * 16} pixels "
                f"without its border, trimmed frames can have {MAX_TRIMMED_COLUMNS * 16}x"
                f"{MAX_TRIMMED_ROWS * 16}. Remove 'trim' or split it into two assets.")
        shapes.append((x, y, columns, rows))
    return shapes


class TilePool:
    """Global C-ROM tile pool with exact, H/V/HV-flip, and empty-tile deduplication."""

    TILE_SIZE = 64  # bytes per tile per C-ROM chip

    def __init__(self, tile_start=512):
        self.c1_data = bytearray(tile_start * self.TILE_SIZE)
        self.c2_data = bytearray(tile_start * self.TILE_SIZE)
        self.next_tile = tile_start
        self.tile_map = {}  # canonical 256-byte tile -> tile_idx
        self.total_requests = 0
        self.dedup_hits = 0
        self.empty_hits = 0

    def align(self, alignment):
        """Pad C-ROM with empty tiles until next_tile is a multiple of alignment."""
        rem = self.next_tile % alignment
        if rem != 0:
            pad = alignment - rem
            self.c1_data.extend(bytes(pad * self.TILE_SIZE))
            self.c2_data.extend(bytes(pad * self.TILE_SIZE))
            self.next_tile += pad

    def add_tile(self, tile, dedup=True):
        """Add a 16x16 indexed tile to C-ROM.

        Returns (tile_idx, h_flip, v_flip).
        """
        self.total_requests += 1
        flat = bytes(px for row in tile for px in row)

        if dedup:
            if not any(flat):
                self.empty_hits += 1
                return 0, 0, 0

            # Exact match
            existing = self.tile_map.get(flat)
            if existing is not None:
                self.dedup_hits += 1
                return existing, 0, 0

            # H-flipped match
            h_flat = bytes(px for row in tile for px in reversed(row))
            existing = self.tile_map.get(h_flat)
            if existing is not None:
                self.dedup_hits += 1
                return existing, 1, 0

            # V-flipped match
            v_flat = bytes(px for row in reversed(tile) for px in row)
            existing = self.tile_map.get(v_flat)
            if existing is not None:
                self.dedup_hits += 1
                return existing, 0, 1

            # HV-flipped match
            hv_flat = bytes(px for row in reversed(tile) for px in reversed(row))
            existing = self.tile_map.get(hv_flat)
            if existing is not None:
                self.dedup_hits += 1
                return existing, 1, 1

        tile_idx = self.next_tile
        if tile_idx >= (1 << 20):
            raise ProgearAssetsError("C-ROM exceeded 20-bit hardware tile limit (1,048,576 tiles)")
        c1, c2 = tile_to_crom(tile)
        self.c1_data.extend(c1)
        self.c2_data.extend(c2)
        self.next_tile += 1

        # Index non-empty tiles so later deduplicated assets can also reuse them
        if any(flat) and flat not in self.tile_map:
            self.tile_map[flat] = tile_idx

        return tile_idx, 0, 0


def rgb5_to_neogeo_color(r, g, b):
    """Convert 5-bit RGB to NeoGeo 16-bit color format."""
    r_lsb = r & 1
    g_lsb = g & 1
    b_lsb = b & 1
    r_upper = (r >> 1) & 0xF
    g_upper = (g >> 1) & 0xF
    b_upper = (b >> 1) & 0xF

    color = (r_lsb << 14) | (g_lsb << 13) | (b_lsb << 12)
    color |= (r_upper << 8) | (g_upper << 4) | b_upper

    return color


def process_palette_def(pal_name, pal_def, yaml_dir):
    """
    Process an explicit palette definition from the palettes: section.
    Returns: list of (r5, g5, b5) tuples (16 colors)
    """
    if 'colors' in pal_def:
        # Manual color definition - already in NeoGeo format
        colors = pal_def['colors']
        if len(colors) > 16:
            print(f"Warning: palette '{pal_name}' has more than 16 colors, truncating",
                  file=sys.stderr)
            colors = colors[:16]
        # Convert NeoGeo colors back to RGB5 for consistency
        palette = []
        for i, c in enumerate(colors):
            if i == 0:
                # Use sentinel value that won't match any real color
                # This prevents black (0,0,0) from matching transparent
                palette.append((-1, -1, -1))
            else:
                # Extract RGB5 from NeoGeo format
                r = ((c >> 8) & 0xF) << 1 | ((c >> 14) & 1)
                g = ((c >> 4) & 0xF) << 1 | ((c >> 13) & 1)
                b = (c & 0xF) << 1 | ((c >> 12) & 1)
                palette.append((r, g, b))
        # Pad to 16
        while len(palette) < 16:
            palette.append((0, 0, 0))
        return palette

    elif 'source' in pal_def:
        # Extract palette from image
        source_path = pal_def['source']
        if not os.path.isabs(source_path):
            source_path = os.path.join(yaml_dir, source_path)

        if not os.path.exists(source_path):
            raise ProgearAssetsError(f"Palette '{pal_name}' source not found: {source_path}")

        try:
            img = Image.open(source_path)
            if img.mode != 'RGBA':
                img = convert_to_rgba(img)
        except Exception as e:
            raise ProgearAssetsError(f"Failed to load palette source '{source_path}': {e}")

        # Build palette from image
        return build_palette_from_frames([img], max_colors=16, asset_name=pal_name)

    else:
        raise ProgearAssetsError(
            f"Palette '{pal_name}' must have either 'colors' or 'source'"
        )


# 4x4 Bayer ordered dithering matrix normalized to [-1.0, +1.0] for RGB5 high-color quantization
BAYER_4X4 = (
    (-0.9375,  0.0625, -0.6875,  0.3125),
    ( 0.5625, -0.4375,  0.8125, -0.1875),
    (-0.5625,  0.4375, -0.8125,  0.1875),
    ( 0.9375, -0.0625,  0.6875, -0.3125),
)


def _brightness_levels():
    """The level of 5 bits, with a fraction, that shows as each value of 8 bits.

    A resistor for each bit makes the voltage, so the 32 levels are not quite evenly spaced.
    """
    conductance = [1 / ohm for ohm in (3900, 2200, 1000, 470, 220)]
    shown = [255 * sum(c for bit, c in enumerate(conductance) if v >> bit & 1) / sum(conductance)
             for v in range(32)]
    levels = []
    v = 0
    for value in range(256):
        while v < 30 and shown[v + 1] <= value:
            v += 1
        levels.append(v + (value - shown[v]) / (shown[v + 1] - shown[v]))
    return levels


LEVELS = _brightness_levels()


def _rgb5_dist(c1, c2):
    """Perceptually weighted squared distance between two RGB5 tuples."""
    dr = c1[0] - c2[0]
    dg = c1[1] - c2[1]
    db = c1[2] - c2[2]
    return 2 * dr * dr + 4 * dg * dg + 3 * db * db


def _fit_rgb5_palette(color_counts, max_colors=15, start=None):
    """Fit up to max_colors NeoGeo RGB5 colors to a weighted {rgb5: count} histogram.

    Every color belongs to its nearest one in the palette, which moves to their middle, until
    nothing changes. A color that is rare but far from the others gets a place too.

    start: palette to begin with, if a similar histogram was fitted before.
    """
    if not color_counts:
        return [(-1, -1, -1)] + [(0, 0, 0)] * 15
    if len(color_counts) <= max_colors:
        cols = sorted(color_counts.keys(), key=lambda c: (-color_counts[c], c))
        return [(-1, -1, -1)] + cols + [(0, 0, 0)] * (15 - len(cols))

    items = sorted(color_counts.items(), key=lambda e: (-e[1], e[0]))
    centers = [tuple(map(float, c)) for c in dict.fromkeys(start[1:])] if start else []
    if not centers:
        centers = [items[0][0]]
    far = [min(_rgb5_dist(c, m) for m in centers) for c, _ in items]
    while len(centers) < max_colors:
        best = max(range(len(items)), key=lambda i: far[i] * math.sqrt(items[i][1]))
        centers.append(items[best][0])
        far = [min(d, _rgb5_dist(c, centers[-1])) for d, (c, _) in zip(far, items)]

    for _ in range(4 if start else 12):
        sums = [[0, 0, 0, 0] for _ in centers]
        for (r, g, b), count in items:
            dists = [2 * (r - x) * (r - x) + 4 * (g - y) * (g - y) + 3 * (b - z) * (b - z)
                     for x, y, z in centers]
            part = sums[dists.index(min(dists))]
            part[0] += r * count
            part[1] += g * count
            part[2] += b * count
            part[3] += count
        moved = [(r / n, g / n, b / n) if n else old
                 for (r, g, b, n), old in zip(sums, centers)]
        if moved == centers:
            break
        centers = moved

    cols = list(dict.fromkeys((int(r + 0.5), int(g + 0.5), int(b + 0.5)) for r, g, b in centers))
    return [(-1, -1, -1)] + cols + [(0, 0, 0)] * (15 - len(cols))


def _palette_errors(palette, colors):
    """How far each of these colors is from its nearest one in the palette."""
    active = list(dict.fromkeys(palette[1:]))
    return {
        (r, g, b): min([2 * (r - x) * (r - x) + 4 * (g - y) * (g - y) + 3 * (b - z) * (b - z)
                        for x, y, z in active])
        for r, g, b in colors
    }


# ============================================================================
# Levels, and the Numbers of the Palettes
# ============================================================================

class PaletteNumbers:
    """Gives palettes their numbers. Those of different levels can have the same ones"""
    FIRST = 16      # The ones before are for the fix layer
    END = 256
    LONG = 16

    def __init__(self, level_names=()):
        self.level_names = list(level_names)
        # Who has which number, for each level. Without levels the whole game is one
        self.owners = [{} for _ in self.level_names or [None]]

    def _owners_in(self, levels):
        return self.owners if levels is None else [self.owners[i] for i in sorted(levels)]

    def put(self, number, owner, levels=None):
        for owners in self._owners_in(levels):
            owners.setdefault(number, owner)

    def take(self, owner, levels=None, count=1):
        """`count` numbers in a row that nobody has in these levels. None: in all.

        Long rows come from the other end than single numbers, which would cut the room for them
        into pieces"""
        where = self._owners_in(levels)
        firsts = range(self.FIRST, self.END + 1 - count)
        for first in reversed(firsts) if count >= self.LONG else firsts:
            numbers = range(first, first + count)
            if not any(n in owners for owners in where for n in numbers):
                for n in numbers:
                    self.put(n, owner, levels)
                return first
        raise ProgearAssetsError(self._full(owner, levels, count))

    def in_use(self):
        """Every number that some level has"""
        return sorted({n for owners in self.owners for n in owners if n >= self.FIRST})

    def _full(self, owner, levels, count):
        fullest = max(self._owners_in(levels), key=len)
        level = (f"level '{self.level_names[self.owners.index(fullest)]}'" if self.level_names
                 else 'the game')
        shares = {}
        for name in fullest.values():
            shares[name] = shares.get(name, 0) + 1
        most = sorted(shares.items(), key=lambda item: -item[1])[:6]
        return (f"No palette is left for '{owner}'"
                + (f", which needs {count} in a row" if count > 1 else '')
                + f": {level} has {len(fullest)} of the {self.END - self.FIRST} for sprites.\n"
                + "  Most of them: " + ', '.join(f'{name} {n}' for name, n in most) + '\n'
                + "  Assets that are never on the screen together can share them: see \"Levels\" in "
                  "tools/README.md.\n"
                  "  Or lower 'max_palettes', or give several assets the same 'palette'.")


def add_palette(palette_registry, name, colors, owner=None, levels=None):
    """Register a palette with a number of its own and return that"""
    index = palette_registry['_numbers'].take(owner or name, levels)
    palette_registry[name] = {'index': index, 'colors': colors, 'levels': levels}
    return index


def reserve_palettes(palette_registry, name, definition, levels):
    """Numbers whose colors the game sets by itself"""
    count = definition['reserve']
    if not isinstance(count, int) or not 1 <= count <= 240 or len(definition) > 1:
        raise ProgearAssetsError(f"Palette '{name}': 'reserve' is a number of palettes from 1 to "
                                 "240, and stands alone")
    first = palette_registry['_numbers'].take(name, levels, count)
    palette_registry['_reserved'].append({'name': name, 'index': first, 'count': count,
                                          'levels': levels})


def levels_of(definition):
    """Numbers of the levels that an asset belongs to, or None for the whole game"""
    return definition.get('_levels')


def level_members(level, members):
    members = [members] if isinstance(members, str) else members or []
    if not isinstance(members, list):
        raise ProgearAssetsError(f"Level '{level}' has to be a list of names")
    return members


def process_levels(config):
    """
    Find out who belongs to which levels.

    `levels` lists visual assets, tilemaps and palettes by name. What is in no list belongs to
    the whole game. What a thing uses belongs to the same levels: the tileset of a tilemap,
    and the named palettes of both.

    Returns: the names of the levels, and {kind: {name: set of numbers, or None for all}}
    for the kinds 'visual_assets', 'tilemaps' and 'palettes'
    """
    assets = {a.get('name'): a for a in config.get('visual_assets', [])}
    tilemaps = {t.get('name'): t for t in config.get('tilemaps', [])}
    palettes = config.get('palettes', {})
    lists = config.get('levels') or {}
    for definition in (*assets.values(), *tilemaps.values()):
        if 'levels' in definition or 'level' in definition:
            raise ProgearAssetsError(f"'{definition['name']}': put this name into the list of its "
                                     "level, in the section 'levels'")
    if not isinstance(lists, dict):
        raise ProgearAssetsError("'levels' has to be names with a list each, like: "
                                 "docks: [harbor, crane]")

    listed = {}
    for number, (level, members) in enumerate(lists.items()):
        if not re.fullmatch(r'\w+', str(level)) or str(level).upper() == 'COUNT':
            raise ProgearAssetsError(f"Level '{level}': a name is made of letters, digits and _, "
                                     "and it can not be 'count'")
        for member in level_members(level, members):
            if member not in assets and member not in tilemaps and member not in palettes:
                known = [str(n) for n in (*assets, *tilemaps, *palettes)]
                close = difflib.get_close_matches(str(member), known, 1)
                raise ProgearAssetsError(
                    f"Level '{level}': there is no visual asset, tilemap or palette '{member}'."
                    + (f" Is it '{close[0]}'?" if close else ''))
            listed.setdefault(member, set()).add(number)
    if len(lists) > 255:
        raise ProgearAssetsError(f"{len(lists)} levels, and there can be 255")

    def joined(name, users):
        """The levels of something that has to be there for others too"""
        if name not in listed and not users:
            return None
        everything = [listed.get(name, set()), *users]
        return None if None in everything else set().union(*everything)

    tilemap_levels = {name: listed.get(name, listed.get(t.get('tileset')))
                      for name, t in tilemaps.items()}
    asset_levels = {name: joined(name, [tilemap_levels[t] for t, tilemap in tilemaps.items()
                                        if tilemap.get('tileset') == name])
                    for name in assets}

    users = {}
    for name, asset in assets.items():
        users.setdefault(asset.get('palette', name), []).append(asset_levels[name])
    for name, tilemap in tilemaps.items():
        refs = [tilemap.get('default_palette')]
        refs += [pal_range.get('palette') for pal_range in tilemap.get('tileset_palettes', [])]
        for ref in refs:
            users.setdefault(ref, []).append(tilemap_levels[name])
    palette_levels = {name: joined(name, users.get(name, [])) for name in palettes}

    return ([str(level) for level in lists],
            {'visual_assets': asset_levels, 'tilemaps': tilemap_levels, 'palettes': palette_levels})


def process_highcolor_visual_asset(asset_def, yaml_dir, tile_pool, palette_registry):
    """Compile a 24-bit image into a multi-palette per-tile high-color visual asset.

    Splits the image into 16x16 tiles, clusters tiles across up to max_palettes
    15-color NeoGeo palettes (minimizing perceptual RGB5 error), applies optional
    4x4 Bayer ordered dithering, and packs each tile's winning palette index into
    bits 15..8 of its 32-bit SCB1 tilemap entry (NG_PAL_PER_TILE).
    """
    name = asset_def['name']
    source = asset_def['source']
    max_palettes = int(asset_def.get('max_palettes', 8))
    if max_palettes < 1 or max_palettes > 128:
        raise ProgearAssetsError(
            f"High-color asset '{name}': max_palettes must be 1..128 (got {max_palettes})"
        )
    use_dither = bool(asset_def.get('dither', True))

    img, source_path = load_and_validate_image(source, yaml_dir)
    frame_size = asset_def.get('frame_size')
    if frame_size:
        frame_width, frame_height = int(frame_size[0]), int(frame_size[1])
    else:
        frame_width, frame_height = img.size
    if frame_width % 16 != 0 or frame_height % 16 != 0:
        raise ProgearAssetsError(
            f"High-color asset '{name}': dimensions {frame_width}x{frame_height} must be multiples of 16"
        )

    frames, frame_count = extract_frames(img, frame_width, frame_height, source_path)
    tiles_x = frame_width // 16
    tiles_y = frame_height // 16
    tiles_per_frame = tiles_x * tiles_y

    # Extract per-tile RGBA grids and RGB5 color histograms
    tile_pixels = []  # list of 16x16 RGBA tuples
    tile_hists = []   # list of {rgb5: count}
    tile_means = []   # list of (mean_r, mean_g, mean_b) for farthest-point init
    nonempty_indices = []

    for frame in frames:
        px_data = list(
            frame.get_flattened_data()
            if hasattr(frame, "get_flattened_data")
            else frame.getdata()
        )
        for ty in range(tiles_y):
            for tx in range(tiles_x):
                grid = []
                hist = {}
                sr = sg = sb = cnt = 0
                for py in range(16):
                    row_off = (ty * 16 + py) * frame_width + tx * 16
                    row = []
                    for px in range(16):
                        r, g, b, a = px_data[row_off + px]
                        row.append((r, g, b, a))
                        if a >= 128:
                            c5 = (int(LEVELS[r] + 0.5), int(LEVELS[g] + 0.5), int(LEVELS[b] + 0.5))
                            hist[c5] = hist.get(c5, 0) + 1
                            sr += c5[0]
                            sg += c5[1]
                            sb += c5[2]
                            cnt += 1
                    grid.append(row)
                idx = len(tile_pixels)
                tile_pixels.append(grid)
                tile_hists.append(hist)
                if cnt > 0:
                    tile_means.append((sr / cnt, sg / cnt, sb / cnt))
                    nonempty_indices.append(idx)
                else:
                    tile_means.append((0.0, 0.0, 0.0))

    k = min(max_palettes, max(1, len(nonempty_indices)))

    # Deterministic farthest-point seed selection on tile mean colors
    if nonempty_indices:
        seed_indices = [nonempty_indices[0]]
        while len(seed_indices) < k:
            best_idx = nonempty_indices[0]
            best_dist = -1.0
            for ti in nonempty_indices:
                if ti in seed_indices:
                    continue
                m = tile_means[ti]
                dmin = min(_rgb5_dist(m, tile_means[si]) for si in seed_indices)
                if dmin > best_dist:
                    best_dist = dmin
                    best_idx = ti
            seed_indices.append(best_idx)
        palettes = [_fit_rgb5_palette(tile_hists[si]) for si in seed_indices]
    else:
        palettes = [[(-1, -1, -1)] + [(0, 0, 0)] * 15]

    # Give each tile the palette that suits it best, and fit the palettes to their tiles
    assignments = [-1] * len(tile_pixels)
    colors = set().union(*(tile_hists[ti] for ti in nonempty_indices))
    errors = [None] * len(palettes)
    for _ in range(10):
        errors = [e or _palette_errors(p, colors) for e, p in zip(errors, palettes)]
        changed = set()
        costs = []
        for ti in nonempty_indices:
            hist = tile_hists[ti].items()
            each = [sum([e[c] * n for c, n in hist]) for e in errors]
            best_p = each.index(min(each))
            costs.append((each[best_p], ti))
            if assignments[ti] != best_p:
                changed.update((assignments[ti], best_p))
                assignments[ti] = best_p
        # One that nobody uses helps the tile that needs it most
        costs.sort()
        for pi in sorted(set(range(k)) - set(assignments)):
            ti = costs.pop()[1]
            changed.update((assignments[ti], pi))
            assignments[ti] = pi
        changed.discard(-1)
        if not changed:
            break
        for pi in changed:
            merged = {}
            for ti in nonempty_indices:
                if assignments[ti] == pi:
                    for c5, cnt in tile_hists[ti].items():
                        merged[c5] = merged.get(c5, 0) + cnt
            if merged:
                palettes[pi] = _fit_rgb5_palette(merged, start=palettes[pi])
                errors[pi] = None
    assignments = [max(pi, 0) for pi in assignments]

    # Register all K palettes in the sprite palette bank (16..255)
    pal_hw_indices = []
    for pi, pal in enumerate(palettes):
        pal_hw_indices.append(add_palette(palette_registry, f"{name}_p{pi}", pal, owner=name,
                                          levels=levels_of(asset_def)))

    # Quantize every tile against its assigned palette with optional 4x4 Bayer dithering
    start_next_tile = tile_pool.next_tile
    base_tile = start_next_tile
    tilemap = []
    allow_dedup = asset_def.get('dedup', True)

    for ti, grid in enumerate(tile_pixels):
        pi = assignments[ti]
        pal = palettes[pi]
        hw_pal = pal_hw_indices[pi]
        active = pal[1:]
        cache = {}
        indexed_tile = []
        for py in range(16):
            row_out = []
            b_row = BAYER_4X4[py & 3]
            for px in range(16):
                r, g, b, a = grid[py][px]
                if a < 128:
                    row_out.append(0)
                    continue
                if use_dither:
                    d_off = b_row[px & 3] * 1.15
                    r5 = max(0, min(31, int(LEVELS[r] + d_off + 0.5)))
                    g5 = max(0, min(31, int(LEVELS[g] + d_off + 0.5)))
                    b5 = max(0, min(31, int(LEVELS[b] + d_off + 0.5)))
                else:
                    r5, g5, b5 = LEVELS[r], LEVELS[g], LEVELS[b]
                key = (r5, g5, b5)
                best_i = cache.get(key)
                if best_i is None:
                    best_d = 1 << 30
                    best_i = 1
                    for ci, pc in enumerate(active, start=1):
                        d = _rgb5_dist(key, pc)
                        if d < best_d:
                            best_d = d
                            best_i = ci
                            if d == 0:
                                break
                    cache[key] = best_i
                row_out.append(best_i)
            indexed_tile.append(row_out)

        tile_idx, h_flip, v_flip = tile_pool.add_tile(indexed_tile, dedup=allow_dedup)
        tilemap.append(pack_scb1_entry(tile_idx, h_flip, v_flip, 0, palette=hw_pal))

    unique_tiles_added = tile_pool.next_tile - start_next_tile
    asset_info = {
        'name': name,
        'base_tile': base_tile,
        'width_pixels': frame_width,
        'height_pixels': frame_height,
        'width_tiles': tiles_x,
        'height_tiles': tiles_y,
        'tiles_per_frame': tiles_per_frame,
        'frame_count': frame_count,
        'animations': [],
        'palette_name': None,  # Per-tile palette embedded in SCB1 bits 15..8
        'palette_idx': 0,
        'tilemap': tilemap,
        'boxes': [],
        'frame_boxes': [],
        'box_kinds': 0,
        'highcolor_palettes': len(pal_hw_indices),
    }
    return palettes[0], asset_info, unique_tiles_added


LIT_BANDS = 6  # NG_PICTURE_BANDS


def process_lit_picture(asset_def, yaml_dir, tile_pool, palette_registry):
    """Compile a picture that lights shine on place by place (mode: lit).

    The picture is divided into columns of 16 pixels and bands of some rows of tiles, and
    where these cross is a place with 15 colors of its own. Places that are on the screen
    together have different palettes, so NGLitCreatePicture() can light each of them for
    itself. The palettes of a band come back every `zones` columns, and the tiles already
    have their numbers. So scrolling costs nothing but the colors of the column that enters.

    The colors of all places are in ROM, as offsets into the table that lights them.
    """
    name = asset_def['name']
    zones = int(asset_def.get('zones', 22))
    if not 1 <= zones <= 32:
        raise ProgearAssetsError(f"Lit picture '{name}': zones must be 1..32 (got {zones})")
    img, source_path = load_and_validate_image(asset_def['source'], yaml_dir)
    width, height = img.size
    if width % 16 or height % 16:
        raise ProgearAssetsError(f"Lit picture '{name}': the size {width}x{height} has to be a "
                                 "multiple of 16")
    if 'frame_size' in asset_def or asset_def.get('animations'):
        raise ProgearAssetsError(f"Lit picture '{name}': it can not be animated")
    columns, rows = width // 16, height // 16
    bands = asset_def.get('bands') or [min(2, rows - y) for y in range(0, rows, 2)]
    if not isinstance(bands, list) or any(not isinstance(b, int) or b < 1 for b in bands):
        raise ProgearAssetsError(f"Lit picture '{name}': bands is a list of rows, like [2, 3, 3]")
    if sum(bands) != rows or len(bands) > LIT_BANDS:
        raise ProgearAssetsError(
            f"Lit picture '{name}': bands has to add up to its {rows} rows of tiles, in at most "
            f"{LIT_BANDS} bands (got {bands})")

    pixels = img.load()
    first = palette_registry['_numbers'].take(name, levels_of(asset_def), zones * len(bands))
    start_next_tile = tile_pool.next_tile
    tilemap = [None] * (columns * rows)
    colors = []
    top = 0
    for band, band_rows in enumerate(bands):
        for column in range(columns):
            place = [[pixels[column * 16 + x, top * 16 + y] for x in range(16)]
                     for y in range(band_rows * 16)]
            exact = [[tuple(int(LEVELS[v] + 0.5) for v in c[:3]) if c[3] >= 128 else None
                      for c in line] for line in place]
            counts = {}
            for line in exact:
                for c in line:
                    if c is not None:
                        counts[c] = counts.get(c, 0) + 1
            palette = _fit_rgb5_palette(counts)[1:]
            nearest = {c: 1 + min(range(15), key=lambda i, c=c: _rgb5_dist(c, palette[i]))
                       for c in counts}
            nearest[None] = 0
            colors.append(palette)
            for row in range(band_rows):
                tile = [[nearest[c] for c in line] for line in exact[row * 16:row * 16 + 16]]
                index, h_flip, v_flip = tile_pool.add_tile(tile, dedup=asset_def.get('dedup', True))
                tilemap[(top + row) * columns + column] = pack_scb1_entry(
                    index, h_flip, v_flip, 0, palette=first + band * zones + column % zones)
        top += band_rows

    asset_info = {
        'name': name,
        'base_tile': start_next_tile,
        'width_pixels': width,
        'height_pixels': height,
        'width_tiles': columns,
        'height_tiles': rows,
        'tiles_per_frame': columns * rows,
        'frame_count': 1,
        'animations': [],
        'palette_name': None,
        'palette_idx': 0,
        'tilemap': tilemap,
        'boxes': [],
        'frame_boxes': [],
        'box_kinds': 0,
        'lit_picture': {'palette': first, 'zones': zones, 'bands': bands, 'colors': colors},
    }
    return None, asset_info, tile_pool.next_tile - start_next_tile


def parse_visual_animations(name, asset_def, frame_count):
    """Parse animations dictionary for a visual asset (standard or normal_lit)."""
    animations = asset_def.get('animations', {})
    anim_defs = []

    for anim_name, anim_spec in animations.items():
        durations = None
        if isinstance(anim_spec, dict):
            if 'frame' in anim_spec:
                frame_list = [anim_spec['frame']]
            elif 'frames' in anim_spec:
                frame_list = parse_frame_spec(anim_spec['frames'])
            else:
                raise ProgearAssetsError(
                    f"Visual asset '{name}' animation '{anim_name}': missing 'frame' or 'frames'"
                )
            if anim_spec.get('ping_pong', False) and len(frame_list) > 2:
                frame_list = frame_list + list(reversed(frame_list[1:-1]))
            speed = anim_spec.get('speed', 4)
            loop = anim_spec.get('loop', True)
            if 'durations' in anim_spec:
                durations = [int(d) for d in anim_spec['durations']]
                if len(durations) != len(frame_list):
                    raise ProgearAssetsError(
                        f"Visual asset '{name}' animation '{anim_name}': "
                        f"durations length ({len(durations)}) must match frames ({len(frame_list)})"
                    )
        else:
            frame_list = [anim_spec]
            speed = 4
            loop = True

        # Validate frame indices
        for f in frame_list:
            if f < 0 or f >= frame_count:
                raise ProgearAssetsError(
                    f"Visual asset '{name}' animation '{anim_name}': "
                    f"frame {f} out of range (0-{frame_count-1})"
                )

        is_contiguous = (frame_list == list(range(frame_list[0], frame_list[0] + len(frame_list))))
        anim_defs.append({
            'name': anim_name,
            'first_frame': frame_list[0],
            'frame_count': len(frame_list),
            'speed': speed,
            'loop': 1 if loop else 0,
            'frames': None if is_contiguous else frame_list,
            'durations': durations,
        })

    return anim_defs


def process_normal_lit_visual_asset(asset_def, yaml_dir, tile_pool, palette_registry,
                                    is_tileset=False):
    """Compile a diffuse PNG + tangent-space normal-map PNG into a 15-bucket
    palette-space normal-mapped asset (mode: normal_lit) for NGDynLight.

    Supports single images, multi-frame sprite sheets (`frame_size`, `animations`,
    `boxes`), sequential TMX tilesets (`is_tileset=True`), and consecutive hardware
    palette block reservation (`palette_slots: N`) for instanced actors or spatial
    tilemap lighting zones.
    """
    name = asset_def['name']
    source = asset_def['source']
    normal_src = asset_def.get('normal_map')
    if not normal_src:
        raise ProgearAssetsError(f"normal_lit asset '{name}' missing 'normal_map' field")
    specular = max(0, min(31, int(asset_def.get('specular', 16))))
    palette_slots = int(asset_def.get('palette_slots', 1))
    if palette_slots < 1 or palette_slots > 64:
        raise ProgearAssetsError(
            f"normal_lit asset '{name}': palette_slots must be 1..64 (got {palette_slots})"
        )

    diff_img, source_path = load_and_validate_image(source, yaml_dir)
    norm_img, norm_path = load_and_validate_image(normal_src, yaml_dir)
    if diff_img.size != norm_img.size:
        raise ProgearAssetsError(
            f"normal_lit asset '{name}': diffuse {diff_img.size} != normal_map {norm_img.size}"
        )

    img_w, img_h = diff_img.size
    frame_size = asset_def.get('frame_size')
    if frame_size:
        if len(frame_size) != 2:
            raise ProgearAssetsError(f"normal_lit asset '{name}': frame_size must be [width, height]")
        frame_width, frame_height = frame_size
        if frame_width % 16 != 0 or frame_height % 16 != 0:
            raise ProgearAssetsError(
                f"normal_lit asset '{name}': frame_size {frame_width}x{frame_height} must be multiple of 16"
            )
    else:
        frame_width, frame_height = img_w, img_h
        if frame_width % 16 != 0 or frame_height % 16 != 0:
            raise ProgearAssetsError(
                f"normal_lit asset '{name}': size {frame_width}x{frame_height} must be multiple of 16"
            )

    diff_frames, frame_count = extract_frames(diff_img, frame_width, frame_height, source_path)
    norm_frames, norm_frame_count = extract_frames(norm_img, frame_width, frame_height, norm_path)
    if norm_frame_count != frame_count:
        raise ProgearAssetsError(
            f"normal_lit asset '{name}': diffuse frames ({frame_count}) != normal_map frames ({norm_frame_count})"
        )

    anim_defs = parse_visual_animations(name, asset_def, frame_count)
    box_list, frame_box_list, box_kinds = build_boxes(
        name, asset_def.get('boxes'), diff_frames, frame_count, frame_width, frame_height
    )

    def _frame_pixels(im):
        return list(
            im.get_flattened_data()
            if hasattr(im, "get_flattened_data")
            else im.getdata()
        )

    diff_frame_px = [_frame_pixels(f) for f in diff_frames]
    norm_frame_px = [_frame_pixels(f) for f in norm_frames]

    # Build unified deduplicated 6D histogram across ALL frames: (r5, g5, b5, nxq, nyq, nzq) -> count
    hist6 = {}
    for dpx, npx in zip(diff_frame_px, norm_frame_px):
        for (r, g, b, a), (nr, ng, nb, _) in zip(dpx, npx):
            if a < 128:
                continue
            r5, g5, b5 = r >> 3, g >> 3, b >> 3
            nx = (nr - 128.0) / 127.0
            ny = (ng - 128.0) / 127.0
            nz = (nb - 128.0) / 127.0
            nlen = math.sqrt(nx * nx + ny * ny + nz * nz)
            if nlen > 1e-4:
                nx, ny, nz = nx / nlen, ny / nlen, nz / nlen
            else:
                nx, ny, nz = 0.0, 0.0, 1.0
            key = (r5, g5, b5, int(round(nx * 15)), int(round(ny * 15)), int(round(nz * 15)))
            hist6[key] = hist6.get(key, 0) + 1

    # Weight normals heavily so bevel directions always get distinct palette buckets
    def dist6(p, c):
        dr = p[0] - c[0]
        dg = p[1] - c[1]
        db = p[2] - c[2]
        dnx = p[3] - c[3]
        dny = p[4] - c[4]
        dnz = p[5] - c[5]
        return (dr * dr + dg * dg + db * db) + 3.0 * (dnx * dnx + dny * dny + dnz * dnz)

    keys = sorted(hist6.keys(), key=lambda x: -hist6[x])
    k = min(15, max(1, len(keys)))

    # Farthest-point initialization in 6D albedo+normal space
    centroids = [tuple(float(v) for v in keys[0])] if keys else [(16.0, 16.0, 16.0, 0.0, 0.0, 15.0)]
    while len(centroids) < k:
        best_pt = keys[0]
        best_d = -1.0
        for pt in keys:
            dmin = min(dist6(pt, c) for c in centroids)
            if dmin > best_d:
                best_d = dmin
                best_pt = pt
        centroids.append(tuple(float(v) for v in best_pt))

    # 8 iterations of weighted 6D k-means
    for _ in range(8):
        sums = [[0.0] * 7 for _ in range(k)]  # 6 dims + weight
        for pt, cnt in hist6.items():
            bi = 0
            bd = 1e30
            for ci, c in enumerate(centroids):
                d = dist6(pt, c)
                if d < bd:
                    bd = d
                    bi = ci
            s = sums[bi]
            for dim in range(6):
                s[dim] += pt[dim] * cnt
            s[6] += cnt
        for ci in range(k):
            w_tot = sums[ci][6]
            if w_tot > 0:
                centroids[ci] = tuple(sums[ci][dim] / w_tot for dim in range(6))

    # Finalize 15 (r5, g5, b5, nx127, ny127, nz127) buckets and default unlit albedo palette
    buckets = []
    palette = [(-1, -1, -1)]
    for c in centroids:
        r5 = max(0, min(31, int(round(c[0]))))
        g5 = max(0, min(31, int(round(c[1]))))
        b5 = max(0, min(31, int(round(c[2]))))
        nx, ny, nz = c[3], c[4], c[5]
        nlen = math.sqrt(nx * nx + ny * ny + nz * nz)
        if nlen > 1e-4:
            nx, ny, nz = nx / nlen, ny / nlen, nz / nlen
        else:
            nx, ny, nz = 0.0, 0.0, 1.0
        nx_i = max(-127, min(127, int(round(nx * 127.0))))
        ny_i = max(-127, min(127, int(round(ny * 127.0))))
        nz_i = max(-127, min(127, int(round(nz * 127.0))))
        buckets.append((r5, g5, b5, nx_i, ny_i, nz_i))
        palette.append((r5, g5, b5))
    while len(palette) < 16:
        palette.append((0, 0, 0))

    # Register material's dedicated hardware sprite palette (and optional consecutive slot block)
    if name not in palette_registry:
        levels = levels_of(asset_def)
        pal_idx = palette_registry['_numbers'].take(name, levels, palette_slots)
        for slot_i in range(palette_slots):
            palette_registry[f"{name}_s{slot_i}" if slot_i else name] = {
                'index': pal_idx + slot_i, 'colors': palette, 'levels': levels}
    else:
        pal_idx = palette_registry[name]['index']

    # Map every pixel to its closest 6D bucket (indices 1..k)
    key_to_bucket = {}
    for pt in hist6.keys():
        bi = 0
        bd = 1e30
        for ci, c in enumerate(centroids):
            d = dist6(pt, c)
            if d < bd:
                bd = d
                bi = ci
        key_to_bucket[pt] = bi + 1

    tiles_x = frame_width // 16
    tiles_y = frame_height // 16
    tiles_per_frame = tiles_x * tiles_y
    start_next_tile = tile_pool.next_tile
    base_tile = start_next_tile
    tilemap = []
    # Tilesets referenced by TMX maps must preserve sequential row-major C-ROM layout.
    allow_dedup = (not is_tileset) and asset_def.get('dedup', True)

    for dpx, npx in zip(diff_frame_px, norm_frame_px):
        indexed = [0] * (frame_width * frame_height)
        for i, ((r, g, b, a), (nr, ng, nb, _)) in enumerate(zip(dpx, npx)):
            if a < 128:
                continue
            nx = (nr - 128.0) / 127.0
            ny = (ng - 128.0) / 127.0
            nz = (nb - 128.0) / 127.0
            nlen = math.sqrt(nx * nx + ny * ny + nz * nz)
            if nlen > 1e-4:
                nx, ny, nz = nx / nlen, ny / nlen, nz / nlen
            else:
                nx, ny, nz = 0.0, 0.0, 1.0
            key = (r >> 3, g >> 3, b >> 3, int(round(nx * 15)), int(round(ny * 15)), int(round(nz * 15)))
            indexed[i] = key_to_bucket[key]

        for ty in range(tiles_y):
            for tx in range(tiles_x):
                tile = [
                    [indexed[(ty * 16 + py) * frame_width + (tx * 16 + px)] for px in range(16)]
                    for py in range(16)
                ]
                tile_idx, h_flip, v_flip = tile_pool.add_tile(tile, dedup=allow_dedup)
                tilemap.append(pack_scb1_entry(tile_idx, h_flip, v_flip, 0))

    unique_tiles_added = tile_pool.next_tile - start_next_tile
    asset_info = {
        'name': name,
        'base_tile': base_tile,
        'width_pixels': frame_width,
        'height_pixels': frame_height,
        'width_tiles': tiles_x,
        'height_tiles': tiles_y,
        'tiles_per_frame': tiles_per_frame,
        'frame_count': frame_count,
        'animations': anim_defs,
        'palette_name': name,
        'palette_idx': pal_idx,
        'tilemap': tilemap,
        'boxes': box_list,
        'frame_boxes': frame_box_list,
        'box_kinds': box_kinds,
        'normal_lit': {
            'palette_name': name,
            'palette_slots': palette_slots,
            'specular': specular,
            'buckets': buckets,
        },
    }
    return palette, asset_info, unique_tiles_added


def process_visual_asset(asset_def, yaml_dir, tile_pool, palette_registry, is_tileset=False):
    """
    Process a visual asset definition into the global TilePool.
    Returns: (palette, asset_info, unique_tiles_added)

    palette_registry: dict of {name: {'index': int, 'colors': [(r,g,b)...]}}
    """
    name = asset_def.get('name')
    if not name:
        raise ProgearAssetsError("Visual asset missing 'name' field")

    mode = asset_def.get('mode', 'standard')
    if mode != 'standard' and asset_def.get('trim'):
        raise ProgearAssetsError(f"Visual asset '{name}': 'trim' does not work with mode {mode}")
    if mode == 'highcolor':
        return process_highcolor_visual_asset(asset_def, yaml_dir, tile_pool, palette_registry)
    if mode == 'lit':
        return process_lit_picture(asset_def, yaml_dir, tile_pool, palette_registry)
    if mode == 'normal_lit':
        return process_normal_lit_visual_asset(
            asset_def, yaml_dir, tile_pool, palette_registry, is_tileset=is_tileset
        )

    source = asset_def.get('source')
    if not source:
        raise ProgearAssetsError(f"Visual asset '{name}' missing 'source' field")

    palette_ref = asset_def.get('palette')

    # Load image
    img, source_path = load_and_validate_image(source, yaml_dir)
    img_width, img_height = img.size

    # Determine if this is animated
    frame_size = asset_def.get('frame_size')
    if frame_size:
        if len(frame_size) != 2:
            raise ProgearAssetsError(f"Visual asset '{name}': frame_size must be [width, height]")
        frame_width, frame_height = frame_size
        if frame_width % 16 != 0 or frame_height % 16 != 0:
            raise ProgearAssetsError(
                f"Visual asset '{name}': frame_size must be multiples of 16 (got {frame_width}x{frame_height})"
            )
    else:
        frame_width = img_width
        frame_height = img_height
        if frame_width % 16 != 0:
            raise ProgearAssetsError(
                f"Visual asset '{name}': Image width {frame_width} must be multiple of 16"
            )
        if frame_height % 16 != 0:
            raise ProgearAssetsError(
                f"Visual asset '{name}': Image height {frame_height} must be multiple of 16"
            )

    # Extract frames
    frames, frame_count = extract_frames(img, frame_width, frame_height, source_path)

    # Hardware auto-animation option (4 or 8 frames)
    auto_anim = asset_def.get('auto_anim', 0)
    if auto_anim not in (0, 4, 8):
        raise ProgearAssetsError(
            f"Visual asset '{name}': auto_anim must be 4 or 8 (got {auto_anim})"
        )
    if auto_anim and frame_count != auto_anim:
        raise ProgearAssetsError(
            f"Visual asset '{name}': auto_anim={auto_anim} requires exactly {auto_anim} frames (got {frame_count})"
        )

    # Process animations (supports contiguous ranges, arbitrary lists, ping_pong, durations)
    anim_defs = parse_visual_animations(name, asset_def, frame_count)

    # Collision boxes (optional)
    box_list, frame_box_list, box_kinds = build_boxes(
        name, asset_def.get('boxes'), frames, frame_count, frame_width, frame_height)

    # Determine palette to use
    palette_name = None

    if palette_ref is None:
        palette = build_palette_from_frames(frames, max_colors=16, asset_name=name)
        palette_name = name
        if palette_name not in palette_registry:
            add_palette(palette_registry, name, palette, levels=levels_of(asset_def))
        palette_idx = palette_registry[palette_name]['index']

    elif isinstance(palette_ref, str):
        if palette_ref not in palette_registry:
            raise ProgearAssetsError(
                f"Visual asset '{name}' references unknown palette '{palette_ref}'"
            )
        palette_name = palette_ref
        palette = palette_registry[palette_ref]['colors']
        palette_idx = palette_registry[palette_ref]['index']

    elif isinstance(palette_ref, int):
        palette = build_palette_from_frames(frames, max_colors=16, asset_name=name)
        palette_name = name
        if palette_name not in palette_registry:
            palette_registry[palette_name] = {
                'index': palette_ref,
                'colors': palette,
                'levels': levels_of(asset_def),
            }
        palette_idx = palette_ref

    else:
        raise ProgearAssetsError(
            f"Visual asset '{name}': palette must be string (palette name) or int (index)"
        )

    tiles_x = frame_width // 16
    tiles_y = frame_height // 16
    tiles_per_frame = tiles_x * tiles_y

    # Tilesets referenced by TMX maps must preserve sequential row-major C-ROM layout.
    allow_dedup = (not is_tileset) and (not auto_anim) and asset_def.get('dedup', True)

    start_next_tile = tile_pool.next_tile
    if auto_anim:
        tile_pool.align(auto_anim)
    base_tile = tile_pool.next_tile

    tilemap = []
    auto_anim_code = 1 if auto_anim == 4 else (2 if auto_anim == 8 else 0)

    def extract_tile_2d(indexed, tx, ty, x=0, y=0):
        return [
            [indexed[(y + ty * 16 + py) * frame_width + (x + tx * 16 + px)] for px in range(16)]
            for py in range(16)
        ]

    shapes = None
    if asset_def.get('trim'):
        if auto_anim or is_tileset:
            raise ProgearAssetsError(
                f"Visual asset '{name}': 'trim' does not work with auto_anim and tilesets")
        shapes = trim_frames(name, frames)

    if shapes:
        # Column by column already, because the frames have different heights
        for frame, (x, y, columns, rows) in zip(frames, shapes):
            indexed = index_frame_with_palette(frame, palette)
            for tx in range(columns):
                for ty in range(rows):
                    tile = extract_tile_2d(indexed, tx, ty, x, y)
                    tile_idx, h_flip, v_flip = tile_pool.add_tile(tile, dedup=allow_dedup)
                    tilemap.append(pack_scb1_entry(tile_idx, h_flip, v_flip, 0))
        out_frame_count = frame_count
    elif auto_anim:
        # Hardware auto-animation: emit all frames for each tile position consecutively
        # at an auto_anim-aligned C-ROM index so LSPC cycles through them automatically.
        indexed_frames = [index_frame_with_palette(f, palette) for f in frames]
        for ty in range(tiles_y):
            for tx in range(tiles_x):
                tile_pool.align(auto_anim)
                slot_base = tile_pool.next_tile
                for f_idx in range(auto_anim):
                    tile_pool.add_tile(extract_tile_2d(indexed_frames[f_idx], tx, ty), dedup=False)
                tilemap.append(pack_scb1_entry(slot_base, 0, 0, auto_anim_code))
        out_frame_count = 1
    else:
        for frame in frames:
            indexed = index_frame_with_palette(frame, palette)
            # Row-major traversal ensures tilesets match Tiled's row-major GID order
            # and every visual asset gets exact pre-packed SCB1 entries per frame.
            for ty in range(tiles_y):
                for tx in range(tiles_x):
                    tile = extract_tile_2d(indexed, tx, ty)
                    tile_idx, h_flip, v_flip = tile_pool.add_tile(tile, dedup=allow_dedup)
                    tilemap.append(pack_scb1_entry(tile_idx, h_flip, v_flip, 0))
        out_frame_count = frame_count

    unique_tiles_added = tile_pool.next_tile - start_next_tile

    asset_info = {
        'name': name,
        'base_tile': base_tile,
        'width_pixels': frame_width,
        'height_pixels': frame_height,
        'width_tiles': tiles_x,
        'height_tiles': tiles_y,
        'tiles_per_frame': tiles_per_frame,
        'frame_count': out_frame_count,
        'animations': anim_defs,
        'palette_name': palette_name,
        'palette_idx': palette_idx,
        'tilemap': tilemap,
        'shapes': shapes,
        'boxes': box_list,
        'frame_boxes': frame_box_list,
        'box_kinds': box_kinds,
    }

    return palette, asset_info, unique_tiles_added


# ============================================================================
# Lighting Preset Processing
# ============================================================================

def apply_lighting_transform(colors, brightness=1.0, tint=(0, 0, 0), saturation=1.0):
    """
    Apply lighting transform to a palette (list of (r5, g5, b5) tuples).
    Returns transformed palette.

    brightness: 0.0-2.0 (1.0 = normal)
    tint: (r, g, b) shift values (-31 to +31)
    saturation: 0.0-1.0 (1.0 = normal, 0.0 = grayscale)
    """
    result = []
    for i, color in enumerate(colors):
        if i == 0:
            # Keep transparent marker unchanged
            result.append(color)
            continue

        r, g, b = color
        if r < 0:  # Sentinel value for transparent
            result.append(color)
            continue

        # Apply saturation (desaturate toward gray)
        if saturation < 1.0:
            # Luminance: R*0.299 + G*0.587 + B*0.114
            lum = int(r * 0.299 + g * 0.587 + b * 0.114)
            r = int(lum + (r - lum) * saturation)
            g = int(lum + (g - lum) * saturation)
            b = int(lum + (b - lum) * saturation)

        # Apply brightness
        r = int(r * brightness)
        g = int(g * brightness)
        b = int(b * brightness)

        # Apply tint
        r = r + tint[0]
        g = g + tint[1]
        b = b + tint[2]

        # Clamp to valid range
        r = max(0, min(31, r))
        g = max(0, min(31, g))
        b = max(0, min(31, b))

        result.append((r, g, b))

    return result


def interpolate_palettes(start_colors, end_colors, step, total_steps):
    """
    Interpolate between two palettes at a given step.
    step: 0 = start, total_steps = end
    """
    t = step / total_steps if total_steps > 0 else 1.0
    result = []

    for i, (start, end) in enumerate(zip(start_colors, end_colors)):
        if i == 0:
            # Keep transparent marker
            result.append(start)
            continue

        if start[0] < 0 or end[0] < 0:  # Sentinel values
            result.append(start)
            continue

        r = int(start[0] + (end[0] - start[0]) * t)
        g = int(start[1] + (end[1] - start[1]) * t)
        b = int(start[2] + (end[2] - start[2]) * t)

        result.append((r, g, b))

    return result


def process_lighting_presets(presets_config, palette_registry):
    """
    Process lighting presets and generate pre-baked palette variants.

    For each preset, generates fade_steps intermediate palettes between
    the original and the fully-applied preset.

    Returns: dict of {preset_name: {palette_name: [step0_colors, step1_colors, ...]}}
    """
    presets = {}

    for preset_name, preset_def in presets_config.items():
        brightness = preset_def.get('brightness', 1.0)
        tint = preset_def.get('tint', [0, 0, 0])
        saturation = preset_def.get('saturation', 1.0)
        fade_steps = preset_def.get('fade_steps', 1)

        if len(tint) != 3:
            raise ProgearAssetsError(
                f"Lighting preset '{preset_name}': tint must be [r, g, b]"
            )

        presets[preset_name] = {
            'brightness': brightness,
            'tint': tuple(tint),
            'saturation': saturation,
            'fade_steps': fade_steps,
            'palettes': {},  # {palette_name: [[step0], [step1], ...]}
        }

        # Generate pre-baked palettes for each registered palette
        for pal_name, pal_info in palette_registry.items():
            if pal_name.startswith('_'):  # Skip internal keys
                continue

            original_colors = pal_info['colors']

            # Apply full transform to get end state
            end_colors = apply_lighting_transform(
                original_colors,
                brightness=brightness,
                tint=tuple(tint),
                saturation=saturation
            )

            # Generate fade steps (step 0 = original, step N = full effect)
            # We include step 0 and all intermediate steps up to and including full effect
            steps = []
            for step in range(fade_steps + 1):
                if step == 0:
                    steps.append(original_colors)
                elif step == fade_steps:
                    steps.append(end_colors)
                else:
                    steps.append(interpolate_palettes(
                        original_colors, end_colors, step, fade_steps
                    ))

            presets[preset_name]['palettes'][pal_name] = steps

    return presets


# ============================================================================
# Audio Asset Processing
# ============================================================================

def process_sound_effect(sfx_def, yaml_dir, index, current_offset):
    """
    Process a sound effect definition.
    Returns: (adpcm_data, sfx_info)
    """
    name = sfx_def.get('name')
    if not name:
        raise ProgearAssetsError("Sound effect missing 'name' field")

    source = sfx_def.get('source')
    if not source:
        raise ProgearAssetsError(f"Sound effect '{name}' missing 'source' field")

    # ADPCM-A uses fixed 18500 Hz sample rate
    ADPCM_A_RATE = 18500

    samples, orig_rate, source_path = load_wav_file(source, yaml_dir, ADPCM_A_RATE)

    # Encode to ADPCM-A
    encoder = ADPCM_A()
    adpcm_nibbles = encoder.encode_s16(samples)
    adpcm_data = pack_adpcm(adpcm_nibbles)

    # Addresses are in 256-byte units (16-bit max = 16MB)
    start_addr = current_offset // 256
    stop_addr = (current_offset + len(adpcm_data) - 1) // 256

    if stop_addr > 0xFFFF:
        raise ProgearAssetsError(f"Sound effect '{name}' exceeds V-ROM address limit. "
                        f"Total audio data ({stop_addr * 256} bytes) exceeds 16MB.")

    sfx_info = {
        'name': name,
        'index': index,
        'start_addr_l': start_addr & 0xFF,
        'start_addr_h': (start_addr >> 8) & 0xFF,
        'stop_addr_l': stop_addr & 0xFF,
        'stop_addr_h': (stop_addr >> 8) & 0xFF,
        'size': len(adpcm_data),
        'orig_rate': orig_rate,
    }

    return adpcm_data, sfx_info


def process_music(music_def, yaml_dir, index, current_offset):
    """
    Process a music definition.
    Returns: (adpcm_data, music_info)
    """
    name = music_def.get('name')
    if not name:
        raise ProgearAssetsError("Music missing 'name' field")

    source = music_def.get('source')
    if not source:
        raise ProgearAssetsError(f"Music '{name}' missing 'source' field")

    # ADPCM-B supports variable rate, default to 22050 Hz
    target_rate = music_def.get('sample_rate', 22050)

    samples, _, source_path = load_wav_file(source, yaml_dir, target_rate)

    # Encode to ADPCM-B
    encoder = ADPCM_B()
    adpcm_nibbles = encoder.encode_s16(samples)
    adpcm_data = pack_adpcm(adpcm_nibbles)

    # Calculate Delta-N for playback rate
    delta_n = calculate_delta_n(target_rate)

    # Addresses are in 256-byte units (16-bit max = 16MB)
    start_addr = current_offset // 256
    stop_addr = (current_offset + len(adpcm_data) - 1) // 256

    if stop_addr > 0xFFFF:
        raise ProgearAssetsError(f"Music '{name}' exceeds V-ROM address limit. "
                        f"Total audio data ({stop_addr * 256} bytes) exceeds 16MB.")

    music_info = {
        'name': name,
        'index': index,
        'start_addr_l': start_addr & 0xFF,
        'start_addr_h': (start_addr >> 8) & 0xFF,
        'stop_addr_l': stop_addr & 0xFF,
        'stop_addr_h': (stop_addr >> 8) & 0xFF,
        'delta_n_l': delta_n & 0xFF,
        'delta_n_h': (delta_n >> 8) & 0xFF,
        'size': len(adpcm_data),
        'sample_rate': target_rate,
    }

    return adpcm_data, music_info


# ============================================================================
# Tilemap Asset Processing (TMX format from Tiled editor)
# ============================================================================

TMX_FLIP_H = 0x80000000
TMX_FLIP_V = 0x40000000
TMX_FLIP_D = 0x20000000
TMX_GID_MASK = 0x1FFFFFFF

NG_TILE_HFLIP = 0x8000
NG_TILE_VFLIP = 0x4000
NG_TILE_MASK = 0x0FFF
NG_TILE_EMPTY = 0x0FFF


def _parse_tileset_collision(tileset_elem, base_dir):
    """Extract tile_id -> collision flags from inline or external .tsx tileset."""
    collision_map = {}
    ts_root = tileset_elem
    tsx_source = tileset_elem.get('source')
    if tsx_source:
        tsx_path = tsx_source if os.path.isabs(tsx_source) else os.path.join(base_dir, tsx_source)
        if os.path.exists(tsx_path):
            try:
                ts_root = ET.parse(tsx_path).getroot()
            except ET.ParseError as e:
                raise ProgearAssetsError(f"Failed to parse TSX file {tsx_path}: {e}")

    for tile in ts_root.findall('tile'):
        tile_id = int(tile.get('id', 0))
        props = tile.find('properties')
        if props is not None:
            flags = 0
            for prop in props.findall('property'):
                prop_name = prop.get('name', '').lower()
                prop_value = prop.get('value', 'false').lower()
                if prop_value in ('true', '1', 'yes'):
                    if prop_name == 'solid':
                        flags |= 0x01
                    elif prop_name == 'platform':
                        flags |= 0x02
                    elif prop_name == 'slope_l':
                        flags |= 0x04
                    elif prop_name == 'slope_r':
                        flags |= 0x08
                    elif prop_name == 'hazard':
                        flags |= 0x10
                    elif prop_name == 'trigger':
                        flags |= 0x20
                    elif prop_name == 'ladder':
                        flags |= 0x40
            if flags:
                collision_map[tile_id] = flags
    return collision_map


def parse_tmx_file(tmx_path, layer_name=None):
    """
    Parse a TMX file from Tiled editor.
    Returns: (width, height, tile_entries_u16, collision_data, tileset_firstgid)

    Properly decodes Tiled's top 3 flip bits (0x80000000 H, 0x40000000 V,
    0x20000000 diagonal) before subtracting firstgid, and emits 16-bit
    tile entries (NG_TILE_MASK=0x0FFF, NG_TILE_HFLIP=0x8000, NG_TILE_VFLIP=0x4000,
    NG_TILE_EMPTY=0x0FFF for empty cells).
    """
    try:
        tree = ET.parse(tmx_path)
        root = tree.getroot()
    except ET.ParseError as e:
        raise ProgearAssetsError(f"Failed to parse TMX file {tmx_path}: {e}")

    map_width = int(root.get('width', 0))
    map_height = int(root.get('height', 0))
    tile_width = int(root.get('tilewidth', 16))
    tile_height = int(root.get('tileheight', 16))

    if tile_width != 16 or tile_height != 16:
        raise ProgearAssetsError(
            f"TMX file {tmx_path}: tile size must be 16x16 (got {tile_width}x{tile_height})"
        )

    tileset_firstgid = 1
    tileset_elem = root.find('tileset')
    if tileset_elem is not None:
        tileset_firstgid = int(tileset_elem.get('firstgid', 1))

    layer = None
    for elem in root.findall('layer'):
        if layer_name is None or elem.get('name') == layer_name:
            layer = elem
            break

    if layer is None:
        if layer_name:
            raise ProgearAssetsError(f"TMX file {tmx_path}: layer '{layer_name}' not found")
        else:
            raise ProgearAssetsError(f"TMX file {tmx_path}: no tile layers found")

    layer_width = int(layer.get('width', map_width))
    layer_height = int(layer.get('height', map_height))

    data_elem = layer.find('data')
    if data_elem is None:
        raise ProgearAssetsError(f"TMX file {tmx_path}: layer has no data element")

    encoding = data_elem.get('encoding', 'csv')
    if encoding != 'csv':
        raise ProgearAssetsError(
            f"TMX file {tmx_path}: only CSV encoding supported (got '{encoding}')"
        )

    csv_text = data_elem.text.strip()
    tile_entries = []
    local_ids = []
    warned_diag = False
    for val in csv_text.replace('\n', ',').split(','):
        val = val.strip()
        if not val:
            continue
        gid = int(val)
        flip_h = bool(gid & TMX_FLIP_H)
        flip_v = bool(gid & TMX_FLIP_V)
        flip_d = bool(gid & TMX_FLIP_D)
        raw_gid = gid & TMX_GID_MASK

        if flip_d and not warned_diag:
            print(
                f"Warning: TMX file {tmx_path} uses diagonal (90-deg rotate) flip which "
                f"NeoGeo sprite hardware does not support natively; ignoring diagonal bit.",
                file=sys.stderr,
            )
            warned_diag = True

        if raw_gid == 0:
            tile_entries.append(NG_TILE_EMPTY)
            local_ids.append(None)
        else:
            local_id = raw_gid - tileset_firstgid
            if local_id < 0 or local_id >= NG_TILE_EMPTY:
                raise ProgearAssetsError(
                    f"TMX file {tmx_path}: tile ID {local_id} out of 12-bit range (0-4094)"
                )
            entry = local_id
            if flip_h:
                entry |= NG_TILE_HFLIP
            if flip_v:
                entry |= NG_TILE_VFLIP
            tile_entries.append(entry)
            local_ids.append(local_id)

    if len(tile_entries) != layer_width * layer_height:
        raise ProgearAssetsError(
            f"TMX file {tmx_path}: expected {layer_width * layer_height} tiles, got {len(tile_entries)}"
        )

    # Extract collision properties from inline or external TSX tilesets
    tmx_dir = os.path.dirname(os.path.abspath(tmx_path))
    collision_map = {}
    for tileset in root.findall('tileset'):
        collision_map.update(_parse_tileset_collision(tileset, tmx_dir))

    collision_data = None
    if collision_map:
        collision_bytes = [
            0 if lid is None else collision_map.get(lid, 0) for lid in local_ids
        ]
        collision_data = bytes(collision_bytes)

    return layer_width, layer_height, tile_entries, collision_data, tileset_firstgid


def _resolve_palette_ref(ref, palette_registry, context_name):
    """Resolve a palette reference (palette name string or integer index)."""
    if isinstance(ref, str):
        if ref not in palette_registry:
            raise ProgearAssetsError(
                f"{context_name}: references unknown palette '{ref}'"
            )
        return palette_registry[ref]['index']
    if isinstance(ref, int):
        return ref
    raise ProgearAssetsError(
        f"{context_name}: palette must be string name or integer index (got {ref!r})"
    )


def process_tilemap_asset(tilemap_def, yaml_dir, visual_assets_info, palette_registry):
    """
    Process a tilemap asset definition.
    Returns: tilemap_info dict
    """
    name = tilemap_def.get('name')
    if not name:
        raise ProgearAssetsError("Tilemap missing 'name' field")

    source = tilemap_def.get('source')
    if not source:
        raise ProgearAssetsError(f"Tilemap '{name}' missing 'source' field")

    if not os.path.isabs(source):
        source = os.path.join(yaml_dir, source)

    if not os.path.exists(source):
        raise ProgearAssetsError(f"Tilemap '{name}' source not found: {source}")

    layer_name = tilemap_def.get('layer')
    width, height, tile_entries, collision_data, firstgid = parse_tmx_file(source, layer_name)

    tileset_ref = tilemap_def.get('tileset')
    base_tile = 0
    tileset_asset = None
    if tileset_ref:
        for asset in visual_assets_info:
            if asset['name'] == tileset_ref:
                base_tile = asset['base_tile']
                tileset_asset = asset
                break
        else:
            raise ProgearAssetsError(
                f"Tilemap '{name}' references unknown tileset '{tileset_ref}'"
            )

    # Resolve default_palette (name or int; defaults to tileset's assigned palette)
    if 'default_palette' in tilemap_def:
        default_palette = _resolve_palette_ref(
            tilemap_def['default_palette'], palette_registry, f"Tilemap '{name}'"
        )
    elif tileset_asset is not None:
        default_palette = tileset_asset['palette_idx']
    else:
        default_palette = 16

    tileset_palettes = tilemap_def.get('tileset_palettes', [])
    max_tile_id = 0
    for e in tile_entries:
        tid = e & NG_TILE_MASK
        if tid != NG_TILE_EMPTY and tid > max_tile_id:
            max_tile_id = tid
    for pal_range in tileset_palettes:
        tiles_range = pal_range.get('tiles', [0, 0])
        if len(tiles_range) == 2 and tiles_range[1] > max_tile_id:
            max_tile_id = tiles_range[1]

    pal_table_len = max(
        tileset_asset['tiles_per_frame'] if tileset_asset else 1,
        max_tile_id + 1,
    )
    tile_to_palette = [default_palette] * pal_table_len
    for pal_range in tileset_palettes:
        tiles_range = pal_range.get('tiles', [0, 0])
        pal_val = _resolve_palette_ref(
            pal_range.get('palette', default_palette), palette_registry, f"Tilemap '{name}'"
        )
        if len(tiles_range) == 2:
            start, end = tiles_range
            for i in range(max(0, start), min(end + 1, pal_table_len)):
                tile_to_palette[i] = pal_val

    # Process collision overrides from YAML
    collision_config = tilemap_def.get('collision')
    if collision_config:
        collision_map = {}
        for coll_type, tile_indices in collision_config.items():
            flag = 0
            if coll_type == 'solid':
                flag = 0x01
            elif coll_type == 'platform':
                flag = 0x02
            elif coll_type == 'slope_l':
                flag = 0x04
            elif coll_type == 'slope_r':
                flag = 0x08
            elif coll_type == 'hazard':
                flag = 0x10
            elif coll_type == 'trigger':
                flag = 0x20
            elif coll_type == 'ladder':
                flag = 0x40

            if flag and tile_indices:
                for idx in tile_indices:
                    collision_map[idx] = collision_map.get(idx, 0) | flag

        if collision_map:
            collision_bytes = []
            for entry in tile_entries:
                tid = entry & NG_TILE_MASK
                collision_bytes.append(0 if tid == NG_TILE_EMPTY else collision_map.get(tid, 0))
            collision_data = bytes(collision_bytes)

    tilemap_info = {
        'name': name,
        'width_tiles': width,
        'height_tiles': height,
        'base_tile': base_tile,
        'tile_data': tile_entries,
        'collision_data': collision_data,
        'tile_to_palette': bytes(tile_to_palette),
        'tile_to_palette_count': pal_table_len,
        'default_palette': default_palette,
    }

    return tilemap_info


SOFT_DIP_KINDS = {'time': (0, 2), 'count': (2, 1), 'times': (3, 1), 'choices': (4, 10)}


# The system font and its signs come before the tiles of the engine and the game
FIX_TILE_START = 0x400
FIX_TILE_END = 0x1000


def gauge_tiles(rows):
    """
    Make the tiles that a gauge needs from 8 columns of 24 rows: a piece that is
    full, one that was just lost, and an empty one.

    Returns 45 tiles for all ways to divide a tile between the three from left to
    right, and 45 for right to left. NGGauge finds a tile by t * (t + 1) / 2 + f,
    where the first f columns are full and those up to t are full or lost.
    """
    tiles = []
    for lost in range(9):
        for full in range(lost + 1):
            tiles.append([[rows[y + (0 if x < full else 8 if x < lost else 16)][x]
                           for x in range(8)] for y in range(8)])
    return tiles + [[row[::-1] for row in tile] for tile in tiles]


def process_fix_tiles(tiles_def, yaml_dir, first_tile, palette_registry):
    """
    Process an entry of the fix_tiles: section.
    Returns: (info for the header, bytes for the S-ROM)
    """
    name = tiles_def.get('name')
    if not name or 'source' not in tiles_def:
        raise ProgearAssetsError("An entry of fix_tiles needs a 'name' and a 'source'")
    img, _ = load_and_validate_image(tiles_def['source'], yaml_dir)
    width, height = img.size
    if width % 8 or height % 8:
        raise ProgearAssetsError(f"Fix tiles '{name}': {width}x{height} is not a multiple of 8")
    if tiles_def.get('gauge') and (width, height) != (8, 24):
        raise ProgearAssetsError(f"Fix tiles '{name}': the picture of a gauge has to be 8x24: "
                                 "full, lost and empty from top to bottom")

    palette_index = 0
    if tiles_def.get('indexed'):
        # As the picture has them, for palettes that are set by the game
        if img.mode != 'P' or max(get_rgba_pixels(img)) > 15:
            raise ProgearAssetsError(f"Fix tiles '{name}': 'indexed' needs a picture with a "
                                     "palette of 16 colors")
        pixels = get_rgba_pixels(img)
    else:
        img = convert_to_rgba(img)
        palette_name = tiles_def.get('palette')
        if palette_name is None:
            palette_name = name
            index = palette_registry['_next_fix_index']
            if index > 15:
                raise ProgearAssetsError(f"Fix tiles '{name}': there are 16 palettes for the fix "
                                         "layer. Share some with 'palette'")
            palette_registry['_next_fix_index'] = index + 1
            palette_registry[name] = {
                'index': index,
                'colors': build_palette_from_frames([img], asset_name=name),
            }
        elif palette_name not in palette_registry:
            raise ProgearAssetsError(f"Fix tiles '{name}': unknown palette '{palette_name}'")
        palette = palette_registry[palette_name]
        palette_index = palette['index']
        if palette_index > 15:
            raise ProgearAssetsError(f"Fix tiles '{name}': palette '{palette_name}' belongs in "
                                     "fix_palettes")
        pixels = index_frame_with_palette(img, palette['colors'])

    rows = [pixels[y * width:(y + 1) * width] for y in range(height)]
    if tiles_def.get('gauge'):
        tiles = gauge_tiles(rows)
    else:
        tiles = [[row[x:x + 8] for row in rows[y:y + 8]]
                 for y in range(0, height, 8) for x in range(0, width, 8)]
    if first_tile + len(tiles) > FIX_TILE_END:
        raise ProgearAssetsError(f"Fix tiles '{name}': more than "
                                 f"{FIX_TILE_END - FIX_TILE_START} tiles in total")

    info = {
        'name': name,
        'kind': 'gauge' if tiles_def.get('gauge') else 'font' if tiles_def.get('font') else 'image',
        'tile': first_tile,
        'count': len(tiles),
        'width': width // 8,
        'height': height // 8,
        'palette': palette_index,
    }
    return info, b''.join(pixels_to_srom_tile(tile) for tile in tiles)


def _soft_dip_text(text, length, what):
    """A string for the system ROM's menu: upper case, filled up with spaces."""
    text = str(text).upper()
    if not text or len(text) > length or any(not ' ' <= c <= '~' for c in text):
        raise ProgearAssetsError(f"{what} '{text}' must have 1 to {length} ASCII characters")
    return text.ljust(length).encode('ascii')


def _to_bcd(value):
    return value // 10 << 4 | value % 10


P_BANK_SIZE = 1024 * 1024
P_BANK_COUNT = 8


def assign_map_banks(maps, banks):
    """Give each tile map a P-ROM bank.

    maps: [(name, bytes, bank asked for or None)]; banks: those that may be filled.
    Returns {name: bank}. Maps that are not in it stay in the fixed megabyte.
    """
    for bank in list(banks) + [bank for _, _, bank in maps if bank is not None]:
        if not isinstance(bank, int) or not 0 <= bank < P_BANK_COUNT:
            raise ProgearAssetsError(f"P-ROM bank {bank} does not exist, use 0 to "
                                     f"{P_BANK_COUNT - 1}")
    placed = {name: bank for name, _, bank in maps if bank is not None}
    free = {bank: P_BANK_SIZE for bank in list(banks) + list(placed.values())}
    for name, size, bank in maps:
        if bank is not None:
            free[bank] -= size
            if free[bank] < 0:
                raise ProgearAssetsError(f"the maps in P-ROM bank {bank} exceed 1 MB")
    if banks:
        # Largest first leaves the smallest gaps
        for name, size, bank in sorted(maps, key=lambda m: -m[1]):
            if bank is not None:
                continue
            for candidate in banks:
                if size <= free[candidate]:
                    placed[name] = candidate
                    free[candidate] -= size
                    break
            else:
                raise ProgearAssetsError(f"no room for the map of '{name}' ({size} bytes) in "
                                         f"P-ROM banks {', '.join(map(str, banks))}")
    return placed


def build_game_info(game):
    """Build the settings block of the cartridge header from the `game:` section.

    Returns (block, [(constant name, dip number), ...]). The block is the title,
    two times, two counts, ten choices, and the texts in that order.
    """
    unknown = set(game) - {'title', 'soft_dips', 'map_banks'}
    if unknown:
        raise ProgearAssetsError(f"unknown key(s) in 'game': {', '.join(sorted(unknown))}")

    slots = [None] * 14
    constants = []
    for dip in game.get('soft_dips', []):
        name = str(dip.get('name', ''))
        what = f"soft DIP '{name}'"
        kinds = [k for k in SOFT_DIP_KINDS if k in dip]
        if len(kinds) != 1:
            raise ProgearAssetsError(f"{what} needs one of: {', '.join(SOFT_DIP_KINDS)}")
        kind = kinds[0]
        texts = [_soft_dip_text(name, 12, 'soft DIP name')]
        value = dip[kind]

        if kind == 'time':
            # Unquoted, YAML reads 1:30 as a base 60 number
            if isinstance(value, int):
                minutes, seconds = divmod(value, 60)
            else:
                match = re.fullmatch(r'(\d+):(\d\d)', str(value))
                if not match:
                    raise ProgearAssetsError(f"{what}: time must look like \"1:30\"")
                minutes, seconds = int(match.group(1)), int(match.group(2))
            if minutes > 29 or seconds > 59:
                raise ProgearAssetsError(f"{what}: time must be below 30:00")
            default = bytes([_to_bcd(minutes), _to_bcd(seconds)])
        elif kind == 'choices':
            if not isinstance(value, list) or not 2 <= len(value) <= 15:
                raise ProgearAssetsError(f"{what}: needs 2 to 15 choices")
            default = dip.get('default', 0)
            if default in value and not (isinstance(default, int) and default < len(value)):
                default = value.index(default)
            if not isinstance(default, int) or not 0 <= default < len(value):
                raise ProgearAssetsError(f"{what}: default must be 0 to {len(value) - 1}")
            default = bytes([default << 4 | len(value)])
            texts += [_soft_dip_text(choice, 12, f'{what}: choice') for choice in value]
        else:
            low, high = (1, 99) if kind == 'count' else (0, 100)
            if not isinstance(value, int) or not low <= value <= high:
                raise ProgearAssetsError(f"{what}: {kind} must be {low} to {high}")
            default = bytes([value])

        first, count = SOFT_DIP_KINDS[kind]
        for number in range(first, first + count):
            if slots[number] is None:
                break
        else:
            raise ProgearAssetsError(f"{what}: only {count} of kind '{kind}' possible")
        slots[number] = (default, b''.join(texts))
        constants.append((re.sub(r'\W+', '_', name).upper(), number))

    unused = [b'\xff\xff'] * 2 + [b'\xff'] * 2 + [b'\x00'] * 10
    title = _soft_dip_text(game.get('title', 'PROGEAR GAME'), 16, 'game title')
    block = title + b''.join(slot[0] if slot else empty for slot, empty in zip(slots, unused))
    block += b''.join(slot[1] for slot in slots if slot)
    return block, constants


def generate_z80_sample_tables(sfx_info_list, music_info_list):
    """
    Generate binary sample tables for Z80 driver (patched at 0x1800 in M1 ROM).

    SFX table format (256 entries, 4 bytes each = 1024 bytes):
        start_addr_l, start_addr_h, stop_addr_l, stop_addr_h

    Music table format (128 entries, 6 bytes each = 768 bytes):
        start_addr_l, start_addr_h, stop_addr_l, stop_addr_h, delta_n_l, delta_n_h
    """
    # SFX table: 256 entries * 4 bytes = 1024 bytes (0x1800..0x1BFF)
    sfx_table = bytearray(256 * 4)
    for sfx in sfx_info_list:
        idx = sfx['index']
        if idx < 256:
            offset = idx * 4
            sfx_table[offset] = sfx['start_addr_l']
            sfx_table[offset + 1] = sfx['start_addr_h']
            sfx_table[offset + 2] = sfx['stop_addr_l']
            sfx_table[offset + 3] = sfx['stop_addr_h']

    # Music table: 128 entries * 6 bytes = 768 bytes (0x1C00..0x1EFF)
    music_table = bytearray(128 * 6)
    for music in music_info_list:
        idx = music['index']
        if idx < 128:
            offset = idx * 6
            music_table[offset] = music['start_addr_l']
            music_table[offset + 1] = music['start_addr_h']
            music_table[offset + 2] = music['stop_addr_l']
            music_table[offset + 3] = music['stop_addr_h']
            music_table[offset + 4] = music['delta_n_l']
            music_table[offset + 5] = music['delta_n_h']

    return bytes(sfx_table + music_table)


def generate_assets_files(assets_info, palette_registry, sfx_info, music_info, tilemap_info,
                          lighting_presets, header_path, source_path, songs=None, game=None,
                          fix_tiles=(), level_names=()):
    """Generate split C header (extern declarations) and C source (compiled-once data)."""
    asset_names = {asset['name'] for asset in assets_info}
    sfx_names = {sfx['name'] for sfx in sfx_info}
    has_sdk_ui_panel = 'progearsdk_ui_panel' in asset_names
    has_sdk_ui_cursor = 'progearsdk_ui_cursor' in asset_names
    has_sdk_ui_click = 'progearsdk_ui_click' in sfx_names
    has_sdk_ui_select = 'progearsdk_ui_select' in sfx_names
    has_sdk_ui_wrappers = has_sdk_ui_panel and has_sdk_ui_cursor

    header_name = Path(header_path).name

    palette_items = [
        (name, info) for name, info in palette_registry.items()
        if not name.startswith('_')
    ]
    palette_items.sort(key=lambda x: x[1]['index'])

    h_lines = [
        "// progear_assets.h - Generated by progear_assets.py",
        "// DO NOT EDIT - This file is auto-generated from assets.yaml",
        "",
        "#ifndef _PROGEAR_ASSETS_H_",
        "#define _PROGEAR_ASSETS_H_",
        "",
        "#include <visual.h>",
        "#include <ng_palette.h>",
        "#include <ng_audio.h>",
        "#include <tilemap.h>",
        "#include <level.h>",
    ]
    if has_sdk_ui_wrappers:
        h_lines.append("#include <ui.h>")
    if lighting_presets:
        h_lines.append("#include <lighting.h>")
    has_normal_lit = any(a.get('normal_lit') for a in assets_info)
    if has_normal_lit:
        h_lines.append("#include <dynlight.h>")
    h_lines.append("")

    c_lines = [
        "// progear_assets.c - Generated by progear_assets.py",
        "// DO NOT EDIT - This file is auto-generated from assets.yaml",
        "",
        f'#include "{header_name}"',
        "",
    ]

    # === ROM banks of the maps ===
    map_sizes = [(a['name'], 4 * len(a['tilemap']), a.get('bank')) for a in assets_info]
    map_sizes += [('tilemap ' + tm['name'], 2 * len(tm['tile_data']) + len(tm['collision_data'] or ()),
                   tm.get('bank')) for tm in tilemap_info]
    map_banks = assign_map_banks(map_sizes, (game or {}).get('map_banks', []))

    def in_level(number):
        """The palettes of a level, or with None those of the whole game"""
        return [(name, info) for name, info in palette_items
                if (info.get('levels') is None if number is None
                    else number in (info.get('levels') or ()))]

    reserved = palette_registry.get('_reserved', [])
    unfilled = [(asset.get('levels'), asset['lit_picture']['palette'],
                 asset['lit_picture']['zones'] * len(asset['lit_picture']['bands']))
                for asset in assets_info if asset.get('lit_picture')]
    unfilled += [(r['levels'], r['index'], r['count']) for r in reserved]

    def unfilled_palettes(level=None):
        """Numbers without colors, in all levels or one: lit.c or the game has them"""
        return {number for levels, first, count in unfilled
                if level is None or levels is None or level in levels
                for number in range(first, first + count)}

    def level_list(levels):
        """What a debug build compares with the level that is loaded"""
        if levels is None:
            return "0"
        return "(const u8[]){" + ", ".join(str(n) for n in sorted(levels)) + ", NG_LEVEL_END}"

    def in_bank(name):
        return f" NG_BANKED_DATA({map_banks[name]})" if name in map_banks else ""

    if map_banks:
        c_lines.insert(4, "#include <ng_bank.h>")

    # === Cartridge header settings ===
    if game and ('title' in game or 'soft_dips' in game):
        block, soft_dips = build_game_info(game)
        c_lines.append("// === Title and soft DIPs, see crt0.s ===")
        c_lines.append(f"const u8 ng_soft_dips[{len(block)}] = {{")
        for i in range(0, len(block), 16):
            c_lines.append("    " + " ".join(f"0x{b:02X}," for b in block[i:i + 16]))
        c_lines.append("};")
        c_lines.append("")
        if soft_dips:
            h_lines.append("// === Soft DIPs, for NGSoftDipGet() ===")
            for dip_name, number in soft_dips:
                h_lines.append(f"#define NG_SOFT_DIP_{dip_name} {number}")
            h_lines.append("")

    # === Fix layer tiles ===
    if fix_tiles:
        h_lines.insert(h_lines.index("#include <tilemap.h>"), "#include <ng_fix.h>")
        h_lines.append("// === Fix Layer Tiles ===")
        c_lines.append("// === Fix Layer Tiles ===")
        for info in fix_tiles:
            # NGTextSetFont() takes the tile of character 0, and the picture starts at 32
            tile = info['tile'] - (0x20 if info['kind'] == 'font' else 0)
            h_lines.append(f"#define NGFIX_{info['name'].upper()} 0x{tile:X}")
            if info['kind'] == 'image':
                h_lines.append(f"extern const NGFixImage NGFixImage_{info['name']};")
                c_lines.append(f"const NGFixImage NGFixImage_{info['name']} = "
                               f"{{0x{tile:X}, {info['width']}, {info['height']}, "
                               f"{info['palette']}}};")
        h_lines.append("")
        c_lines.append("")

    # === Levels ===
    if level_names:
        h_lines.append("// === Levels, for NGLevelLoad() ===")
        for number, level in enumerate(level_names):
            h_lines.append(f"#define NGLEVEL_{level.upper()} {number} "
                           f"// {len(in_level(number)) + len(unfilled_palettes(number))} palettes")
        h_lines.append(f"#define NGLEVEL_COUNT {len(level_names)}")
        h_lines.append("")

    for pal in reserved:
        h_lines.append(f"#define NGPAL_{pal['name'].upper()} {pal['index']} "
                       f"// The first of {pal['count']}, for the game")
    if reserved:
        h_lines.append("")

    # === Palette Index Constants & Externs ===
    if palette_items:
        h_lines.append("// === Palette Index Constants ===")
        for pal_name, pal_info in palette_items:
            h_lines.append(f"#define NGPAL_{pal_name.upper()} {pal_info['index']}")
        h_lines.append("")

        h_lines.append("// === Palette Data ===")
        c_lines.append("// === Palette Data ===")
        for pal_name, pal_info in palette_items:
            h_lines.append(f"extern const u16 NGPal_{pal_name}[16];")

            colors = pal_info['colors']
            c_lines.append(f"const u16 NGPal_{pal_name}[16] = {{")
            pal_line = "    "
            for i in range(16):
                if i < len(colors):
                    r, g, b = colors[i]
                    if r < 0:
                        color = 0x8000
                    else:
                        color = rgb5_to_neogeo_color(r, g, b)
                    if i == 0:
                        color = 0x8000
                else:
                    color = 0x0000
                pal_line += f"0x{color:04X}, "
            c_lines.append(pal_line)
            c_lines.append("};")
            c_lines.append("")
        h_lines.append("")

    # === Visual Assets ===
    h_lines.append("// === Visual Assets ===")
    h_lines.append("")
    c_lines.append("// === Visual Assets ===")
    c_lines.append("")

    for asset in assets_info:
        name = asset['name']
        name_upper = name.upper()
        palette_name = asset['palette_name']

        # Animation enum stays in header
        if asset['animations']:
            h_lines.append(f"// Animation indices for {name}")
            h_lines.append("enum {")
            for i, anim in enumerate(asset['animations']):
                anim_name = anim['name'].upper()
                h_lines.append(f"    NG_ANIM_{name_upper}_{anim_name} = {i},")
            h_lines.append("};")
            h_lines.append("")

            # Optional per-animation frame index and duration tables in .c
            for anim in asset['animations']:
                an = anim['name']
                if anim.get('frames'):
                    fl = anim['frames']
                    c_lines.append(f"static const u16 _{name}_anim_{an}_frames[] = {{")
                    c_lines.append("    " + ", ".join(str(f) for f in fl) + ",")
                    c_lines.append("};")
                if anim.get('durations'):
                    dl = anim['durations']
                    c_lines.append(f"static const u8 _{name}_anim_{an}_durations[] = {{")
                    c_lines.append("    " + ", ".join(str(d) for d in dl) + ",")
                    c_lines.append("};")

            c_lines.append(f"static const NGAnimDef _{name}_anims[] = {{")
            for anim in asset['animations']:
                an = anim['name']
                frames_ref = f"_{name}_anim_{an}_frames" if anim.get('frames') else "0"
                dur_ref = f"_{name}_anim_{an}_durations" if anim.get('durations') else "0"
                c_lines.append(
                    f'    {{ "{an}", {anim["first_frame"]}, {anim["frame_count"]}, '
                    f'{anim["speed"]}, {anim["loop"]}, {frames_ref}, {dur_ref} }},'
                )
            c_lines.append("};")
            c_lines.append("")

        # Pre-packed 32-bit SCB1 tilemap for ALL frames in .c. Sprites hold columns
        # of tiles, so in this order VBlank can copy them to VRAM as they are.
        palette_index = (palette_registry[palette_name]['index']
                         if palette_name is not None else None)
        shapes = asset.get('shapes')
        if shapes:
            tilemap = pack_columns(asset['tilemap'], 1, 1, palette_index)
        else:
            tilemap = pack_columns(asset['tilemap'], asset['width_tiles'], asset['height_tiles'],
                                   palette_index)
        c_lines.append(f"static const u32 _{name}_tilemap[]{in_bank(name)} = {{")
        for i in range(0, len(tilemap), 8):
            chunk = tilemap[i:i + 8]
            c_lines.append("    " + ", ".join(f"0x{t:08X}u" for t in chunk) + ",")
        c_lines.append("};")
        c_lines.append("")

        if shapes:
            c_lines.append(f"static const NGFrameShape _{name}_shapes[] = {{")
            first = 0
            for x, y, columns, rows in shapes:
                c_lines.append(f"    {{ &_{name}_tilemap[{first}], {x}, {y}, {columns}, {rows} }},")
                first += columns * rows
            c_lines.append("};")
            c_lines.append("")

        # Collision boxes in .c
        asset_boxes = asset.get('boxes') or []
        asset_frame_boxes = asset.get('frame_boxes') or []
        if asset_boxes:
            kind_name_of = {v: k for k, v in BOX_KINDS.items()}
            c_lines.append(f"static const NGBox _{name}_boxes[] = {{")
            for (bx, by, bw, bh, kind) in asset_boxes:
                c_lines.append(f"    {{ {bx}, {by}, {bw}, {bh}, 0x{kind:02X}, 0 }},"
                               f"  // {kind_name_of.get(kind, '?')}")
            c_lines.append("};")
            c_lines.append("")
            c_lines.append(f"static const NGFrameBoxes _{name}_frame_boxes[] = {{")
            for (first, count, kinds) in asset_frame_boxes:
                c_lines.append(f"    {{ {first}, {count}, 0x{kinds:02X}, 0 }},")
            c_lines.append("};")
            c_lines.append("")

        lit = asset.get('lit_picture')
        if lit:
            c_lines.append(f"static const u8 _{name}_colors[][NG_PICTURE_PLACE] = {{")
            for place in lit['colors']:
                c_lines.append("    {" + ", ".join(str(v * 2) for c in place for v in c) + "},")
            c_lines.append("};")
            c_lines.append(f"static const NGPictureZones _{name}_zones = {{")
            c_lines.append(f"    .colors = _{name}_colors,")
            c_lines.append(f"    .palette = {lit['palette']},")
            c_lines.append(f"    .zones = {lit['zones']},")
            c_lines.append(f"    .bands = {len(lit['bands'])},")
            c_lines.append("    .rows = {" + ", ".join(str(rows) for rows in lit['bands']) + "},")
            c_lines.append("};")
            c_lines.append("")

        h_lines.append(f"extern const NGVisualAsset NGVisualAsset_{name};")

        c_lines.append(f"const NGVisualAsset NGVisualAsset_{name} = {{")
        c_lines.append(f'    .name = "{name}",')
        c_lines.append(f"    .base_tile = {asset['base_tile']}u,")
        c_lines.append(f"    .width_pixels = {asset['width_pixels']},")
        c_lines.append(f"    .height_pixels = {asset['height_pixels']},")
        c_lines.append(f"    .width_tiles = {asset['width_tiles']},")
        c_lines.append(f"    .height_tiles = {asset['height_tiles']},")
        c_lines.append(f"    .tilemap = _{name}_tilemap,")
        c_lines.append(f"    .bank = {map_banks.get(name, 0)},")
        if palette_name is not None:
            c_lines.append(f"    .palette = NGPAL_{palette_name.upper()},")
            c_lines.append(f"    .palette_data = NGPal_{palette_name},")
        else:
            c_lines.append("    .palette = NG_PAL_PER_TILE,")
            c_lines.append("    .palette_data = 0,")
        if asset['animations']:
            c_lines.append(f"    .anims = _{name}_anims,")
            c_lines.append(f"    .anim_count = {len(asset['animations'])},")
        else:
            c_lines.append("    .anims = 0,")
            c_lines.append("    .anim_count = 0,")
        c_lines.append(f"    .frame_count = {asset['frame_count']},")
        c_lines.append(f"    .tiles_per_frame = {asset['tiles_per_frame']},")
        if shapes:
            c_lines.append(f"    .shapes = _{name}_shapes,")
            c_lines.append(f"    .shape_columns = {max(s[2] for s in shapes)},")
            c_lines.append(f"    .shape_rows = {max(s[3] for s in shapes)},")
        if asset_boxes:
            c_lines.append(f"    .boxes = _{name}_boxes,")
            c_lines.append(f"    .frame_boxes = _{name}_frame_boxes,")
            c_lines.append(f"    .kinds = 0x{asset.get('box_kinds', 0):02X},")
        else:
            c_lines.append("    .boxes = 0,")
            c_lines.append("    .frame_boxes = 0,")
            c_lines.append("    .kinds = 0,")
        if lit:
            c_lines.append(f"    .zones = &_{name}_zones,")
        c_lines.append(f"    .levels = {level_list(asset.get('levels'))},")
        c_lines.append("};")
        c_lines.append("")

        # Optional normal-mapped dynamic lighting material descriptor
        nlit = asset.get('normal_lit')
        if nlit:
            if nlit.get('palette_slots', 1) > 1:
                h_lines.append(
                    f"#define NGPAL_{name_upper}_SLOTS {nlit['palette_slots']}"
                )
            h_lines.append(f"extern const NGDynLightMaterial NGDynLightMat_{name};")
            c_lines.append(f"const NGDynLightMaterial NGDynLightMat_{name} = {{")
            c_lines.append(f"    .palette = NGPAL_{nlit['palette_name'].upper()},")
            c_lines.append(f"    .bucket_count = {len(nlit['buckets'])},")
            c_lines.append(f"    .specular = {nlit['specular']},")
            c_lines.append("    ._pad = 0,")
            c_lines.append("    .buckets = {")
            for (br, bg, bb, bnx, bny, bnz) in nlit['buckets']:
                c_lines.append(f"        {{ {br}, {bg}, {bb}, {bnx}, {bny}, {bnz} }},")
            c_lines.append("    },")
            c_lines.append("};")
            c_lines.append("")
    h_lines.append("")

    # === NGPalInitAssets (strong definition in .c overrides weak default in engine.c) ===
    if palette_items or unfilled:
        h_lines.append("// === Palette Initialization ===")
        h_lines.append("void NGPalInitAssets(void);")
        h_lines.append("")

        def palette_table(name, items):
            c_lines.append(f"static const NGLevelPalette {name}[] = {{")
            for pal_name, _ in items:
                c_lines.append(f"    {{NGPAL_{pal_name.upper()}, NGPal_{pal_name}}},")
            c_lines.append("};")
            c_lines.append("")

        def table_and_count(name, items):
            return f"{name}, {len(items)}" if items else "0, 0"

        c_lines.append("// === Palette Initialization ===")
        always = in_level(None)
        if always:
            palette_table("_palettes", always)
        for number, level in enumerate(level_names):
            if in_level(number):
                palette_table(f"_level_{level}_palettes", in_level(number))
        if level_names:
            c_lines.append("static const NGLevel _levels[] = {")
            for number, level in enumerate(level_names):
                table = table_and_count(f"_level_{level}_palettes", in_level(number))
                c_lines.append(f'    {{"{level}", {table}}},')
            c_lines.append("};")
            c_lines.append("")

        # Those of all levels stay reserved: what NGPalAlloc() returns must not depend on the level
        c_lines.append("void NGPalInitAssets(void) {")
        runs = []
        for number in sorted({info['index'] for _, info in palette_items} | unfilled_palettes()):
            if runs and number == runs[-1][0] + runs[-1][1]:
                runs[-1][1] += 1
            else:
                runs.append([number, 1])
        for first, count in runs:
            c_lines.append(f"    NGPalReserve({first}, {count});")
        c_lines.append(f"    _NGLevelInit({table_and_count('_palettes', always)}, "
                       f"{table_and_count('_levels', level_names)});")
        c_lines.append("}")
        c_lines.append("")

    # === Sound Effects ===
    if sfx_info:
        h_lines.append("// === Sound Effects ===")
        c_lines.append("// === Sound Effects ===")
        for sfx in sfx_info:
            h_lines.append(f"#define NGSFX_{sfx['name'].upper()} {sfx['index']}")
        h_lines.append("")
        for sfx in sfx_info:
            h_lines.append(f"extern const NGSfxAsset NGSfxAsset_{sfx['name']};")
            c_lines.append(f"const NGSfxAsset NGSfxAsset_{sfx['name']} = {{")
            c_lines.append(f'    .name = "{sfx["name"]}",')
            c_lines.append(f"    .index = {sfx['index']},")
            c_lines.append("};")
            c_lines.append("")
        h_lines.append("")

    # === Music Assets ===
    if music_info:
        h_lines.append("// === Music ===")
        c_lines.append("// === Music ===")
        for music in music_info:
            h_lines.append(f"#define NGMUSIC_{music['name'].upper()} {music['index']}")
        h_lines.append("")
        for music in music_info:
            h_lines.append(f"extern const NGMusicAsset NGMusicAsset_{music['name']};")
            c_lines.append(f"const NGMusicAsset NGMusicAsset_{music['name']} = {{")
            c_lines.append(f'    .name = "{music["name"]}",')
            c_lines.append(f"    .index = {music['index']},")
            c_lines.append("};")
            c_lines.append("")
        h_lines.append("")

    # === Sequenced Songs ===
    songs = songs or []
    if songs:
        h_lines.append("// === Sequenced songs (YM2610 FM) ===")
        for index, song in enumerate(songs):
            h_lines.append(f"#define NGSONG_{song['name'].upper()} {index}")
        h_lines.append("")

    # === Tilemap Assets ===
    if tilemap_info:
        h_lines.append("// === Tilemap Assets ===")
        c_lines.append("// === Tilemap Assets ===")
        for tm in tilemap_info:
            name = tm['name']
            h_lines.append(f"extern const NGTilemapAsset NGTilemapAsset_{name};")

            tile_data = tm['tile_data']
            bank = in_bank('tilemap ' + name)
            c_lines.append(f"static const u16 _{name}_tile_data[]{bank} = {{")
            for i in range(0, len(tile_data), 16):
                chunk = tile_data[i:i + 16]
                c_lines.append("    " + ", ".join(f"0x{b:04X}" for b in chunk) + ",")
            c_lines.append("};")
            c_lines.append("")

            collision_data = tm['collision_data']
            if collision_data:
                c_lines.append(f"static const u8 _{name}_collision_data[]{bank} = {{")
                for i in range(0, len(collision_data), 32):
                    chunk = collision_data[i:i + 32]
                    c_lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
                c_lines.append("};")
                c_lines.append("")

            tile_to_palette = tm['tile_to_palette']
            c_lines.append(f"static const u8 _{name}_tile_to_palette[] = {{")
            for i in range(0, len(tile_to_palette), 32):
                chunk = tile_to_palette[i:i + 32]
                c_lines.append("    " + ", ".join(f"{b}" for b in chunk) + ",")
            c_lines.append("};")
            c_lines.append("")

            c_lines.append(f"const NGTilemapAsset NGTilemapAsset_{name} = {{")
            c_lines.append(f'    .name = "{name}",')
            c_lines.append(f"    .width_tiles = {tm['width_tiles']},")
            c_lines.append(f"    .height_tiles = {tm['height_tiles']},")
            c_lines.append(f"    .base_tile = {tm['base_tile']}u,")
            c_lines.append(f"    .tile_data = _{name}_tile_data,")
            if collision_data:
                c_lines.append(f"    .collision_data = _{name}_collision_data,")
            else:
                c_lines.append("    .collision_data = 0,")
            c_lines.append(f"    .tile_to_palette = _{name}_tile_to_palette,")
            c_lines.append(f"    .tile_to_palette_count = {tm['tile_to_palette_count']},")
            c_lines.append(f"    .default_palette = {tm['default_palette']},")
            c_lines.append(f"    .bank = {map_banks.get('tilemap ' + name, 0)},")
            c_lines.append(f"    .levels = {level_list(tm.get('levels'))},")
            c_lines.append("};")
            c_lines.append("")
        h_lines.append("")

    # === Lighting Presets ===
    def preset_parts(preset_name):
        """The palettes of the whole game and those of each level, with the names of the tables"""
        for number in (None, *range(len(level_names))):
            items = [item for item in in_level(number)
                     if item[0] in lighting_presets[preset_name]['palettes']]
            if items:
                part = 'palettes' if number is None else level_names[number]
                yield number, f"_lighting_preset_{preset_name}_{part}", items

    if lighting_presets:
        h_lines.append("// === Lighting Presets ===")
        for i, preset_name in enumerate(sorted(lighting_presets.keys())):
            h_lines.append(f"#define NG_LIGHTING_PREBAKED_{preset_name.upper()} {i}")
        h_lines.append(f"#define NG_LIGHTING_PREBAKED_COUNT {len(lighting_presets)}")
        h_lines.append("")

        c_lines.append("// === Lighting Presets ===")
        for preset_name, preset_data in sorted(lighting_presets.items()):
            fade_steps = preset_data['fade_steps']
            c_lines.append(f"// Preset: {preset_name} ({fade_steps} fade steps)")
            for pal_name, pal_info in palette_items:
                if pal_name not in preset_data['palettes']:
                    continue
                steps = preset_data['palettes'][pal_name]
                array_name = f"_lighting_{preset_name}_{pal_name}"
                c_lines.append(f"static const u16 {array_name}[{len(steps)}][16] = {{")
                for step_colors in steps:
                    step_line = "    {"
                    for i in range(16):
                        if i < len(step_colors):
                            r, g, b = step_colors[i]
                            color = 0x8000 if r < 0 else rgb5_to_neogeo_color(r, g, b)
                        else:
                            color = 0x0000
                        if i == 0:
                            color = 0x8000
                        step_line += f"0x{color:04X}, "
                    step_line += "},"
                    c_lines.append(step_line)
                c_lines.append("};")
                c_lines.append("")

            c_lines.append("typedef struct {")
            c_lines.append("    u8 palette_index;")
            c_lines.append("    const u16 (*steps)[16];")
            c_lines.append(f"}} _NGLightingPreset_{preset_name}_Entry;")
            c_lines.append("")

            for _, table, items in preset_parts(preset_name):
                c_lines.append(f"static const _NGLightingPreset_{preset_name}_Entry {table}[] = {{")
                for pal_name, pal_info in items:
                    c_lines.append(f"    {{ {pal_info['index']}, "
                                   f"_lighting_{preset_name}_{pal_name} }},")
                c_lines.append("};")
                c_lines.append("")

        c_lines.append("static const NGLightingPresetInfo _lighting_presets[] = {")
        for preset_name in sorted(lighting_presets.keys()):
            preset_data = lighting_presets[preset_name]
            pal_count = len([p for p in palette_items if p[0] in preset_data['palettes']])
            c_lines.append(f'    {{ "{preset_name}", {preset_data["fade_steps"]}, {pal_count} }},')
        c_lines.append("};")
        c_lines.append("")

        c_lines.append("static void _NGLightingApplyPrebakedStepImpl(u8 preset_id, u8 step) {")
        c_lines.append("    switch (preset_id) {")
        for preset_name in sorted(lighting_presets.keys()):
            preset_data = lighting_presets[preset_name]
            const_name = f"NG_LIGHTING_PREBAKED_{preset_name.upper()}"
            fade_steps = preset_data['fade_steps']
            c_lines.append(f"    case {const_name}:")
            c_lines.append(f"        if (step > {fade_steps}) step = {fade_steps};")
            for number, table, items in preset_parts(preset_name):
                only = "" if number is None else f"NGLevelGetCurrent() == {number} && "
                c_lines.append(f"        for (u16 i = 0; {only}i < {len(items)}; i++)")
                c_lines.append(f"            NGLightingApplyPalette({table}[i].palette_index, "
                               f"{table}[i].steps[step]);")
            c_lines.append("        break;")
        c_lines.append("    }")
        c_lines.append("}")
        c_lines.append("")

        c_lines.append("static const NGLightingPresetInfo *_NGLightingGetPrebakedInfoImpl(u8 preset_id) {")
        c_lines.append(f"    if (preset_id >= {len(lighting_presets)}) return 0;")
        c_lines.append("    return &_lighting_presets[preset_id];")
        c_lines.append("}")
        c_lines.append("")

        c_lines.append("void NGLightingInitPresets(void) {")
        c_lines.append("    NGLightingRegisterPrebaked(_NGLightingApplyPrebakedStepImpl,")
        c_lines.append("                               _NGLightingGetPrebakedInfoImpl);")
        c_lines.append("}")
        c_lines.append("")

    # === SDK Default UI Wrappers ===
    if has_sdk_ui_panel and has_sdk_ui_cursor:
        h_lines.append("// === SDK Default UI Wrappers ===")
        h_lines.append("static inline NGMenuHandle NGMenuCreateDefault(NGArena *arena, u8 dim_amount) {")
        h_lines.append("    return NGMenuCreate(arena, &NGVisualAsset_progearsdk_ui_panel,")
        h_lines.append("                        &NGVisualAsset_progearsdk_ui_cursor, dim_amount);")
        h_lines.append("}")
        h_lines.append("")

    if has_sdk_ui_click and has_sdk_ui_select:
        h_lines.append("static inline void NGMenuSetDefaultSounds(NGMenuHandle menu) {")
        h_lines.append("    NGMenuSetSounds(menu, NGSFX_PROGEARSDK_UI_CLICK, NGSFX_PROGEARSDK_UI_SELECT);")
        h_lines.append("}")
        h_lines.append("")

    h_lines.append("#endif // _PROGEAR_ASSETS_H_")
    h_lines.append("")

    with open(header_path, 'w') as f:
        f.write('\n'.join(h_lines))

    with open(source_path, 'w') as f:
        f.write('\n'.join(c_lines))


def load_yaml_config(yaml_path):
    """
    Load a YAML config file and resolve all source paths to absolute paths.
    Returns: (config dict, yaml_dir Path)
    """
    yaml_path = Path(yaml_path)
    if not yaml_path.exists():
        raise ProgearAssetsError(f"YAML file not found: {yaml_path}")

    yaml_dir = yaml_path.parent

    with open(yaml_path) as f:
        try:
            config = yaml.safe_load(f)
        except yaml.YAMLError as e:
            raise ProgearAssetsError(f"Invalid YAML in {yaml_path}: {e}")

    if not config:
        return {}, yaml_dir

    # Resolve all source paths to absolute paths
    # This allows merging configs from different directories

    # Resolve fix palette sources
    for pal_name, pal_def in config.get('fix_palettes', {}).items():
        if 'source' in pal_def and not os.path.isabs(pal_def['source']):
            pal_def['source'] = str((yaml_dir / pal_def['source']).resolve())

    # Resolve palette sources
    for pal_name, pal_def in config.get('palettes', {}).items():
        if 'source' in pal_def and not os.path.isabs(pal_def['source']):
            pal_def['source'] = str((yaml_dir / pal_def['source']).resolve())

    # Resolve visual asset sources (and optional normal maps)
    for asset in config.get('visual_assets', []):
        if 'source' in asset and not os.path.isabs(asset['source']):
            asset['source'] = str((yaml_dir / asset['source']).resolve())
        if 'normal_map' in asset and not os.path.isabs(asset['normal_map']):
            asset['normal_map'] = str((yaml_dir / asset['normal_map']).resolve())

    # Resolve fix tile sources
    for tiles in config.get('fix_tiles', []):
        if 'source' in tiles and not os.path.isabs(tiles['source']):
            tiles['source'] = str((yaml_dir / tiles['source']).resolve())

    # Resolve sound effect sources
    for sfx in config.get('sound_effects', []):
        if 'source' in sfx and not os.path.isabs(sfx['source']):
            sfx['source'] = str((yaml_dir / sfx['source']).resolve())

    # Resolve music sources
    for music in config.get('music', []):
        if 'source' in music and not os.path.isabs(music['source']):
            music['source'] = str((yaml_dir / music['source']).resolve())

    # Resolve tilemap sources
    for tilemap in config.get('tilemaps', []):
        if 'source' in tilemap and not os.path.isabs(tilemap['source']):
            tilemap['source'] = str((yaml_dir / tilemap['source']).resolve())

    return config, yaml_dir


def merge_configs(base_config, additional_config):
    """
    Merge two asset configs. Additional config is appended to base.
    SDK assets should be in base_config so they get processed first.
    """
    merged = {
        'fix_palettes': {},
        'fix_tiles': base_config.get('fix_tiles', []) + additional_config.get('fix_tiles', []),
        'palettes': {},
        'visual_assets': [],
        'sound_effects': [],
        'music': [],
        'songs': [],
        'tilemaps': [],
        'lighting_presets': {},
        'levels': {},
        'game': {**base_config.get('game', {}), **additional_config.get('game', {})},
    }

    # Merge fix palettes
    merged['fix_palettes'].update(base_config.get('fix_palettes', {}))
    merged['fix_palettes'].update(additional_config.get('fix_palettes', {}))

    # Merge palettes (dict merge, additional overwrites base on conflict)
    merged['palettes'].update(base_config.get('palettes', {}))
    merged['palettes'].update(additional_config.get('palettes', {}))

    # Merge lighting presets (dict merge, additional overwrites base on conflict)
    merged['lighting_presets'].update(base_config.get('lighting_presets', {}))
    merged['lighting_presets'].update(additional_config.get('lighting_presets', {}))

    # Merge levels: each file can add to a level
    for levels in (base_config.get('levels') or {}, additional_config.get('levels') or {}):
        if not isinstance(levels, dict):
            merged['levels'] = levels       # process_levels() complains
            break
        for level, members in levels.items():
            merged['levels'][level] = (merged['levels'].get(level, [])
                                       + level_members(level, members))

    # Merge lists (base first, then additional)
    merged['visual_assets'] = (
        base_config.get('visual_assets', []) +
        additional_config.get('visual_assets', [])
    )
    merged['sound_effects'] = (
        base_config.get('sound_effects', []) +
        additional_config.get('sound_effects', [])
    )
    merged['music'] = (
        base_config.get('music', []) +
        additional_config.get('music', [])
    )
    merged['songs'] = (
        base_config.get('songs', []) +
        additional_config.get('songs', [])
    )
    merged['tilemaps'] = (
        base_config.get('tilemaps', []) +
        additional_config.get('tilemaps', [])
    )

    # This merge is a whitelist: a key that is not copied above is silently
    # dropped from the user's YAML. Fail loudly instead, so adding a new asset
    # category to assets.yaml cannot go missing without explanation.
    unknown = (set(base_config) | set(additional_config)) - set(merged)
    if unknown:
        raise ValueError(
            "unsupported assets.yaml section(s): " + ", ".join(sorted(unknown)) +
            " - add them to merge_configs() if they are meant to be processed")

    return merged


def main():
    parser = argparse.ArgumentParser(
        description='NeoGeo Resource Compiler - Process visual and audio assets from YAML',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__
    )
    parser.add_argument('yaml_file', help='Input YAML file')
    parser.add_argument('--sdk-assets', help='SDK assets YAML file (processed before user assets)')
    parser.add_argument('--extra-assets', action='append', default=[],
                        help='Additional asset YAML file(s) merged after the main yaml_file')
    parser.add_argument('-o', '--output', default='.', help='Output directory')
    parser.add_argument('--c1', default='sprites-c1.bin', help='C1 ROM output filename')
    parser.add_argument('--c2', default='sprites-c2.bin', help='C2 ROM output filename')
    parser.add_argument('--s1', default='fix-s1.bin',
                        help='output filename for the tiles of the fix layer')
    parser.add_argument('--v1', default='audio-v1.bin', help='V1 ROM output filename (audio)')
    parser.add_argument('--m1-tables', default='audio-tables.bin', help='Z80 sample tables output')
    parser.add_argument('--header', default='progear_assets.h', help='Header output filename')
    parser.add_argument('--source', default=None, help='C source output filename (default: <header_stem>.c)')
    parser.add_argument('-v', '--verbose', action='store_true', help='Verbose output')

    args = parser.parse_args()

    # Load user YAML (required)
    try:
        user_config, yaml_dir = load_yaml_config(args.yaml_file)
    except ProgearAssetsError as e:
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)

    # Load SDK assets YAML (optional)
    sdk_config = {}
    if args.sdk_assets:
        sdk_path = Path(args.sdk_assets)
        if sdk_path.exists():
            try:
                sdk_config, _ = load_yaml_config(args.sdk_assets)
                if args.verbose:
                    print(f"Loaded SDK assets from {args.sdk_assets}")
            except ProgearAssetsError as e:
                print(f"Error loading SDK assets: {e}", file=sys.stderr)
                sys.exit(1)
        elif args.verbose:
            print(f"SDK assets file not found: {args.sdk_assets}, skipping")

    # Merge configs (SDK first, then user, then any --extra-assets)
    if sdk_config:
        config = merge_configs(sdk_config, user_config)
    else:
        config = user_config

    for extra_yaml in args.extra_assets:
        extra_path = Path(extra_yaml)
        if extra_path.exists():
            try:
                extra_cfg, _ = load_yaml_config(extra_yaml)
                config = merge_configs(config, extra_cfg)
                if args.verbose:
                    print(f"Loaded extra assets from {extra_yaml}")
            except ProgearAssetsError as e:
                print(f"Error loading extra assets '{extra_yaml}': {e}", file=sys.stderr)
                sys.exit(1)
        else:
            print(f"Error: Extra assets file not found: {extra_yaml}", file=sys.stderr)
            sys.exit(1)

    if not config:
        print("Error: No assets to process", file=sys.stderr)
        sys.exit(1)

    visual_assets = config.get('visual_assets', [])
    fix_palettes_config = config.get('fix_palettes', {})
    palettes_config = config.get('palettes', {})
    sound_effects_config = config.get('sound_effects', [])
    music_config = config.get('music', [])
    tilemaps_config = config.get('tilemaps', [])
    lighting_presets_config = config.get('lighting_presets', {})

    # Reserve palettes 0-15 exclusively for the Fix layer (NG_PAL_BANK_FIX),
    # and start sprite palette auto-assignment at 16 (NG_PAL_BANK_SPR).
    palette_registry = {
        '_next_fix_index': 1,  # Palette 0 is default system Fix text palette
        '_numbers': PaletteNumbers(),
        '_reserved': [],        # Those that the game fills by itself
    }

    # Who belongs to which level, and the numbers that are given in the file
    try:
        level_names, level_table = process_levels(config)
        numbers = palette_registry['_numbers'] = PaletteNumbers(level_names)
        for kind, definitions in (('visual_assets', visual_assets), ('tilemaps', tilemaps_config)):
            for definition in definitions:
                definition['_levels'] = level_table[kind].get(definition.get('name'))
        for pal_name, pal_def in palettes_config.items():
            if 'index' in pal_def:
                numbers.put(int(pal_def['index']), pal_name, level_table['palettes'][pal_name])
        for asset_def in visual_assets:
            if isinstance(asset_def.get('palette'), int):
                numbers.put(asset_def['palette'], asset_def.get('name'), levels_of(asset_def))
    except ProgearAssetsError as e:
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)

    # Process explicit Fix layer palette definitions (indices 0-15)
    for pal_name, pal_def in fix_palettes_config.items():
        try:
            colors = process_palette_def(pal_name, pal_def, yaml_dir)
            if 'index' in pal_def:
                idx = int(pal_def['index'])
                if idx < 0 or idx > 15:
                    raise ProgearAssetsError(
                        f"Fix palette '{pal_name}' index {idx} out of Fix bank range (0-15)"
                    )
            else:
                idx = palette_registry['_next_fix_index']
                if idx > 15:
                    raise ProgearAssetsError("Exceeded 16 Fix layer palettes (indices 0-15)")
                palette_registry['_next_fix_index'] = idx + 1
            palette_registry[pal_name] = {
                'index': idx,
                'colors': colors,
            }
            if args.verbose:
                print(f"Processed fix palette '{pal_name}': index {idx}")
        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    # Process the tiles of the fix layer
    fix_tiles_info = []
    fix_data = bytearray()
    for tiles_def in config.get('fix_tiles', []):
        try:
            first_tile = FIX_TILE_START + len(fix_data) // 32
            info, data = process_fix_tiles(tiles_def, yaml_dir, first_tile, palette_registry)
            fix_tiles_info.append(info)
            fix_data.extend(data)
            if args.verbose:
                print(f"Processed fix tiles '{info['name']}': {info['count']} tiles")
        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    # Whoever belongs to more levels chooses first: a number that is free in all of them is harder
    # to find
    def in_most_levels(levels):
        return -len(level_names) if levels is None else -len(levels)

    # Process explicit sprite palette definitions (indices 16-255)
    for pal_name, pal_def in sorted(palettes_config.items(), key=lambda item: in_most_levels(
            level_table['palettes'][item[0]])):
        try:
            if pal_name in palette_registry:
                raise ProgearAssetsError(f"Sprite palette '{pal_name}': there is a palette for "
                                         "the fix layer with this name already")
            if 'reserve' in pal_def:
                reserve_palettes(palette_registry, pal_name, pal_def,
                                 level_table['palettes'][pal_name])
                continue
            colors = process_palette_def(pal_name, pal_def, yaml_dir)
            if 'index' in pal_def:
                idx = int(pal_def['index'])
                if idx < 16 or idx > 255:
                    raise ProgearAssetsError(
                        f"Sprite palette '{pal_name}' index {idx} out of sprite bank range (16-255)"
                    )
                palette_registry[pal_name] = {'index': idx, 'colors': colors,
                                              'levels': level_table['palettes'][pal_name]}
            else:
                idx = add_palette(palette_registry, pal_name, colors,
                                  levels=level_table['palettes'][pal_name])
            if args.verbose:
                print(f"Processed palette '{pal_name}': index {idx}")
        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    # Identify visual assets used as TMX tilesets so their C-ROM tiles remain
    # sequential row-major (matching Tiled tile IDs).
    tileset_names = {tm.get('tileset') for tm in tilemaps_config if tm.get('tileset')}

    # Global C-ROM tile pool: tiles 0-511 reserved (tile 0 = empty, bank 1 = eyecatcher)
    TILE_START = 512
    tile_pool = TilePool(tile_start=TILE_START)

    script_dir = os.path.dirname(os.path.abspath(__file__))
    hal_rom_dir = os.path.join(script_dir, '..', 'hal', 'rom')
    eyecatcher_c1_path = os.path.join(hal_rom_dir, 'eyecatcher-c1.bin')
    eyecatcher_c2_path = os.path.join(hal_rom_dir, 'eyecatcher-c2.bin')

    EYECATCHER_OFFSET = 256 * TilePool.TILE_SIZE

    if os.path.exists(eyecatcher_c1_path) and os.path.exists(eyecatcher_c2_path):
        with open(eyecatcher_c1_path, 'rb') as f:
            eyecatcher_c1 = f.read()
        with open(eyecatcher_c2_path, 'rb') as f:
            eyecatcher_c2 = f.read()
        tile_pool.c1_data[EYECATCHER_OFFSET:EYECATCHER_OFFSET + len(eyecatcher_c1)] = eyecatcher_c1
        tile_pool.c2_data[EYECATCHER_OFFSET:EYECATCHER_OFFSET + len(eyecatcher_c2)] = eyecatcher_c2
        if args.verbose:
            print(f"Loaded eyecatcher tiles at bank 1: {len(eyecatcher_c1)} bytes")

    assets_info = []

    # Process visual assets into global deduplicating TilePool
    for asset_def in sorted(visual_assets, key=lambda a: in_most_levels(levels_of(a))):
        try:
            is_ts = asset_def.get('name') in tileset_names
            palette, info, unique_tiles = process_visual_asset(
                asset_def, yaml_dir, tile_pool, palette_registry, is_tileset=is_ts
            )
            info['bank'] = asset_def.get('bank')
            info['levels'] = levels_of(asset_def)
            assets_info.append(info)

            if args.verbose:
                raw_tiles = info['frame_count'] * info['tiles_per_frame']
                print(f"Processed '{info['name']}': "
                      f"{info['width_pixels']}x{info['height_pixels']}, "
                      f"{info['frame_count']} frames, {unique_tiles}/{raw_tiles} unique tiles")

        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    all_c1_data = tile_pool.c1_data
    all_c2_data = tile_pool.c2_data
    base_tile = tile_pool.next_tile

    # =========================================================================
    # Process Lighting Presets (after all palettes are registered)
    # =========================================================================
    lighting_presets = {}
    if lighting_presets_config:
        try:
            lighting_presets = process_lighting_presets(
                lighting_presets_config, palette_registry
            )
            if args.verbose:
                for preset_name, preset_data in lighting_presets.items():
                    pal_count = len(preset_data['palettes'])
                    steps = preset_data['fade_steps']
                    print(f"Processed lighting preset '{preset_name}': "
                          f"{steps} fade steps, {pal_count} palettes")
        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    # =========================================================================
    # Process Audio Assets
    # =========================================================================
    all_v1_data = bytearray()
    sfx_info_list = []
    music_info_list = []
    audio_offset = 0

    for i, sfx_def in enumerate(sound_effects_config):
        if i >= 256:
            print("Warning: Maximum 256 sound effects supported, ignoring extras", file=sys.stderr)
            break
        try:
            adpcm_data, sfx_info = process_sound_effect(sfx_def, yaml_dir, i, audio_offset)
            all_v1_data.extend(adpcm_data)
            sfx_info_list.append(sfx_info)
            audio_offset += len(adpcm_data)

            if args.verbose:
                print(f"Processed SFX '{sfx_info['name']}': {sfx_info['size']} bytes")

        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    for i, music_def in enumerate(music_config):
        if i >= 128:
            print("Warning: Maximum 128 music tracks supported, ignoring extras", file=sys.stderr)
            break
        try:
            adpcm_data, music_info = process_music(music_def, yaml_dir, i, audio_offset)
            all_v1_data.extend(adpcm_data)
            music_info_list.append(music_info)
            audio_offset += len(adpcm_data)

            if args.verbose:
                print(f"Processed Music '{music_info['name']}': {music_info['size']} bytes @ {music_info['sample_rate']}Hz")

        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    # =========================================================================
    # Process Tilemap Assets
    # =========================================================================
    tilemap_info_list = []

    for tilemap_def in tilemaps_config:
        try:
            tilemap_info = process_tilemap_asset(
                tilemap_def, yaml_dir, assets_info, palette_registry
            )
            tilemap_info['bank'] = tilemap_def.get('bank')
            tilemap_info['levels'] = levels_of(tilemap_def)
            tilemap_info_list.append(tilemap_info)

            if args.verbose:
                print(f"Processed Tilemap '{tilemap_info['name']}': "
                      f"{tilemap_info['width_tiles']}x{tilemap_info['height_tiles']} tiles")

        except ProgearAssetsError as e:
            print(f"Error: {e}", file=sys.stderr)
            sys.exit(1)

    # Create output directory
    output_dir = Path(args.output)
    output_dir.mkdir(parents=True, exist_ok=True)

    # Write C-ROM data
    c1_path = output_dir / args.c1
    c2_path = output_dir / args.c2

    min_size = 64 * 1024
    while len(all_c1_data) < min_size:
        all_c1_data.append(0)
    while len(all_c2_data) < min_size:
        all_c2_data.append(0)

    with open(c1_path, 'wb') as f:
        f.write(all_c1_data)

    with open(c2_path, 'wb') as f:
        f.write(all_c2_data)

    with open(output_dir / args.s1, 'wb') as f:
        f.write(fix_data)

    # Write V-ROM data (if any audio)
    v1_path = output_dir / args.v1
    m1_tables_path = output_dir / args.m1_tables
    if sfx_info_list or music_info_list:
        min_v_size = 512 * 1024
        while len(all_v1_data) < min_v_size:
            all_v1_data.append(0)

        with open(v1_path, 'wb') as f:
            f.write(all_v1_data)

        sample_tables = generate_z80_sample_tables(sfx_info_list, music_info_list)
        with open(m1_tables_path, 'wb') as f:
            f.write(sample_tables)

    # Generate split header (.h) and source (.c)
    header_path = output_dir / args.header
    source_filename = args.source if args.source else (Path(args.header).stem + '.c')
    source_path = output_dir / source_filename
    generate_assets_files(assets_info, palette_registry, sfx_info_list, music_info_list,
                          tilemap_info_list, lighting_presets, header_path, source_path,
                          songs=config.get('songs', []), game=config.get('game'),
                          fix_tiles=fix_tiles_info, level_names=level_names)

    palette_count = len([k for k in palette_registry.keys() if not k.startswith('_')])
    saved_tiles = tile_pool.dedup_hits + tile_pool.empty_hits

    print("Generated:")
    print(f"  {c1_path} ({len(all_c1_data)} bytes)")
    print(f"  {c2_path} ({len(all_c2_data)} bytes)")
    if sfx_info_list or music_info_list:
        print(f"  {v1_path} ({len(all_v1_data)} bytes)")
    print(f"  {header_path}")
    print(f"  {source_path}")
    print(f"Total: {base_tile} tiles ({saved_tiles} saved by dedup: "
          f"{tile_pool.empty_hits} empty, {tile_pool.dedup_hits} dup/flip), "
          f"{palette_count} palettes, {len(assets_info)} visual assets")
    if sfx_info_list:
        print(f"       {len(sfx_info_list)} sound effects")
    if music_info_list:
        print(f"       {len(music_info_list)} music tracks")
    if tilemap_info_list:
        print(f"       {len(tilemap_info_list)} tilemaps")
    if lighting_presets:
        print(f"       {len(lighting_presets)} lighting presets")
    if level_names:
        own = [(info, 1) for name, info in palette_registry.items() if not name.startswith('_')]
        own += [(r, r['count']) for r in palette_registry['_reserved']]
        own += [(a, a['lit_picture']['zones'] * len(a['lit_picture']['bands']))
                for a in assets_info if a.get('lit_picture')]
        for number, level in enumerate(level_names):
            count = sum(n for info, n in own if number in (info.get('levels') or ()))
            print(f"       Level '{level}': {count} palette{'' if count == 1 else 's'}")
    free = PaletteNumbers.END - PaletteNumbers.FIRST - len(numbers.in_use())
    print(f"       {free} palettes left for NGPalAlloc()")


if __name__ == '__main__':
    main()
