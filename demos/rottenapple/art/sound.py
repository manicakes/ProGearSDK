"""sound.py - Sound effects and drums, made from sine waves and noise"""

import wave

import numpy as np

from pixels import ASSETS

RATE = 18518
rng = np.random.default_rng(3)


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


def band(signal, center, width):
    """A resonance: what a mouth does to a voice"""
    r = np.exp(-np.pi * width / RATE)
    a1, a2 = 2 * r * np.cos(2 * np.pi * center / RATE), -r * r
    out = np.zeros(len(signal))
    y1 = y2 = 0.0
    for i, x in enumerate(signal):
        y = (1 - r) * x + a1 * y1 + a2 * y2
        out[i] = y
        y1, y2 = y, y1
    return out


def voice(pitches, seconds, vowels, breath=0.12, rough=0.0):
    """Somebody grunts. `vowels` are pairs of resonances that the mouth glides between"""
    n = int(seconds * RATE)
    f = np.interp(np.linspace(0, 1, n), np.linspace(0, 1, len(pitches)), pitches)
    f = f * (1 + rough * np.repeat(rng.normal(0, 1, n // 90 + 1), 90)[:n])
    phase = np.cumsum(f) / RATE
    source = (1 - 2 * (phase % 1)) ** 3 + breath * rng.normal(0, 1, n)
    out = np.zeros(n)
    fade = np.linspace(0, 1, n)
    for k, (one, two) in enumerate(vowels[:-1]):
        nxt = vowels[k + 1]
        w = np.clip(1 - np.abs(fade * (len(vowels) - 1) - k - 0.5), 0, 1)
        mid1, mid2 = (one + nxt[0]) / 2, (two + nxt[1]) / 2
        out += w * (band(source, mid1, 90) + 0.8 * band(source, mid2, 130) +
                    0.35 * band(source, 2500, 220))
    return out / np.abs(out).max()


def env(signal, attack, release):
    x = np.arange(len(signal)) / RATE
    end = len(signal) / RATE
    return signal * np.clip(x / attack, 0, 1) * np.clip((end - x) / release, 0, 1)


def tones(seconds, *parts):
    """Metal: (frequency, level, decay) each"""
    return mix(*(a * decay(np.sin(2 * np.pi * f * t(seconds)), d) for f, a, d in parts))


def square(s):
    return np.sign(s) * 0.6 + s * 0.4


def drums():
    save('kick', mix(decay(sweep(240, 52, 0.18, 0.4), 15), 0.6 * decay(hiss(0.02, 0.2, 0.9), 160)), 0.7)
    room = decay(hiss(0.26, 0.08, 0.8), 9)
    room[int(0.17 * RATE):] *= 0.12                         # Cut short, as records had it then
    save('snare', mix(0.8 * decay(sweep(240, 165, 0.12), 24), room))
    save('clap', mix(*(after(d, decay(hiss(0.03, 0.15, 0.6), 90)) for d in (0, 0.011, 0.022)),
                     after(0.03, decay(hiss(0.18, 0.15, 0.6), 18))), 0.8)
    save('hat', decay(hiss(0.05, 0.55, 1), 80), 0.55)
    save('hat_open', decay(hiss(0.2, 0.5, 1), 16), 0.5)
    save('cowbell', mix(decay(square(np.sin(2 * np.pi * 562 * t(0.2))), 16),
                        decay(square(np.sin(2 * np.pi * 845 * t(0.2))), 18)), 0.5)
    save('crash', decay(hiss(0.9, 0.3, 1), 4.2), 0.65)
    scratch = np.concatenate([hiss(0.07, 0.1, 0.5) * np.sin(np.linspace(0, np.pi, int(0.07 * RATE))),
                              hiss(0.10, 0.05, 0.35) * np.sin(np.linspace(0, np.pi, int(0.10 * RATE)))])
    save('scratch', scratch, 0.6)


def fight():
    crack = lambda k: decay(hiss(0.05, 0.1, 0.8), k)
    save('punch', mix(crack(70), 0.9 * decay(sweep(210, 70, 0.10, 0.5), 26),
                      after(0.006, 0.5 * decay(hiss(0.06, 0.05, 0.3), 45))))
    save('smack', mix(crack(45), 1.0 * decay(sweep(170, 46, 0.20, 0.5), 14),
                      after(0.01, 0.7 * decay(hiss(0.12, 0.03, 0.25), 24)),
                      after(0.022, 0.4 * crack(60))))
    save('slam', mix(1.2 * decay(sweep(110, 30, 0.55, 0.45), 6.5), decay(hiss(0.45, 0, 0.12), 8),
                     0.6 * decay(hiss(0.08, 0.1, 0.9), 40),
                     after(0.10, 0.35 * decay(hiss(0.3, 0.02, 0.3), 12))))
    save('whoosh', decay(hiss(0.17, 0.06, 0.4), 16, 0.045), 0.42)
    save('swing', env(hiss(0.30, 0.02, 0.24), 0.12, 0.14), 0.6)
    save('roll', env(hiss(0.26, 0.03, 0.3), 0.05, 0.18), 0.5)
    save('grab', mix(decay(hiss(0.07, 0.1, 0.5), 40, 0.01),
                     after(0.05, 0.8 * decay(sweep(150, 90, 0.06), 40))), 0.6)
    save('parry', mix(tones(0.55, (1870, 0.7, 7), (2794, 0.6, 8), (4180, 0.45, 11), (5610, 0.3, 14),
                            (932, 0.3, 12)), 0.7 * decay(hiss(0.03, 0.3, 1), 110)), 0.95)
    save('broken', mix(tones(0.5, (622, 0.6, 8), (1240, 0.5, 9), (1720, 0.3, 12)),
                       0.9 * decay(sweep(260, 60, 0.4, 0.5), 8), 0.6 * decay(hiss(0.2, 0.1, 0.9), 18)))
    beep = np.concatenate([decay(square(np.sin(2 * np.pi * f * t(0.075))), 8)
                           for f in (1480, 1109, 1480)])
    save('danger', beep, 0.6)
    save('clank', mix(tones(0.35, (410, 0.6, 12), (873, 0.6, 14), (1390, 0.4, 17), (2310, 0.3, 24)),
                      0.6 * decay(hiss(0.06, 0.1, 0.9), 50)), 0.85)
    save('cane', mix(tones(0.4, (392, 0.6, 13), (1046, 0.5, 16), (1710, 0.35, 21)),
                     decay(sweep(130, 34, 0.4, 0.5), 9), 0.8 * decay(hiss(0.08, 0.1, 0.9), 34)))


def voices():
    ah, uh, oh, eh = (730, 1150), (520, 1100), (480, 880), (560, 1650)
    save('ugh', env(voice((170, 140, 95), 0.22, (eh, uh, uh)), 0.008, 0.09), 0.85)
    save('oof', env(voice((150, 125, 80), 0.24, (oh, oh, uh), rough=0.03), 0.008, 0.10), 0.85)
    save('hya', env(voice((150, 205, 160), 0.24, (eh, ah, ah), 0.2, 0.02), 0.012, 0.10), 0.8)
    save('scream', env(voice((210, 235, 190, 130), 0.62, (ah, ah, ah, uh), 0.2, 0.03), 0.01, 0.25),
         0.8)
    ha = [env(voice((104 - i * 4, 88 - i * 4), 0.17, (ah, ah), 0.35, 0.03), 0.02, 0.07)
          for i in range(5)]
    save('laugh', np.concatenate([np.concatenate([h, np.zeros(int(0.05 * RATE))]) for h in ha]))
    save('growl', env(voice((82, 96, 70), 0.55, (oh, ah, uh), 0.3, 0.05), 0.02, 0.2))


def street():
    n = int(3.2 * RATE)
    x = np.arange(n) / RATE
    wheels = np.zeros(n)                                    # Two axles, two axles, over each joint
    for k in range(9):
        for d, a in ((0.0, 1.0), (0.075, 0.8), (0.19, 0.9), (0.265, 0.7)):
            i = int((0.1 + k * 0.345 + d) * RATE)
            hit = 0.9 * decay(hiss(0.09, 0.02, 0.35), 34) * a + mix(
                0.7 * decay(sweep(160, 60, 0.09), 30)) * a
            wheels[i:i + len(hit)] += hit[:max(n - i, 0)]
    screech = 0.10 * np.sin(2 * np.pi * np.cumsum(1900 + 60 * np.sin(x * 11)) / RATE) * \
        np.clip(np.sin(x * 1.9), 0, 1) ** 3
    save('train', (hiss(3.2, 0, 0.06) * 0.9 + wheels * 0.75 + screech) *
         np.clip(x / 0.6, 0, 1) * np.clip((3.2 - x) / 0.9, 0, 1), 0.9)
    horn = lambda s, *f: env(sum(square(np.sin(2 * np.pi * k * t(s))) for k in f) / len(f), 0.01, 0.05)
    save('honk', np.concatenate([horn(0.12, 392, 494), np.zeros(int(0.05 * RATE)),
                                 horn(0.30, 392, 494)]), 0.4)
    save('car', env(hiss(0.9, 0.01, 0.12) + 0.4 * square(sweep(95, 66, 0.9)), 0.35, 0.45), 0.4)
    s = 2.4
    wail = np.sin(2 * np.pi * np.cumsum(760 + 260 * np.sin(2 * np.pi * t(s) / 1.2)) / RATE)
    save('siren', env(wail + 0.3 * np.sin(2 * np.pi * np.cumsum(
        2 * (760 + 260 * np.sin(2 * np.pi * t(s) / 1.2))) / RATE), 0.6, 0.8), 0.22)
    flap = hiss(0.7, 0.03, 0.4) * np.clip(np.sin(2 * np.pi * 15 * t(0.7)), 0, 1) ** 2
    save('flutter', env(flap, 0.02, 0.4), 0.5)
    save('bell', mix(*(after(d, tones(0.9, (1046, 0.6, 4), (2093, 0.5, 5), (2780, 0.35, 7),
                                      (4186, 0.2, 9))) for d in (0, 0.16))), 0.8)
    save('pickup', np.concatenate([decay(square(np.sin(2 * np.pi * f * t(0.055))), 9)
                                   for f in (659, 784, 988, 1318)]), 0.5)
    save('tick', decay(square(np.sin(2 * np.pi * 1180 * t(0.03))), 60), 0.3)
    save('select', np.concatenate([decay(square(np.sin(2 * np.pi * f * t(0.05))), 14)
                                   for f in (784, 1175)]), 0.45)
    save('register', np.concatenate([decay(tones(0.09, (2349, 1, 10), (4698, 0.4, 14)), 8),
                                     tones(0.6, (3136, 0.8, 5), (6272, 0.3, 7), (4186, 0.4, 6))]), 0.6)


def subway():
    """Under the street everything has an echo"""
    def echo(signal, far=0.09, much=0.34):
        return mix(signal, *(after(far * k, signal * much ** k) for k in (1, 2, 3)))
    # Plastic buckets, upside down
    save('bucket', mix(decay(sweep(178, 112, 0.20, 0.5), 20), 0.35 * decay(hiss(0.03, 0.05, 0.4), 90)),
         0.8)
    save('bucket_rim', mix(tones(0.06, (690, 0.7, 60), (1130, 0.5, 80)),
                           0.5 * decay(hiss(0.02, 0.2, 0.8), 160)), 0.5)
    save('bucket_slap', mix(decay(sweep(420, 260, 0.12, 0.5), 32), 0.7 * decay(hiss(0.09, 0.1, 0.7), 45)),
         0.75)
    # The wheels as one hears them inside
    joint = lambda a: a * mix(decay(sweep(130, 58, 0.10), 30), 0.7 * decay(hiss(0.08, 0.02, 0.3), 40))
    save('clack', mix(joint(1), after(0.085, joint(0.75))), 0.75)
    x = t(1.5)
    squeal = np.sin(2 * np.pi * np.cumsum(2350 - 330 * x + 28 * np.sin(x * 70)) / RATE)
    save('brakes', env(squeal + 0.5 * np.sin(2 * np.pi * np.cumsum(3140 - 300 * x) / RATE) +
                       0.5 * hiss(1.5, 0.1, 0.5), 0.35, 0.6), 0.34)
    save('chime', echo(mix(tones(0.55, (659, 0.8, 5), (1318, 0.3, 7), (1977, 0.12, 9)),
                           after(0.34, tones(0.8, (523, 0.8, 4), (1046, 0.3, 6), (1569, 0.12, 8))))), 0.6)
    buzz = square(np.sin(2 * np.pi * 120 * t(0.34))) * (0.5 + 0.5 * hiss(0.34, 0, 0.02))
    save('arc_buzz', env(0.6 * buzz + 1.1 * hiss(0.34, 0.3, 1) * (hiss(0.34, 0, 0.03) > 0.1), 0.004, 0.12), 0.55)
    save('wind', env(hiss(2.4, 0.01, 0.10) * (1 + 0.4 * np.sin(t(2.4) * 5)), 1.5, 0.8), 0.55)
    n = lambda f: square(np.sin(2 * np.pi * f * t(1.0)))
    save('train_horn', echo(env((n(311) + n(370) + n(466)) / 3, 0.03, 0.25), 0.12, 0.4), 0.55)
    save('tink', mix(tones(0.12, (2900, 0.6, 40), (4350, 0.4, 55)), 0.4 * decay(hiss(0.02, 0.4, 1), 150)),
         0.35)
    squeak = lambda a, b: env(sweep(a, b, 0.06), 0.008, 0.03)
    save('squeak', np.concatenate([squeak(2500, 3400), np.zeros(int(0.04 * RATE)), squeak(2700, 3600)]),
         0.3)
    save('doors', mix(env(hiss(0.45, 0.15, 0.7), 0.02, 0.3) * 0.5,
                      after(0.38, tones(0.2, (180, 0.8, 22), (420, 0.4, 28)))), 0.55)


def rolling():
    """A can and a bottle that hit something"""
    save('tin', mix(tones(0.16, (1240, 0.6, 34), (2010, 0.5, 40), (3370, 0.35, 48)),
                    after(0.07, tones(0.1, (1330, 0.3, 40), (2150, 0.25, 46))),
                    0.5 * decay(hiss(0.03, 0.3, 1), 130)), 0.42)
    save('glass', mix(tones(0.3, (2480, 0.6, 16), (3920, 0.4, 20), (5310, 0.25, 26)),
                      after(0.09, tones(0.2, (2560, 0.3, 20), (4040, 0.2, 26)))), 0.34)


def make():
    ASSETS.mkdir(exist_ok=True)
    drums()
    fight()
    voices()
    street()
    subway()
    rolling()                           # New ones at the end: the noise of the others stays


if __name__ == '__main__':
    make()
