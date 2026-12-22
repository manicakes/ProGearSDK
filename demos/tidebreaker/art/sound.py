"""sound.py - Sound effects and drums, made from sine waves and noise"""

import wave

import numpy as np

from pixels import ASSETS

RATE = 18518
rng = np.random.default_rng(1)


def t(seconds):
    return np.arange(int(seconds * RATE)) / RATE


def sweep(start, end, seconds, curve=1.0):
    """A sine wave whose pitch glides"""
    x = t(seconds) / seconds
    f = start + (end - start) * x ** curve
    return np.sin(2 * np.pi * np.cumsum(f) / RATE)


def decay(signal, rate, attack=0.002):
    x = np.arange(len(signal)) / RATE
    return signal * np.exp(-x * rate) * np.clip(x / attack, 0, 1)


def hiss(seconds, low=0.0, high=1.0):
    """Noise between two frequencies, as fractions of the highest"""
    n = int(seconds * RATE)
    f = np.fft.rfft(rng.normal(0, 1, n))
    x = np.linspace(0, 1, len(f))
    f *= np.clip((x - low) * 30 + 1, 0, 1) * np.clip((high - x) * 30 + 1, 0, 1)
    out = np.fft.irfft(f, n)
    return out / (np.abs(out).max() + 1e-9)


def mix(*parts):
    out = np.zeros(max(len(p) for p in parts))
    for p in parts:
        out[:len(p)] += p
    return out


def after(seconds, signal):
    return np.concatenate([np.zeros(int(seconds * RATE)), signal])


def crunch(signal, levels):
    return np.round(signal * levels) / levels


def save(name, signal, level=0.92):
    signal = np.tanh(signal * 1.2)
    signal = signal / np.abs(signal).max() * level
    signal[-200:] *= np.linspace(1, 0, 200)
    with wave.open(str(ASSETS / f'{name}.wav'), 'wb') as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes((signal * 32767).astype('<i2').tobytes())


def make():
    square = lambda s: np.sign(s) * 0.6 + s * 0.4
    save('kick', mix(decay(sweep(170, 42, 0.20, 0.45), 13), 0.4 * decay(hiss(0.02, 0.2, 0.8), 180)))
    save('snare', mix(0.7 * decay(sweep(260, 170, 0.12), 26), decay(hiss(0.20, 0.12, 0.9), 19)))
    save('hat', decay(hiss(0.05, 0.55, 1), 80), 0.6)
    save('hat_open', decay(hiss(0.22, 0.5, 1), 15), 0.55)
    save('tom', decay(sweep(210, 85, 0.25, 0.5), 11))
    save('crash', decay(hiss(0.9, 0.3, 1), 4.2), 0.7)
    save('shot', mix(decay(square(sweep(1900, 320, 0.10, 0.6)), 24),
                     0.5 * decay(hiss(0.04, 0.4, 1), 90)), 0.6)
    save('blast', mix(decay(square(sweep(900, 70, 0.42, 0.5)), 6),
                      0.8 * decay(hiss(0.35, 0.02, 0.35), 9),
                      after(0.05, 0.4 * decay(sweep(1800, 200, 0.3), 9))))
    save('charge', np.clip(t(0.5) * 3, 0, 1) * square(sweep(180, 1100, 0.5, 1.6)) *
         (0.6 + 0.4 * np.sin(2 * np.pi * 26 * t(0.5))), 0.5)
    save('boom', mix(decay(hiss(0.62, 0, 0.14), 5.5), 0.9 * decay(sweep(120, 28, 0.5, 0.5), 6),
                     0.4 * decay(hiss(0.12, 0.2, 0.9), 26)))
    save('big_boom', mix(decay(hiss(1.5, 0, 0.09), 2.2), decay(sweep(90, 22, 1.3, 0.5), 2.4),
                         after(0.16, 0.7 * decay(hiss(0.9, 0, 0.2), 4)),
                         0.5 * decay(hiss(0.15, 0.1, 0.9), 20)))
    save('clang', mix(*(a * decay(np.sin(2 * np.pi * f * t(0.22)), d) for f, a, d in
                        ((1240, 0.6, 16), (2210, 0.5, 22), (3470, 0.35, 30), (5120, 0.25, 40))),
                      0.3 * decay(hiss(0.03, 0.3, 1), 120)), 0.7)
    save('hurt', mix(decay(square(sweep(520, 110, 0.26, 0.7)), 9),
                     0.5 * decay(hiss(0.1, 0.1, 0.6), 30)), 0.8)
    save('jump', decay(square(sweep(260, 760, 0.13, 0.8)), 13), 0.5)
    save('land', mix(decay(hiss(0.09, 0, 0.22), 38), 0.6 * decay(sweep(150, 60, 0.08), 30)), 0.6)
    save('dash', decay(hiss(0.24, 0.05, 0.55), 11, 0.03), 0.6)
    save('pickup', np.concatenate([decay(square(np.sin(2 * np.pi * f * t(0.055))), 9)
                                   for f in (784, 988, 1175, 1568)]), 0.5)
    growl = sweep(150, 58, 1.25, 0.8)
    rough = 1 + 0.8 * np.sin(2 * np.pi * np.cumsum(38 + 14 * np.sin(t(1.25) * 9)) / RATE)
    save('roar', np.clip(t(1.25) * 9, 0, 1) * np.exp(-t(1.25) * 1.7) *
         (np.tanh(3 * growl * rough) + 0.55 * hiss(1.25, 0.01, 0.16) * rough))
    save('splash', mix(decay(hiss(0.8, 0.04, 0.6), 4.6, 0.05), 0.5 * decay(hiss(0.5, 0, 0.1), 8)))
    crackle = hiss(1.7, 0, 0.12) * (0.55 + 0.45 * np.sin(t(1.7) * 23 + 3 * np.sin(t(1.7) * 7)))
    save('thunder', mix(decay(hiss(0.12, 0.1, 1), 24), after(0.05, decay(crackle, 2.1, 0.02))))
    siren = np.concatenate([square(sweep(620, 930, 0.22)), square(sweep(930, 620, 0.22))])
    save('alarm', siren * 0.8, 0.5)
    save('beam', (0.6 * square(sweep(96, 88, 1.1)) + 0.5 * square(sweep(193, 178, 1.1)) +
                  0.45 * hiss(1.1, 0.1, 0.7)) * np.clip(t(1.1) * 14, 0, 1) *
         np.clip((1.1 - t(1.1)) * 6, 0, 1), 0.85)
    save('tick', decay(square(np.sin(2 * np.pi * 1320 * t(0.03))), 60), 0.35)
    save('select', np.concatenate([decay(square(np.sin(2 * np.pi * f * t(0.05))), 14)
                                   for f in (880, 1320)]), 0.45)


if __name__ == '__main__':
    make()
