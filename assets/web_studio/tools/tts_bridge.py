#!/usr/bin/env python3
"""
Space Engine Studio — Expressive Voice (TTS), Breath & Realistic SFX Pipeline.
Priority TTS order ('auto' / 'local'):
  1. F5-TTS / Fish Speech (local HTTP API or CLI) with per-emotion voice reference WAV clips
  2. Silero TTS v4 (local HTTP API or local PyTorch v4_ru.pt) with native Russian '+' stress marks
  3. Bundled offline Piper neural TTS with real ellipsis/punctuation pause segmentation & Russian stress overrides
  4. edge-tts >= 7.3.1 with per-emotion prosody shaping
  5. ElevenLabs API (optional user-configured API key)
Enforces strict non-silence RMS verification on every generated dialogue line.
"""
import argparse
import asyncio
import base64
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import wave
from pathlib import Path

SAMPLE_RATE = 48000
MIN_VOICE_RMS = 0.004

EMOTION_PROSODY = {
    "calm":      {"rate": "+0%",  "pitch": "+0Hz",  "volume": "+0%"},
    "tense":     {"rate": "+5%",  "pitch": "+1Hz",  "volume": "+6%"},
    "combat":    {"rate": "+8%",  "pitch": "+3Hz",  "volume": "+12%"},
    "angry":     {"rate": "+7%",  "pitch": "+2Hz",  "volume": "+12%"},
    "furious":   {"rate": "+12%", "pitch": "+5Hz",  "volume": "+18%"},
    "tired":     {"rate": "-14%", "pitch": "-5Hz",  "volume": "-4%"},
    "scared":    {"rate": "+10%", "pitch": "+6Hz",  "volume": "+4%"},
    "panic":     {"rate": "+15%", "pitch": "+9Hz",  "volume": "+12%"},
    "happy":     {"rate": "+5%",  "pitch": "+4Hz",  "volume": "+5%"},
    "sarcastic": {"rate": "-6%",  "pitch": "-2Hz",  "volume": "+0%"},
}

PIPER_EMOTION_CFG = {
    # Crisp, natural neural diction — expressive cadence for combat/panic without swallowing endings
    "calm":      {"length_scale": 1.04, "noise_scale": 0.58, "noise_w": 0.72, "sentence_silence": 0.24},
    "tense":     {"length_scale": 0.98, "noise_scale": 0.68, "noise_w": 0.78, "sentence_silence": 0.19},
    "combat":    {"length_scale": 0.94, "noise_scale": 0.74, "noise_w": 0.84, "sentence_silence": 0.16},
    "angry":     {"length_scale": 0.95, "noise_scale": 0.74, "noise_w": 0.84, "sentence_silence": 0.19},
    "furious":   {"length_scale": 0.91, "noise_scale": 0.80, "noise_w": 0.88, "sentence_silence": 0.16},
    "tired":     {"length_scale": 1.14, "noise_scale": 0.66, "noise_w": 0.80, "sentence_silence": 0.30},
    "scared":    {"length_scale": 0.94, "noise_scale": 0.78, "noise_w": 0.86, "sentence_silence": 0.17},
    "panic":     {"length_scale": 0.89, "noise_scale": 0.86, "noise_w": 0.92, "sentence_silence": 0.14},
    "happy":     {"length_scale": 0.99, "noise_scale": 0.68, "noise_w": 0.80, "sentence_silence": 0.22},
    "sarcastic": {"length_scale": 1.08, "noise_scale": 0.62, "noise_w": 0.76, "sentence_silence": 0.26},
}

# Built-in Russian stress dictionary (Silero '+' convention: '+' precedes the stressed vowel).
# Projects may extend or override this via "stressDict" in audio_script.json.
DEFAULT_RU_STRESS_DICT: dict[str, str] = {
    # Core callsigns, numerals, toponyms & combat vocabulary
    "сокол": "с+окол",
    "сокола": "с+окола",
    "соколу": "с+околу",
    "бегом": "бег+ом",
    "шестеро": "ш+естеро",
    "пятеро": "п+ятеро",
    "четверо": "ч+етверо",
    "семеро": "с+емеро",
    "здание": "зд+ание",
    "здания": "зд+ания",
    "зданий": "зд+аний",
    "малая": "м+алая",
    "токмачка": "токм+ачка",
    "токмачке": "токм+ачке",
    "токмачки": "токм+ачки",
    "токмачку": "токм+ачку",
    "броня": "брон+я",
    "танки": "т+анки",
    "граната": "гран+ата",
    "осколочная": "оск+олочная",
    "квадрокоптер": "квадрок+оптер",
    "прикрывай": "прикрыв+ай",
    "сдаёмся": "сда+ёмся",
    "сдаемся": "сда+ёмся",
    "бросай": "брос+ай",
    "оружие": "ор+ужие",
    "отходим": "отх+одим",
    "ложись": "лож+ись",
    "огонь": "ог+онь",
    "зачистка": "зач+истка",
    "пленные": "пл+енные",
    "перезарядка": "перезар+ядка",
    "координаты": "координ+аты",
    "позиция": "поз+иция",
    "позиции": "поз+иции",
    "высота": "высот+а",
    "замок": "зам+ок",
    "стоит": "сто+ит",
    "упор": "уп+ор",
    "принять": "прин+ять",
    "посту": "пост+у",
    "рация": "р+ация",
    "молчит": "молч+ит",
    "отставить": "отст+авить",
    "командир": "команд+ир",
    "аккумулятор": "аккумул+ятор",
    "повторится": "повтор+ится",
    "доложи": "долож+и",
    "подсела": "подс+ела",
    "батарея": "батар+ея",
    "дорога": "дор+ога",
    "мука": "мук+а",
    "руки": "р+уки",
    "стрелки": "стр+елки",
}

# Common Russian military abbreviations expanded cleanly for native_ru speech synthesis
RU_ABBREV_EXPANSIONS: list[tuple[str, str]] = [
    (r"\bFPV\b", "эф-пи-ви"),
    (r"\bБТР\b", "бэ-тэ-эр"),
    (r"\bБМП\b", "бэ-эм-пэ"),
    (r"\bРПГ\b", "эр-пэ-гэ"),
    (r"\bПНВ\b", "пэ-эн-вэ"),
    (r"\bПТУР\b", "птур"),
]

# Intentional accented voice locale mapping (used ONLY when voiceStyle == "accented")
ACCENT_EDGE_VOICES: dict[str, str] = {
    "western":   "en-US-AndrewMultilingualNeural",
    "english":   "en-US-AndrewMultilingualNeural",
    "british":   "en-GB-RyanNeural",
    "german":    "de-DE-FlorianMultilingualNeural",
    "french":    "fr-FR-RemyMultilingualNeural",
    "polish":    "pl-PL-MarekNeural",
    "ukrainian": "uk-UA-OstapNeural",
    "caucasian": "tr-TR-AhmetNeural",
    "generic":   "en-US-AndrewMultilingualNeural",
}

NATIVE_RU_EDGE_VOICES = ("ru-RU-DmitryNeural", "ru-RU-SvetlanaNeural")

# Verified espeak-ng / Piper phonetic overrides ONLY for Russian homographs where espeak-ng misplaces stress
# (empirically confirmed via piper --debug: "бегоом" -> bʲiɡˈoʌm = exact "бего́м").
DEFAULT_PIPER_STRESS_OVERRIDES: dict[str, str] = {
    "бег+ом": "бегоом",
    "зам+ок": "замоок",
    "з+амок": "заамок",
    "сто+ит": "стоиит",
    "ст+оит": "стооит",
    "мук+а": "мукаа",
    "м+ука": "муука",
    "дор+ога": "дороога",
    "дорог+а": "дорогаа",
    "хлоп+ок": "хлопоок",
    "хл+опок": "хлоопок",
}

RU_VOWELS = "аеёиоуыэюяАЕЁИОУЫЭЮЯ"


def resolve_ffmpeg(explicit: str) -> str:
    if explicit and Path(explicit).exists():
        return explicit
    found = shutil.which("ffmpeg")
    if found:
        return found
    try:
        import imageio_ffmpeg
        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:
        return ""


def write_mono_wav(path: Path, samples: list[float], sample_rate: int = SAMPLE_RATE) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".wav.tmp")
    with wave.open(str(tmp), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        pcm = bytearray(len(samples) * 2)
        for i, s in enumerate(samples):
            v = max(-1.0, min(1.0, float(s)))
            struct.pack_into("<h", pcm, i * 2, int(round(v * 32767.0)))
        wf.writeframes(pcm)
    os.replace(tmp, path)


def read_mono_wav(path: Path) -> tuple[list[float], int]:
    with wave.open(str(path), "rb") as wf:
        n = wf.getnframes()
        ch = wf.getnchannels()
        sr = wf.getframerate()
        sw = wf.getsampwidth()
        raw = wf.readframes(n)
    if n == 0 or sw != 2 or sr == 0:
        return [], sr
    vals = struct.unpack(f"<{n * ch}h", raw)
    if ch == 1:
        return [v / 32768.0 for v in vals], sr
    out = [0.0] * n
    inv = 1.0 / (32768.0 * ch)
    for i in range(n):
        acc = 0.0
        base = i * ch
        for c in range(ch):
            acc += vals[base + c]
        out[i] = acc * inv
    return out, sr


def compute_wav_rms(path: Path) -> tuple[float, float]:
    with wave.open(str(path), "rb") as wf:
        n = wf.getnframes()
        ch = wf.getnchannels()
        sr = wf.getframerate()
        sw = wf.getsampwidth()
        raw = wf.readframes(n)
    if n == 0 or sw != 2 or sr == 0:
        return 0.0, 0.0
    total = n * ch
    vals = struct.unpack(f"<{total}h", raw)
    sq = sum((v / 32768.0) ** 2 for v in vals)
    return math.sqrt(sq / total), n / float(sr)


def det_noise(i: int, seed: int) -> float:
    x = ((i * 374761393) ^ (seed * 668265263)) & 0xFFFFFFFF
    x = ((x ^ (x >> 13)) * 1274126177) & 0xFFFFFFFF
    x = x ^ (x >> 16)
    return (x / 2147483648.0) - 1.0


def _biquad_bandpass_coeffs(fc: float, q: float, sr: float = SAMPLE_RATE):
    w0 = 2.0 * math.pi * fc / sr
    alpha = math.sin(w0) / (2.0 * max(q, 0.2))
    b0 = alpha
    b1 = 0.0
    b2 = -alpha
    a0 = 1.0 + alpha
    a1 = -2.0 * math.cos(w0)
    a2 = 1.0 - alpha
    return b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0


def _biquad_lowpass_coeffs(fc: float, q: float = 0.707, sr: float = SAMPLE_RATE):
    w0 = 2.0 * math.pi * fc / sr
    cos_w0 = math.cos(w0)
    alpha = math.sin(w0) / (2.0 * max(q, 0.2))
    b0 = (1.0 - cos_w0) * 0.5
    b1 = 1.0 - cos_w0
    b2 = (1.0 - cos_w0) * 0.5
    a0 = 1.0 + alpha
    a1 = -2.0 * cos_w0
    a2 = 1.0 - alpha
    return b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0


def _apply_biquad(samples: list[float], coeffs) -> list[float]:
    b0, b1, b2, a1, a2 = coeffs
    x1 = x2 = y1 = y2 = 0.0
    out = [0.0] * len(samples)
    for i, x in enumerate(samples):
        y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1 = x1, x
        y2, y1 = y1, y
        out[i] = y
    return out


def _generate_pink_noise(n: int, seed: int) -> list[float]:
    b0 = b1 = b2 = b3 = 0.0
    out = [0.0] * n
    for i in range(n):
        w = det_noise(i, seed)
        b0 = 0.99765 * b0 + w * 0.0990460
        b1 = 0.96300 * b1 + w * 0.2965164
        b2 = 0.57000 * b2 + w * 1.0526913
        b3 = 0.98500 * b3 + w * 0.0450000
        out[i] = (b0 + b1 + b2 + b3 + w * 0.1848) * 0.18
    return out


# ==================== Russian Stress & Real Pause Segmentation ====================

def normalize_acute_to_plus(text: str) -> str:
    """Convert combining acute (U+0301 after vowel, e.g. 'бего́м') to Silero '+' before vowel ('бег+ом')."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if i + 1 < n and text[i + 1] == "\u0301" and ch in RU_VOWELS:
            out.append("+")
            out.append(ch)
            i += 2
            continue
        if ch != "\u0301":
            out.append(ch)
        i += 1
    return "".join(out)


def _match_case(template_word: str, target_word: str) -> str:
    if template_word.isupper():
        return target_word.upper()
    if template_word and template_word[0].isupper():
        # Preserve leading '+' if present before first letter
        if target_word.startswith("+") and len(target_word) > 1:
            return "+" + target_word[1].upper() + target_word[2:]
        return target_word[0].upper() + target_word[1:]
    return target_word


def apply_stress_for_silero(text: str, stress_dict: dict[str, str]) -> str:
    """Produce Russian text with '+' stress marks preserved and applied from stress_dict."""
    norm = normalize_acute_to_plus(text)

    def repl(m: re.Match) -> str:
        tok = m.group(0)
        if "+" in tok:
            return tok
        low = tok.lower()
        if low in stress_dict:
            return _match_case(tok, stress_dict[low])
        return tok

    return re.sub(r"[а-яА-ЯёЁ+]+", repl, norm)


def expand_ru_abbreviations(text: str) -> str:
    out = text
    for pat, repl in RU_ABBREV_EXPANSIONS:
        out = re.sub(pat, repl, out)
    return out


def apply_offline_accent_shaping(text: str, accent_profile: str) -> str:
    """
    Deterministic phonetic accent shaping used ONLY when voiceStyle == 'accented' and falling back
    to offline Russian Piper (so intentional accented characters stay distinct even 100% offline).
    NEVER called for voiceStyle == 'native_ru'.
    """
    prof = (accent_profile or "generic").strip().lower()
    if prof in ("german", "de"):
        # Hardened sibilants & slight clipped cadence characteristic of German-accented Russian
        out = re.sub(r"ы", "и", text)
        out = re.sub(r"Ы", "И", out)
        return out
    if prof in ("french", "fr", "western", "english", "british", "generic"):
        # Slight palatal softening on 'ы' -> 'и' and gentle clause separation
        out = re.sub(r"ы", "и", text)
        out = re.sub(r"Ы", "И", out)
        return out
    return text


def apply_stress_for_piper(text: str, stress_dict: dict[str, str],
                           piper_overrides: dict[str, str] | None = None,
                           voice_style: str = "native_ru",
                           accent_profile: str = "") -> str:
    """Map '+' / acute Russian stress marks into verified Piper phonetic forms and strip stray '+' signs."""
    base_txt = expand_ru_abbreviations(text)
    stressed = apply_stress_for_silero(base_txt, stress_dict)
    ov = dict(DEFAULT_PIPER_STRESS_OVERRIDES)
    if piper_overrides:
        for k, v in piper_overrides.items():
            ov[k.lower()] = v

    def repl(m: re.Match) -> str:
        tok = m.group(0)
        low = tok.lower()
        if low in ov:
            return _match_case(tok.replace("+", ""), ov[low])
        # Always strip '+' before passing to Piper so espeak-ng never speaks "плюс"
        return tok.replace("+", "")

    cleaned = re.sub(r"[а-яА-ЯёЁ+]+", repl, stressed).replace("\u0301", "")
    if voice_style == "accented":
        cleaned = apply_offline_accent_shaping(cleaned, accent_profile)
    return cleaned


def strip_stress_marks(text: str) -> str:
    """Return clean Russian orthography (for Edge-TTS / ElevenLabs / F5-TTS)."""
    t = re.sub(r"\+(?=[аеёиоуыэюяАЕЁИОУЫЭЮЯ])", "", text)
    return t.replace("\u0301", "")


def split_text_with_pauses(text: str, emotion: str = "calm") -> list[tuple[str, float]]:
    """
    Split text into (segment, pause_after_sec) chunks so ellipses ('...' / '…') and sentence
    breaks produce real zero-PCM silence pauses instead of slurred words like 'командираз два'.
    """
    raw = " ".join(text.strip().split())
    if not raw:
        return []

    is_tired = (emotion == "tired")
    is_urgent = (emotion in ("furious", "angry", "combat", "panic", "scared"))

    ellipsis_pause = 0.46 if is_tired else (0.30 if is_urgent else 0.40)
    sentence_pause = 0.34 if is_tired else (0.20 if emotion == "panic" else (0.24 if is_urgent else 0.28))
    dash_pause = 0.26 if is_tired else (0.16 if is_urgent else 0.20)
    comma_pause = 0.24 if is_tired else 0.16

    # Tokenize on ellipses, sentence punctuation, dashes, semicolons, and commas
    parts = re.split(r"(\.\.\.|…|\?!|!\?|[!?.;—–]|,)", raw)
    segments: list[tuple[str, float]] = []
    cur = ""

    for part in parts:
        if not part:
            continue
        if part in ("...", "…"):
            seg = cur.strip()
            if seg:
                if seg[-1] not in ".!?":
                    seg += "."
                segments.append((seg, ellipsis_pause))
                cur = ""
        elif part in ("?!", "!?", "!", "?", ".", ";"):
            punct = "!" if part in ("?!", "!?") else ("." if part == ";" else part)
            seg = (cur + punct).strip()
            if seg and any(ch.isalnum() for ch in seg):
                segments.append((seg, sentence_pause))
                cur = ""
            else:
                cur = ""
        elif part in ("—", "–"):
            seg = cur.strip()
            if seg:
                if seg[-1] not in ".!?":
                    seg += "."
                segments.append((seg, dash_pause))
                cur = ""
        elif part == ",":
            # Only hard-split on commas for tired/breathless speech or long clauses (>= 3 words)
            # so natural short Russian vocatives ("Волков, доложи...") keep rising comma prosody!
            word_count = len(re.findall(r"[а-яА-ЯёЁa-zA-Z0-9]+", cur))
            if is_tired and word_count >= 2:
                seg = cur.strip()
                if seg and seg[-1] not in ".!?":
                    seg += ","
                if seg:
                    segments.append((seg, comma_pause))
                cur = ""
            else:
                cur += ","
        else:
            cur += part

    rem = cur.strip()
    if rem and any(ch.isalnum() for ch in rem):
        if rem[-1] not in ".!?":
            rem += "."
        segments.append((rem, 0.0))

    if not segments:
        t = raw
        if t[-1] not in ".!?":
            t += "."
        return [(t, 0.0)]

    # Last segment needs no inter-clause pause (only a tiny clean release)
    last_txt, _ = segments[-1]
    segments[-1] = (last_txt, 0.0)
    return segments


def trim_segment_silence(samples: list[float], sr: int = SAMPLE_RATE,
                         threshold: float = 0.0030, pad_sec: float = 0.045) -> list[float]:
    """Trim dead leading/trailing silence while preserving soft Russian word endings cleanly."""
    n = len(samples)
    if n == 0:
        return samples
    pad = int(sr * pad_sec)
    first = 0
    while first < n and abs(samples[first]) < threshold:
        first += 1
    last = n - 1
    while last > first and abs(samples[last]) < threshold:
        last -= 1
    if first >= last:
        return samples
    start = max(0, first - pad)
    end = min(n, last + pad + 1)
    trimmed = samples[start:end]
    fade = min(int(sr * 0.012), len(trimmed) // 4)
    for i in range(fade):
        g = 0.5 * (1.0 - math.cos(math.pi * (i / max(1, fade))))
        trimmed[i] *= g
        trimmed[len(trimmed) - 1 - i] *= g
    return trimmed


def concat_wav_segments_with_pauses(seg_files_and_pauses: list[tuple[Path, float]],
                                    out_wav: Path, sr: int = SAMPLE_RATE) -> None:
    combined: list[float] = []
    for idx, (seg_path, pause_sec) in enumerate(seg_files_and_pauses):
        seg_samples, seg_sr = read_mono_wav(seg_path)
        if not seg_samples:
            continue
        trimmed = trim_segment_silence(seg_samples, seg_sr if seg_sr > 0 else sr)
        combined.extend(trimmed)
        if idx < len(seg_files_and_pauses) - 1 and pause_sec > 0.0:
            combined.extend([0.0] * int(round(pause_sec * sr)))
    # Clean 90ms tail pad so endings never clip in downstream resampling
    combined.extend([0.0] * int(round(0.09 * sr)))
    write_mono_wav(out_wav, combined, sr)


# ==================== Soft Realistic Procedural SFX ====================

def synthesize_procedural_sfx(preset: str, out_path: Path, duration: float = 0.0) -> None:
    sr = SAMPLE_RATE
    samples: list[float] = []

    if preset == "winter_wind_bed":
        # Calm, even outdoor winter breeze — ZERO sine whistles, ZERO sharp filter spikes!
        dur = duration if duration > 0 else 12.0
        n = int(sr * dur)
        pink = _generate_pink_noise(n, 42)
        # Warm low-frequency outdoor air body (~230 Hz two-stage LP)
        body = _apply_biquad(_apply_biquad(pink, _biquad_lowpass_coeffs(250.0, 0.707, sr)),
                             _biquad_lowpass_coeffs(210.0, 0.707, sr))
        # Subtle airy cold-snow breeze sheen (~560 Hz broad soft bandpass, very quiet)
        air_src = _generate_pink_noise(n, 109)
        air = _apply_biquad(air_src, _biquad_bandpass_coeffs(560.0, 0.85, sr))

        fade_len = min(0.45, dur * 0.12)
        for i in range(n):
            t = i / sr
            # Very gentle, smooth, loop-seamless swell (0.85..1.00 — never sudden spikes)
            swell = 0.90 + 0.10 * math.sin(2.0 * math.pi * t / max(dur, 10.0))
            env = 1.0
            if t < fade_len:
                env = 0.5 * (1.0 - math.cos(math.pi * (t / max(fade_len, 1e-4))))
            elif t > dur - fade_len:
                env = 0.5 * (1.0 - math.cos(math.pi * ((dur - t) / max(fade_len, 1e-4))))
            v = (body[i] * 1.45 + air[i] * 0.28) * swell * env
            samples.append(math.tanh(v) * 0.48)

    elif preset == "snow_drop_cloth":
        # Natural muted winter jacket rustle + soft snow crunch when dropping into prone pushups
        dur = duration if duration > 0.25 else 0.95
        n = int(sr * dur)
        raw_cloth = _generate_pink_noise(n, 211)
        raw_snow = _generate_pink_noise(n, 317)
        cloth_lo = _apply_biquad(raw_cloth, _biquad_bandpass_coeffs(460.0, 1.1, sr))
        cloth_hi = _apply_biquad(raw_cloth, _biquad_bandpass_coeffs(1120.0, 1.4, sr))
        snow_body = _apply_biquad(raw_snow, _biquad_lowpass_coeffs(135.0, 0.707, sr))
        snow_crunch = _apply_biquad(raw_snow, _biquad_bandpass_coeffs(1650.0, 1.3, sr))
        snow_grit = _apply_biquad(raw_snow, _biquad_bandpass_coeffs(2800.0, 1.8, sr))

        def gauss_env(t_val: float, center: float, sigma: float) -> float:
            d = (t_val - center) / max(sigma, 1e-4)
            return math.exp(-0.5 * d * d)

        for i in range(n):
            t = i / sr
            # Stage 1 (0.08..0.42s): crouching jacket fabric rub
            e_cloth = gauss_env(t, 0.22, 0.13) * 0.65 + gauss_env(t, 0.68, 0.14) * 0.35
            # Stage 2 (0.36..0.60s): muted palms settling into packed snow (no harsh knock!)
            e_palms = gauss_env(t, 0.45, 0.085)
            # Stage 3 (0.64..0.88s): boots stepping back softly in snow
            e_feet = gauss_env(t, 0.72, 0.065) * 0.65 + gauss_env(t, 0.83, 0.06) * 0.50
            # Subtle micro-granular modulation for packed snow crystals
            grain = 0.68 + 0.32 * math.sin(2.0 * math.pi * 43.0 * t + 0.7 * math.sin(2.0 * math.pi * 17.0 * t))
            cloth_sig = (cloth_lo[i] * 0.85 + cloth_hi[i] * 0.45) * e_cloth * 0.95
            palm_sig = (snow_body[i] * 1.15 + snow_crunch[i] * 0.65 * grain + snow_grit[i] * 0.22) * e_palms * 0.85
            foot_sig = (snow_body[i] * 0.65 + snow_crunch[i] * 0.55 * grain) * e_feet * 0.70
            edge = min(1.0, t / 0.03) * min(1.0, max(0.0, (dur - t) / 0.06))
            samples.append(math.tanh((cloth_sig + palm_sig + foot_sig) * edge) * 0.42)

    elif preset in ("pushup_snow_press", "pushup_thud"):
        # Soft muffled snow compression + winter fabric rustle (NO synthetic sine knock!)
        dur = duration if duration > 0.15 else 0.36
        n = int(sr * dur)
        pink = _generate_pink_noise(n, 53)
        snow_lo = _apply_biquad(pink, _biquad_lowpass_coeffs(145.0, 0.707, sr))
        snow_mid = _apply_biquad(pink, _biquad_bandpass_coeffs(1480.0, 1.35, sr))
        cloth = _apply_biquad(_generate_pink_noise(n, 71), _biquad_bandpass_coeffs(580.0, 1.2, sr))
        for i in range(n):
            t = i / sr
            u = t / max(dur, 1e-4)
            # Smooth bell-shaped weight shift (zero percussive click)
            env = (math.sin(math.pi * min(1.0, u)) ** 1.65)
            grain = 0.72 + 0.28 * math.sin(2.0 * math.pi * 38.0 * t)
            v = (snow_lo[i] * 0.95 + snow_mid[i] * 0.48 * grain + cloth[i] * 0.52) * env
            samples.append(math.tanh(v) * 0.34)

    elif preset == "snow_footsteps":
        # Natural muted snow crunch footsteps without synthetic sine thuds
        dur = duration if duration > 0 else 1.4
        n = int(sr * dur)
        pink = _generate_pink_noise(n, 31)
        snow_lo = _apply_biquad(pink, _biquad_lowpass_coeffs(150.0, 0.707, sr))
        snow_hi = _apply_biquad(pink, _biquad_bandpass_coeffs(1550.0, 1.3, sr))
        cloth = _apply_biquad(_generate_pink_noise(n, 67), _biquad_bandpass_coeffs(520.0, 1.1, sr))
        for i in range(n):
            t = i / sr
            step_t = t % 0.48
            if step_t < 0.22:
                u = step_t / 0.22
                env = math.sin(math.pi * u) ** 1.4
            else:
                env = 0.0
            grain = 0.70 + 0.30 * math.sin(2.0 * math.pi * 46.0 * t)
            v = (snow_lo[i] * 0.85 + snow_hi[i] * 0.58 * grain + cloth[i] * 0.38) * env
            samples.append(math.tanh(v) * 0.36)

    elif preset == "radio_click":
        dur = 0.24
        n = int(sr * dur)
        pink = _generate_pink_noise(n, 7)
        sq_band = _apply_biquad(pink, _biquad_bandpass_coeffs(1900.0, 1.8, sr))
        for i in range(n):
            t = i / sr
            click = math.exp(-t * 52.0) * math.sin(2 * math.pi * 1520 * t) * 0.28
            squelch = math.exp(-abs(t - 0.095) * 32.0) * sq_band[i] * 0.55
            beep = math.exp(-max(0.0, t - 0.13) * 32.0) * (1.0 if t > 0.125 else 0.0) * math.sin(2 * math.pi * 1120 * t) * 0.20
            samples.append(math.tanh(click + squelch + beep) * 0.75)

    elif preset == "impact_hit":
        # Warm muted dramatic accent — no harsh synthetic crack
        dur = 0.65
        n = int(sr * dur)
        pink = _generate_pink_noise(n, 19)
        low_air = _apply_biquad(pink, _biquad_lowpass_coeffs(220.0, 0.707, sr))
        for i in range(n):
            t = i / sr
            attack = min(1.0, t / 0.018)
            freq = 82.0 * math.exp(-t * 7.5) + 34.0
            sub = math.sin(2 * math.pi * freq * t) * math.exp(-t * 5.8) * 0.52 * attack
            air = low_air[i] * math.exp(-t * 10.5) * 0.55 * attack
            samples.append(math.tanh(sub + air) * 0.68)

    elif preset == "explosion":
        # Layered combat explosion SFX: sharp detonation crack + sub-bass shockwave + flying debris + rolling rumble
        dur = duration if duration > 0.6 else 2.6
        n = int(sr * dur)
        pink1 = _generate_pink_noise(n, 503)
        pink2 = _generate_pink_noise(n, 719)
        rumble = _apply_biquad(_apply_biquad(pink1, _biquad_lowpass_coeffs(165.0, 0.707, sr)),
                               _biquad_lowpass_coeffs(130.0, 0.707, sr))
        blast_mid = _apply_biquad(pink1, _biquad_bandpass_coeffs(520.0, 0.9, sr))
        debris = _apply_biquad(pink2, _biquad_bandpass_coeffs(1850.0, 1.3, sr))
        for i in range(n):
            t = i / sr
            attack = min(1.0, t / 0.006)
            sub_f = 92.0 * math.exp(-t * 5.2) + 28.0
            sub = math.sin(2.0 * math.pi * sub_f * t) * math.exp(-t * 3.4) * 0.72 * attack
            crack = blast_mid[i] * math.exp(-t * 14.0) * 1.45 * attack
            roll = rumble[i] * math.exp(-t * 1.35) * 2.1 * min(1.0, t / 0.03)
            # Scattered dirt/splinter impacts settling over 0.20..1.35s
            deb_env = math.exp(-max(0.0, t - 0.14) * 2.8) * (1.0 if t > 0.12 else 0.0)
            deb_grain = 0.55 + 0.45 * abs(math.sin(2.0 * math.pi * 29.0 * t + math.sin(13.0 * t)))
            deb_sig = debris[i] * deb_env * deb_grain * 0.42
            tail = min(1.0, max(0.0, (dur - t) / 0.25))
            samples.append(math.tanh((sub + crack + roll + deb_sig) * tail) * 0.86)

    elif preset == "heavy_breath":
        dur = 1.2
        n = int(sr * dur)
        pink = _generate_pink_noise(n, 81)
        air = _apply_biquad(pink, _biquad_bandpass_coeffs(620.0, 1.8, sr))
        for i in range(n):
            t = i / sr
            env = math.sin(math.pi * min(1.0, t / dur)) ** 1.6
            samples.append(math.tanh(air[i] * env * 1.4) * 0.42)

    else:
        dur = 0.35
        n = int(sr * dur)
        for i in range(n):
            t = i / sr
            samples.append(math.sin(2 * math.pi * 440 * t) * math.exp(-t * 10.0) * 0.25)

    write_mono_wav(out_path, samples, sr)


# ==================== Multi-Formant Breath & Effort Synthesis ====================

def find_local_breath_sample(preset: str, proj: Path | None) -> Path | None:
    """Allow drop-in local CC0 WAV samples in <project>/assets/audio/breath/ or studio assets/audio/breath/."""
    script_dir = Path(__file__).resolve().parent
    candidates: list[Path] = []
    if proj:
        candidates.append(proj / "assets" / "audio" / "breath" / f"{preset}.wav")
    for ancestor in [script_dir.parents[2], script_dir.parents[3], Path.cwd()]:
        candidates.append(ancestor / "assets" / "audio" / "breath" / f"{preset}.wav")
    for c in candidates:
        if c.exists() and c.is_file() and c.stat().st_size > 128:
            return c
    return None


def synthesize_breath_audio(preset: str, out_path: Path, duration: float = 0.0,
                            fatigue: float = 0.5, seed_offset: int = 0,
                            proj: Path | None = None, ffmpeg_exe: str = "") -> None:
    """Warm, low-register male vocal-tract breath & exertion generator (soft attack, 2.3kHz LPF, zero hiss)."""
    local_sample = find_local_breath_sample(preset, proj)
    if local_sample and ffmpeg_exe:
        convert_to_48k_wav(ffmpeg_exe, local_sample, out_path)
        return

    sr = SAMPLE_RATE
    fat = max(0.0, min(1.0, float(fatigue)))
    # Lowered warm male vocal-tract formants (< 1.8 kHz) with soft onset and restrained amplitude
    specs = {
        "sharp_inhale":  {"dur": 0.28, "f": [(410, 2.4, 0.78), (1020, 3.0, 0.48), (1680, 3.8, 0.14)], "voice_f0": 0.0,   "amp": 0.26, "attack_ms": 50.0, "peak_pos": 0.52},
        "anger_exhale":  {"dur": 0.56, "f": [(310, 2.2, 0.95), (840, 2.8, 0.46),  (1450, 3.6, 0.12)], "voice_f0": 96.0,  "amp": 0.28, "attack_ms": 62.0, "peak_pos": 0.34},
        "pushup_inhale": {"dur": 0.38, "f": [(380, 2.5, 0.72), (940, 3.2, 0.42),  (1550, 4.0, 0.12)], "voice_f0": 0.0,   "amp": 0.22 + 0.06 * fat, "attack_ms": 68.0, "peak_pos": 0.54},
        "pushup_exhale": {"dur": 0.52, "f": [(320, 2.2, 1.00), (860, 2.8, 0.50),  (1480, 3.5, 0.14)], "voice_f0": 100.0 - 10.0 * fat, "amp": 0.26 + 0.08 * fat, "attack_ms": 60.0, "peak_pos": 0.34},
        "tired_pant":    {"dur": 0.56, "f": [(295, 2.1, 1.00), (800, 2.8, 0.46),  (1380, 3.6, 0.12)], "voice_f0": 92.0,  "amp": 0.25 + 0.07 * fat, "attack_ms": 65.0, "peak_pos": 0.36},
    }
    sp = specs.get(preset, specs["pushup_exhale"])
    dur = duration if duration > 0.08 else sp["dur"]
    n = int(sr * dur)

    pink = _generate_pink_noise(n, 173 + seed_offset * 37)
    air = [0.0] * n
    for fc, q, gain in sp["f"]:
        band = _apply_biquad(pink, _biquad_bandpass_coeffs(fc, q, sr))
        for i in range(n):
            air[i] += band[i] * gain

    # Subtle warm low-register breathy chest resonance for male exertion exhales
    f0_start = sp["voice_f0"]
    voice_mix = (0.16 + 0.16 * fat) if (f0_start > 0.0 and preset in ("pushup_exhale", "anger_exhale", "tired_pant")) else 0.0
    glottal = [0.0] * n
    if voice_mix > 0.0:
        phase = 0.0
        for i in range(n):
            u = i / max(1, n - 1)
            f0 = f0_start * (1.04 - 0.18 * u)
            phase += 2.0 * math.pi * f0 / sr
            raw_g = (math.sin(phase) * 0.72 + math.sin(2.0 * phase) * 0.22 + math.sin(3.0 * phase) * 0.06)
            glottal[i] = raw_g * (0.60 + 0.40 * abs(pink[i]))
        glottal = _apply_biquad(glottal, _biquad_bandpass_coeffs(380.0, 1.6, sr))

    # Soft physiological attack (50-70ms) and smooth natural exponential-cosine release
    peak_p = sp["peak_pos"]
    amp = sp["amp"]
    attack_sec = max(0.045, min(0.080, sp["attack_ms"] * 0.001))
    out = [0.0] * n
    for i in range(n):
        t = i / sr
        u = i / max(1, n - 1)
        if u < peak_p:
            body_env = 0.5 * (1.0 - math.cos(math.pi * (u / max(peak_p, 1e-4))))
        else:
            rel_u = (u - peak_p) / max(1.0 - peak_p, 1e-4)
            body_env = (0.5 * (1.0 + math.cos(math.pi * rel_u))) * math.exp(-1.2 * rel_u)
        onset = 0.5 * (1.0 - math.cos(math.pi * min(1.0, t / attack_sec)))
        env = (body_env ** 1.25) * onset
        sample = (air[i] * 2.2 + glottal[i] * voice_mix * 1.9) * env * amp
        out[i] = math.tanh(sample) * 0.78

    # Two-stage soft 2.3 kHz low-pass filter to strip ALL harsh high-frequency hiss
    lp_coeffs = _biquad_lowpass_coeffs(2300.0, 0.707, sr)
    out = _apply_biquad(_apply_biquad(out, lp_coeffs), lp_coeffs)
    write_mono_wav(out_path, out, sr)


# ==================== FFmpeg Resampling & Provider Helpers ====================

def convert_to_48k_wav(ffmpeg_exe: str, src_path: Path, dst_wav: Path, audio_filter: str = "") -> None:
    if not ffmpeg_exe:
        raise RuntimeError("FFmpeg executable not found; cannot decode TTS audio to 48kHz WAV.")
    dst_wav.parent.mkdir(parents=True, exist_ok=True)
    cmd = [
        ffmpeg_exe, "-y", "-hide_banner", "-loglevel", "error",
        "-i", str(src_path),
    ]
    if audio_filter:
        cmd.extend(["-af", audio_filter])
    cmd.extend([
        "-ar", str(SAMPLE_RATE),
        "-ac", "1",
        "-c:a", "pcm_s16le",
        str(dst_wav)
    ])
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"FFmpeg WAV conversion failed: {res.stderr.strip()}")


def parse_rate_multiplier(rate_override: str) -> float:
    s = (rate_override or "").strip().lower()
    if not s:
        return 1.0
    try:
        if s.endswith("%"):
            pct = float(s[:-1])
            return max(0.70, min(1.40, 1.0 + pct / 100.0))
    except ValueError:
        pass
    return 1.0


def load_actor_model_voice(actor_id: str, proj: Path) -> dict:
    """
    Load persistent defaultVoice config from <project>/assets/models/<actor>.model.json
    or Studio shared assets/library/models/<actor>.model.json so voiceStyle/accent stays consistent across episodes.
    """
    if not actor_id:
        return {}
    script_dir = Path(__file__).resolve().parent
    candidates = [proj / "assets" / "models" / f"{actor_id}.model.json"]
    for ancestor in [script_dir.parents[2], script_dir.parents[3], Path.cwd()]:
        candidates.append(ancestor / "assets" / "library" / "models" / f"{actor_id}.model.json")
    for cand in candidates:
        if cand.exists() and cand.is_file():
            try:
                doc = json.loads(cand.read_text(encoding="utf-8"))
                dv = doc.get("defaultVoice")
                if isinstance(dv, dict):
                    return dv
            except Exception:
                continue
    return {}


def resolve_actor_voice_profile(line: dict, manifest: dict, proj: Path) -> dict:
    """
    Merge voice configuration in priority order:
      1. Saved model defaultVoice (.model.json)
      2. manifest["voiceProfiles"][actor]
      3. line overrides (voice, voiceStyle, accentProfile, accentLocale, accentVoice, rate, pitch, sileroSpeaker)
    Enforces strict Russian-only defaults when voiceStyle == 'native_ru', while explicitly preserving
    intentional foreign/broken-Russian voices when voiceStyle == 'accented'.
    """
    actor = str(line.get("actor", "")).strip()
    merged: dict = {}
    model_dv = load_actor_model_voice(actor, proj)
    if model_dv:
        merged.update(model_dv)
    v_profiles = manifest.get("voiceProfiles", {})
    if isinstance(v_profiles, dict) and actor in v_profiles and isinstance(v_profiles[actor], dict):
        merged.update(v_profiles[actor])
    for k in ("voice", "voiceStyle", "accentProfile", "accentLocale", "accentVoice",
              "rate", "pitch", "sileroSpeaker", "refAudio", "refText", "elevenLabsVoiceId"):
        if k in line and line[k] is not None and str(line[k]).strip() != "":
            merged[k] = line[k]

    raw_style = str(merged.get("voiceStyle", "native_ru")).strip().lower()
    voice_style = "accented" if raw_style == "accented" else "native_ru"
    accent_profile = str(merged.get("accentProfile", "")).strip().lower()
    accent_locale = str(merged.get("accentLocale", "")).strip()
    accent_voice = str(merged.get("accentVoice", "")).strip()
    voice = str(merged.get("voice", "")).strip()

    if voice_style == "native_ru":
        # Strict guard: ensure standard Russian speakers NEVER accidentally receive a non-Russian voice!
        if not voice:
            voice = "ru_RU-dmitri-medium"
        v_low = voice.lower()
        is_known_ru = (
            v_low.startswith("ru_ru-") or v_low.startswith("ru-ru-")
            or any(tag in v_low for tag in ("dmitri", "denis", "irina", "svetlana", "aidar", "eugene", "kseniya", "baya", "xenia", "commander", "recruit"))
            or (voice.endswith(".onnx") and "ru_ru" in v_low)
        )
        if not is_known_ru:
            print(f"[VOICE GUARD] Non-Russian voice '{voice}' rejected for native_ru actor '{actor}'; using 'ru_RU-dmitri-medium'.", file=sys.stderr)
            voice = "ru_RU-dmitri-medium"
    else:
        # Intentional accented profile: preserve author's chosen voice/locale/model consistently!
        if not accent_voice:
            if voice and ("-" in voice) and (not voice.lower().startswith("ru_ru-")) and (not voice.lower().startswith("ru-ru-")):
                accent_voice = voice
            elif accent_locale:
                loc_key = accent_locale.lower().split("-")[0]
                loc_map = {"en": "en-US-AndrewMultilingualNeural", "de": "de-DE-FlorianMultilingualNeural",
                           "fr": "fr-FR-RemyMultilingualNeural", "pl": "pl-PL-MarekNeural",
                           "uk": "uk-UA-OstapNeural", "tr": "tr-TR-AhmetNeural"}
                accent_voice = loc_map.get(loc_key, ACCENT_EDGE_VOICES.get(accent_profile, ACCENT_EDGE_VOICES["generic"]))
            elif accent_profile:
                accent_voice = ACCENT_EDGE_VOICES.get(accent_profile, ACCENT_EDGE_VOICES["generic"])
            else:
                accent_voice = ACCENT_EDGE_VOICES["generic"]
        if not voice:
            voice = "ru_RU-denis-medium"

    merged["voice"] = voice
    merged["voiceStyle"] = voice_style
    merged["accentProfile"] = accent_profile or ("generic" if voice_style == "accented" else "")
    merged["accentLocale"] = accent_locale
    merged["accentVoice"] = accent_voice
    return merged


def resolve_voice_reference(line: dict, manifest: dict, proj: Path, profile: dict | None = None) -> tuple[Path | None, str]:
    """
    Resolve per-emotion voice cloning reference WAV + transcript for F5-TTS / Fish Speech from:
      1. line["refAudio"] / line["refText"]
      2. actor model defaultVoice / voiceProfiles[actor]["refAudio"]
      3. manifest["voiceRefs"][actor][emotion] (or ["default"])
    """
    prof = profile or {}
    ref_audio_str = str(line.get("refAudio") or prof.get("refAudio") or "").strip()
    ref_text = str(line.get("refText") or prof.get("refText") or "").strip()

    if not ref_audio_str:
        actor = str(line.get("actor", "")).strip()
        emotion = str(line.get("emotion", "calm")).strip()
        voice_refs = manifest.get("voiceRefs", {})
        if isinstance(voice_refs, dict) and actor in voice_refs:
            actor_refs = voice_refs[actor]
            if isinstance(actor_refs, dict):
                entry = actor_refs.get(emotion) or actor_refs.get("default")
                if isinstance(entry, str):
                    ref_audio_str = entry.strip()
                elif isinstance(entry, dict):
                    ref_audio_str = str(entry.get("audio") or entry.get("wavFile") or entry.get("path") or "").strip()
                    if not ref_text:
                        ref_text = str(entry.get("text") or entry.get("refText") or "").strip()

    if not ref_audio_str:
        return None, ref_text

    p = Path(ref_audio_str)
    if not p.is_absolute():
        p = (proj / p).resolve()
    if p.exists() and p.is_file() and p.stat().st_size > 128:
        return p, ref_text
    return None, ref_text


# ==================== Provider 1: F5-TTS / Fish Speech (Emotional Reference Cloning) ====================

def synth_f5_or_fish_segment(seg_text: str, emotion: str, voice: str, ref_audio: Path | None, ref_text: str,
                             endpoint: str, mode: str, out_wav: Path, ffmpeg_exe: str) -> bool:
    """Synthesize a single clause using F5-TTS or Fish Speech HTTP API (or local f5-tts_infer-cli)."""
    clean_text = strip_stress_marks(seg_text)
    if endpoint and endpoint.startswith(("http://", "https://")):
        ref_b64 = ""
        if ref_audio and ref_audio.exists():
            ref_b64 = base64.b64encode(ref_audio.read_bytes()).decode("ascii")
        if mode == "fish-speech" or "fish" in endpoint.lower():
            payload = {
                "text": clean_text,
                "format": "wav",
                "emotion": emotion,
                "references": ([{"audio": ref_b64, "text": ref_text}] if ref_b64 else []),
            }
        else:
            payload = {
                "text": clean_text,
                "gen_text": clean_text,
                "emotion": emotion,
                "voice": voice,
                "ref_audio_base64": ref_b64,
                "ref_audio_path": str(ref_audio) if ref_audio else "",
                "ref_text": ref_text,
            }
        req = urllib.request.Request(
            endpoint,
            data=json.dumps(payload, ensure_ascii=False).encode("utf-8"),
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(req, timeout=60) as resp:
            data = resp.read()
        if len(data) < 128:
            raise RuntimeError(f"{mode} endpoint returned empty audio.")
        tmp = out_wav.with_suffix(".f5.tmp")
        tmp.write_bytes(data)
        try:
            convert_to_48k_wav(ffmpeg_exe, tmp, out_wav)
        finally:
            tmp.unlink(missing_ok=True)
        return True

    # Local F5-TTS CLI support when installed and reference WAV is provided
    cli_bin = shutil.which("f5-tts_infer-cli")
    if cli_bin and ref_audio and ref_audio.exists():
        fd, tmp_str = tempfile.mkstemp(prefix="se_f5_", suffix=".wav")
        os.close(fd)
        tmp = Path(tmp_str)
        cmd = [
            cli_bin,
            "--ref_audio", str(ref_audio),
            "--gen_text", clean_text,
            "--output_file", str(tmp),
        ]
        if ref_text:
            cmd.extend(["--ref_text", ref_text])
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=90)
        if res.returncode == 0 and tmp.exists() and tmp.stat().st_size > 128:
            try:
                convert_to_48k_wav(ffmpeg_exe, tmp, out_wav)
            finally:
                tmp.unlink(missing_ok=True)
            return True
        tmp.unlink(missing_ok=True)
        raise RuntimeError(f"f5-tts_infer-cli failed ({res.returncode}): {res.stderr.strip()}")
    return False


# ==================== Provider 2: Silero TTS v4 (Native Russian '+' Stress) ====================

_SILERO_MODEL_CACHE = None


def select_silero_speaker(voice: str, explicit_speaker: str = "") -> str:
    if explicit_speaker:
        return explicit_speaker
    v = (voice or "").lower()
    for spk in ("aidar", "baya", "kseniya", "xenia", "eugene"):
        if spk in v:
            return spk
    if "irina" in v or "svetlana" in v or "female" in v:
        return "kseniya"
    if "denis" in v or "recruit" in v:
        return "eugene"
    return "aidar"


def find_local_silero_model() -> Path | None:
    env_p = os.environ.get("SILERO_MODEL_PATH", "").strip()
    if env_p and Path(env_p).exists():
        return Path(env_p)
    script_dir = Path(__file__).resolve().parent
    for ancestor in [script_dir.parents[2], script_dir.parents[3], Path.cwd()]:
        cand = ancestor / "libs" / "silero" / "v4_ru.pt"
        if cand.exists() and cand.is_file():
            return cand
    return None


def synth_silero_segment(seg_text: str, emotion: str, voice: str, silero_speaker: str,
                         endpoint: str, out_wav: Path, ffmpeg_exe: str, allow_download: bool = False) -> bool:
    """Synthesize Russian clause with Silero TTS v4 (natively respects '+' stress marks at 48 kHz)."""
    speaker = select_silero_speaker(voice, silero_speaker)

    # 1. Silero local HTTP server (e.g., SILERO_TTS_URL=http://127.0.0.1:8010/tts)
    if endpoint and endpoint.startswith(("http://", "https://")):
        payload = {
            "text": seg_text,
            "speaker": speaker,
            "sample_rate": SAMPLE_RATE,
            "put_accent": True,
            "put_yo": True,
            "emotion": emotion,
        }
        req = urllib.request.Request(
            endpoint,
            data=json.dumps(payload, ensure_ascii=False).encode("utf-8"),
            headers={"Content-Type": "application/json"},
        )
        with urllib.request.urlopen(req, timeout=45) as resp:
            data = resp.read()
        if len(data) < 128:
            raise RuntimeError("Silero HTTP endpoint returned empty audio.")
        tmp = out_wav.with_suffix(".silero.tmp")
        tmp.write_bytes(data)
        try:
            convert_to_48k_wav(ffmpeg_exe, tmp, out_wav)
        finally:
            tmp.unlink(missing_ok=True)
        return True

    # 2. Direct in-process PyTorch Silero v4 model (libs/silero/v4_ru.pt)
    global _SILERO_MODEL_CACHE
    model_path = find_local_silero_model()
    if not model_path and not allow_download:
        return False

    try:
        import torch  # type: ignore
    except ImportError:
        return False

    if _SILERO_MODEL_CACHE is None:
        if not model_path and allow_download:
            script_dir = Path(__file__).resolve().parent
            dl_target = script_dir.parents[2] / "libs" / "silero" / "v4_ru.pt"
            dl_target.parent.mkdir(parents=True, exist_ok=True)
            torch.hub.download_url_to_file("https://models.silero.ai/models/tts/ru/v4_ru.pt", str(dl_target))
            model_path = dl_target
        if not model_path or not model_path.exists():
            return False
        importer = torch.package.PackageImporter(str(model_path))
        _SILERO_MODEL_CACHE = importer.load_pickle("tts_models", "model")
        _SILERO_MODEL_CACHE.to(torch.device("cpu"))

    audio_tensor = _SILERO_MODEL_CACHE.apply_tts(
        text=seg_text,
        speaker=speaker,
        sample_rate=SAMPLE_RATE,
        put_accent=True,
        put_yo=True,
    )
    samples = [float(x) for x in audio_tensor.detach().cpu().tolist()]
    if not samples:
        raise RuntimeError("Silero v4 returned empty sample buffer.")
    write_mono_wav(out_wav, samples, SAMPLE_RATE)
    return True


# ==================== Provider 3: Offline Piper Neural TTS ====================

def find_local_piper(explicit_endpoint: str) -> tuple[str, Path | None]:
    candidates: list[Path] = []
    if explicit_endpoint and not explicit_endpoint.startswith(("http://", "https://")):
        candidates.append(Path(explicit_endpoint))
    script_dir = Path(__file__).resolve().parent
    for ancestor in [script_dir.parents[2], script_dir.parents[3], Path.cwd()]:
        candidates.append(ancestor / "libs" / "piper" / "piper" / "piper.exe")
        candidates.append(ancestor / "libs" / "piper" / "piper" / "piper")
    which_p = shutil.which("piper")
    if which_p:
        candidates.append(Path(which_p))

    for cand in candidates:
        if cand.exists() and cand.is_file():
            voices_dir = cand.parent.parent / "voices"
            return str(cand), (voices_dir if voices_dir.exists() else None)
    return "", None


def select_piper_model(voice: str, voices_dir: Path | None, voice_style: str = "native_ru") -> Path | None:
    if voice and Path(voice).exists() and voice.endswith(".onnx"):
        if voice_style == "native_ru" and "ru_ru" not in Path(voice).name.lower():
            pass  # enforce Russian-only for native_ru
        else:
            return Path(voice)
    env_model = os.environ.get("PIPER_MODEL_PATH", "")
    if env_model and Path(env_model).exists():
        return Path(env_model)
    if not voices_dir or not voices_dir.exists():
        return None
    onnx_files = sorted(voices_dir.glob("*.onnx"))
    if not onnx_files:
        return None
    ru_files = [f for f in onnx_files if "ru_ru" in f.name.lower()]
    pool = ru_files if (voice_style == "native_ru" and ru_files) else onnx_files
    v_low = (voice or "").lower()
    if voice_style == "accented":
        # Match explicit non-Russian ONNX model if installed locally (e.g. en_US-*, de_DE-*, fr_FR-*)
        for f in onnx_files:
            if f.stem.lower() == v_low or (v_low and v_low in f.name.lower() and "ru_ru" not in f.name.lower()):
                return f
    if "denis" in v_low or "recruit" in v_low:
        for f in pool:
            if "denis" in f.name.lower():
                return f
    if "irina" in v_low or "svetlana" in v_low or "female" in v_low:
        for f in pool:
            if "irina" in f.name.lower():
                return f
    if "dmitr" in v_low or "commander" in v_low:
        for f in pool:
            if "dmitri" in f.name.lower():
                return f
    for f in pool:
        if f.stem.lower() == v_low:
            return f
    return pool[0]


def synth_piper_segment(seg_text: str, emotion: str, voice: str, rate_override: str,
                        piper_bin: str, model: Path, out_wav: Path, ffmpeg_exe: str,
                        voice_style: str = "native_ru", accent_profile: str = "") -> None:
    cfg = PIPER_EMOTION_CFG.get(emotion, PIPER_EMOTION_CFG["calm"])
    rate_mul = max(0.86, min(1.12, parse_rate_multiplier(rate_override)))
    # Intentional offline accent gets deliberate slightly measured cadence without hurting clarity
    accent_slow = 1.07 if (voice_style == "accented" and "ru_ru" in model.name.lower()) else 1.0
    length_scale = max(0.84, min(1.26, (cfg["length_scale"] * accent_slow) / rate_mul))

    piper_dir = Path(piper_bin).resolve().parent
    model_arg = str(model.resolve())
    try:
        model_arg = os.path.relpath(model.resolve(), piper_dir)
    except ValueError:
        pass
    fd, tmp_str = tempfile.mkstemp(prefix="se_piper_", suffix=".wav")
    os.close(fd)
    tmp = Path(tmp_str)
    cmd = [
        str(Path(piper_bin).resolve()),
        "--model", model_arg,
        "--output_file", str(tmp),
        "--length_scale", f"{length_scale:.3f}",
        "--noise_scale", f"{cfg['noise_scale']:.3f}",
        "--noise_w", f"{cfg['noise_w']:.3f}",
        "--sentence_silence", f"{cfg['sentence_silence']:.2f}",
    ]
    espeak_dir = piper_dir / "espeak-ng-data"
    if espeak_dir.exists():
        cmd.extend(["--espeak_data", "espeak-ng-data"])
    res = subprocess.run(cmd, input=(seg_text + "\n").encode("utf-8"),
                         capture_output=True, cwd=str(piper_dir))
    if res.returncode == 0 and tmp.exists() and tmp.stat().st_size > 128:
        try:
            # Subtle, clean timbre separation ONLY if offline Russian Piper is standing in for an accented voice
            af = ""
            if voice_style == "accented" and "ru_ru" in model.name.lower():
                af = "asetrate=22050*1.04,aresample=48000,atempo=0.962"
            convert_to_48k_wav(ffmpeg_exe, tmp, out_wav, audio_filter=af)
        finally:
            tmp.unlink(missing_ok=True)
    else:
        tmp.unlink(missing_ok=True)
        err_txt = res.stderr.decode("utf-8", errors="replace").strip()
        raise RuntimeError(f"Piper TTS failed ({res.returncode}): {err_txt}")


# ==================== Provider 4 & 5: Edge-TTS & ElevenLabs ====================

async def synth_edge_segment(seg_text: str, emotion: str, voice: str, rate_override: str,
                             pitch_override: str, out_wav: Path, ffmpeg_exe: str,
                             voice_style: str = "native_ru", accent_voice: str = "") -> None:
    import edge_tts
    preset = EMOTION_PROSODY.get(emotion, EMOTION_PROSODY["calm"])
    rate = rate_override or preset["rate"]
    pitch = pitch_override or preset["pitch"]
    volume = preset["volume"]
    if voice_style == "accented":
        voice_name = accent_voice or (voice if (voice and "-" in voice and not voice.startswith("ru_RU-")) else ACCENT_EDGE_VOICES["generic"])
    else:
        # Strict Russian-only Edge voice enforcement for native_ru
        if voice and voice.startswith("ru-RU-"):
            voice_name = voice
        elif voice and ("irina" in voice.lower() or "svetlana" in voice.lower() or "female" in voice.lower()):
            voice_name = "ru-RU-SvetlanaNeural"
        else:
            voice_name = "ru-RU-DmitryNeural"

    tmp_mp3 = out_wav.with_suffix(".edge.mp3")
    comm = edge_tts.Communicate(text=expand_ru_abbreviations(strip_stress_marks(seg_text)), voice=voice_name,
                                rate=rate, pitch=pitch, volume=volume)
    await comm.save(str(tmp_mp3))
    try:
        if not tmp_mp3.exists() or tmp_mp3.stat().st_size < 128:
            raise RuntimeError(f"edge-tts produced empty audio for text: {seg_text[:40]}")
        convert_to_48k_wav(ffmpeg_exe, tmp_mp3, out_wav)
    finally:
        tmp_mp3.unlink(missing_ok=True)


def synth_elevenlabs_segment(seg_text: str, emotion: str, voice_id: str, api_key: str,
                             out_wav: Path, ffmpeg_exe: str) -> None:
    if not api_key:
        raise RuntimeError("ElevenLabs provider selected, but API key is not configured in Studio Settings.")
    vid = voice_id if (voice_id and len(voice_id) >= 16 and "-" not in voice_id) else "pNInz6obpgDQGcFmaJgB"
    stability = 0.28 if emotion in ("furious", "angry", "scared") else 0.55
    style = 0.78 if emotion in ("furious", "angry") else 0.35
    url = f"https://api.elevenlabs.io/v1/text-to-speech/{vid}"
    body = json.dumps({
        "text": strip_stress_marks(seg_text),
        "model_id": "eleven_multilingual_v2",
        "voice_settings": {"stability": stability, "similarity_boost": 0.75, "style": style}
    }).encode("utf-8")
    req = urllib.request.Request(
        url, data=body,
        headers={"xi-api-key": api_key, "Content-Type": "application/json", "Accept": "audio/mpeg"}
    )
    with urllib.request.urlopen(req, timeout=60) as resp:
        audio_bytes = resp.read()
    tmp_mp3 = out_wav.with_suffix(".11l.mp3")
    tmp_mp3.write_bytes(audio_bytes)
    try:
        convert_to_48k_wav(ffmpeg_exe, tmp_mp3, out_wav)
    finally:
        tmp_mp3.unlink(missing_ok=True)


# ==================== Segmented Dialogue Synthesis Dispatcher ====================

def synthesize_dialogue_line(provider: str, line: dict, manifest: dict, proj: Path,
                             stress_dict: dict[str, str], piper_overrides: dict[str, str],
                             args, ffmpeg_exe: str, out_wav: Path) -> str:
    """Synthesize a line with real pause segmentation across clauses. Returns winning provider tag."""
    raw_text = str(line.get("ttsText") or line.get("text") or "").strip()
    emotion = str(line.get("emotion", "calm"))
    profile = resolve_actor_voice_profile(line, manifest, proj)
    voice = profile["voice"]
    voice_style = profile["voiceStyle"]
    accent_profile = profile["accentProfile"]
    accent_voice = profile["accentVoice"]
    rate_ov = str(profile.get("rate", ""))
    pitch_ov = str(profile.get("pitch", ""))
    silero_spk = str(profile.get("sileroSpeaker", ""))

    tts_cfg = manifest.get("ttsConfig", {}) if isinstance(manifest.get("ttsConfig"), dict) else {}
    f5_ep = str(tts_cfg.get("f5Endpoint") or os.environ.get("F5_TTS_URL") or os.environ.get("SPACE_ENGINE_F5_TTS_URL") or "").strip()
    fish_ep = str(tts_cfg.get("fishEndpoint") or os.environ.get("FISH_SPEECH_URL") or "").strip()
    silero_ep = str(tts_cfg.get("sileroEndpoint") or os.environ.get("SILERO_TTS_URL") or os.environ.get("SPACE_ENGINE_SILERO_URL") or "").strip()
    if args.local_endpoint and args.local_endpoint.startswith(("http://", "https://")):
        low_ep = args.local_endpoint.lower()
        if "silero" in low_ep:
            silero_ep = args.local_endpoint
        elif "fish" in low_ep:
            fish_ep = args.local_endpoint
        else:
            f5_ep = f5_ep or args.local_endpoint

    ref_audio, ref_text = resolve_voice_reference(line, manifest, proj, profile)
    segments = split_text_with_pauses(raw_text, emotion)

    def run_segmented(synth_fn) -> bool:
        tmp_files: list[tuple[Path, float]] = []
        try:
            for seg_text, pause_sec in segments:
                fd, seg_str = tempfile.mkstemp(prefix="se_seg_", suffix=".wav")
                os.close(fd)
                seg_wav = Path(seg_str)
                ok = synth_fn(seg_text, seg_wav)
                if not ok or not seg_wav.exists() or seg_wav.stat().st_size <= 44:
                    seg_wav.unlink(missing_ok=True)
                    return False
                tmp_files.append((seg_wav, pause_sec))
            if not tmp_files:
                return False
            concat_wav_segments_with_pauses(tmp_files, out_wav, SAMPLE_RATE)
            return True
        finally:
            for tf, _ in tmp_files:
                tf.unlink(missing_ok=True)

    if provider == "auto":
        if voice_style == "accented":
            # Intentional accented speakers: F5/Fish voice-ref -> foreign Piper ONNX -> Edge-TTS accented voice -> offline Piper accented fallback
            piper_bin_chk, voices_dir_chk = find_local_piper(args.local_endpoint)
            has_foreign_onnx = False
            if piper_bin_chk and voice:
                m_chk = select_piper_model(voice, voices_dir_chk, voice_style="accented")
                if m_chk and "ru_ru" not in m_chk.name.lower():
                    has_foreign_onnx = True
            order = (
                ["f5-tts", "fish-speech", "piper", "edge-tts", "elevenlabs"]
                if has_foreign_onnx
                else ["f5-tts", "fish-speech", "edge-tts", "piper", "elevenlabs"]
            )
        else:
            order = ["f5-tts", "fish-speech", "silero", "piper", "edge-tts", "elevenlabs"]
    elif provider == "local":
        order = ["f5-tts", "fish-speech", "silero", "piper"]
    else:
        order = [provider]

    errors: list[str] = []
    for prov in order:
        try:
            if prov == "f5-tts":
                if not f5_ep and not (shutil.which("f5-tts_infer-cli") and ref_audio):
                    continue
                if run_segmented(lambda st, sw: synth_f5_or_fish_segment(
                    st, emotion, voice, ref_audio, ref_text, f5_ep, "f5-tts", sw, ffmpeg_exe
                )):
                    return f"f5-tts:{voice_style}"
            elif prov == "fish-speech":
                if not fish_ep:
                    continue
                if run_segmented(lambda st, sw: synth_f5_or_fish_segment(
                    st, emotion, voice, ref_audio, ref_text, fish_ep, "fish-speech", sw, ffmpeg_exe
                )):
                    return f"fish-speech:{voice_style}"
            elif prov == "silero":
                if voice_style == "accented":
                    continue  # Silero v4_ru is native Russian only; preserve accented routing
                allow_dl = (provider == "silero")
                if run_segmented(lambda st, sw: synth_silero_segment(
                    apply_stress_for_silero(expand_ru_abbreviations(st), stress_dict),
                    emotion, voice, silero_spk, silero_ep, sw, ffmpeg_exe, allow_download=allow_dl
                )):
                    return "silero-v4:native_ru"
            elif prov == "piper":
                piper_bin, voices_dir = find_local_piper(args.local_endpoint)
                if not piper_bin:
                    continue
                model = select_piper_model(voice, voices_dir, voice_style=voice_style)
                if not model or not model.exists():
                    continue
                def _piper_seg(st: str, sw: Path) -> bool:
                    p_txt = apply_stress_for_piper(st, stress_dict, piper_overrides, voice_style=voice_style, accent_profile=accent_profile)
                    synth_piper_segment(p_txt, emotion, voice, rate_ov, piper_bin, model, sw, ffmpeg_exe,
                                        voice_style=voice_style, accent_profile=accent_profile)
                    return True
                if run_segmented(_piper_seg):
                    return f"piper:{voice_style}({model.stem})"
            elif prov == "edge-tts":
                def _edge_seg(st: str, sw: Path) -> bool:
                    asyncio.run(synth_edge_segment(st, emotion, voice, rate_ov, pitch_ov, sw, ffmpeg_exe,
                                                   voice_style=voice_style, accent_voice=accent_voice))
                    return True
                if run_segmented(_edge_seg):
                    used_v = accent_voice if voice_style == "accented" else voice
                    return f"edge-tts:{voice_style}({used_v})"
            elif prov == "elevenlabs" and args.elevenlabs_key:
                def _11l_seg(st: str, sw: Path) -> bool:
                    synth_elevenlabs_segment(st, emotion, str(profile.get("elevenLabsVoiceId", "")),
                                             args.elevenlabs_key, sw, ffmpeg_exe)
                    return True
                if run_segmented(_11l_seg):
                    return f"elevenlabs:{voice_style}"
        except Exception as exc:
            errors.append(f"{prov}: {exc}")

    raise RuntimeError(" | ".join(errors) if errors else f"No available TTS provider matched '{provider}'")


def main() -> int:
    ap = argparse.ArgumentParser(description="Space Engine Studio Voice, Breath & Realistic SFX Pipeline")
    ap.add_argument("--project", required=True, help="Project directory containing audio_script.json")
    ap.add_argument(
        "--provider",
        default="auto",
        choices=["auto", "local", "f5-tts", "fish-speech", "silero", "piper", "edge-tts", "elevenlabs"],
    )
    ap.add_argument("--ffmpeg", default="", help="Optional path to ffmpeg executable")
    ap.add_argument("--local-endpoint", default="", help="Optional local neural TTS endpoint (Silero/F5-TTS/Fish) or Piper binary")
    ap.add_argument("--elevenlabs-key", default="", help="Optional ElevenLabs API key")
    ap.add_argument("--force", action="store_true", help="Regenerate existing WAV files")
    args = ap.parse_args()

    proj = Path(args.project).resolve()
    manifest_path = proj / "audio_script.json"
    if not manifest_path.exists():
        print(f"[ERROR] Missing {manifest_path}", file=sys.stderr)
        return 2

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    ffmpeg_exe = resolve_ffmpeg(args.ffmpeg)

    stress_dict = dict(DEFAULT_RU_STRESS_DICT)
    if isinstance(manifest.get("stressDict"), dict):
        for k, v in manifest["stressDict"].items():
            stress_dict[str(k).lower()] = normalize_acute_to_plus(str(v))

    piper_overrides: dict[str, str] = {}
    if isinstance(manifest.get("piperOverrides"), dict):
        for k, v in manifest["piperOverrides"].items():
            piper_overrides[normalize_acute_to_plus(str(k)).lower()] = str(v)

    # 1. Synthesize / validate all dialogue lines
    lines = manifest.get("lines", [])
    for idx, line in enumerate(lines):
        lid = line.get("id") or f"line_{idx+1:02d}"
        text = str(line.get("ttsText") or line.get("text") or "").strip()
        if not text:
            print(f"[ERROR] Dialogue line '{lid}' has empty text.", file=sys.stderr)
            return 3
        emotion = str(line.get("emotion", "calm"))
        rel_wav = line.get("wavFile") or f"audio/lines/{lid}.wav"
        out_wav = proj / rel_wav
        out_wav.parent.mkdir(parents=True, exist_ok=True)

        need_synth = args.force or (not out_wav.exists())
        if not need_synth:
            rms, dur = compute_wav_rms(out_wav)
            if rms < MIN_VOICE_RMS or dur < 0.08:
                need_synth = True

        used_provider = "cached"
        if need_synth:
            try:
                used_provider = synthesize_dialogue_line(
                    args.provider, line, manifest, proj, stress_dict, piper_overrides, args, ffmpeg_exe, out_wav
                )
            except Exception as exc:
                print(f"[ERROR] Failed to synthesize dialogue line '{lid}': {exc}", file=sys.stderr)
                return 4

        rms, dur = compute_wav_rms(out_wav)
        if rms < MIN_VOICE_RMS or dur < 0.08:
            print(f"[ERROR] SILENT-VIDEO GUARD: Line '{lid}' generated silent/empty audio (rms={rms:.5f}, dur={dur:.2f}s).",
                  file=sys.stderr)
            return 5
        print(f"[TTS OK:{used_provider}] {lid} ({emotion}) -> {rel_wav} ({dur:.2f}s, rms={rms:.4f})")

    # 2. Synthesize realistic procedural SFX clips if missing
    for idx, sfx in enumerate(manifest.get("sfx", [])):
        sid = sfx.get("id") or f"sfx_{idx+1:02d}"
        rel_wav = sfx.get("wavFile") or f"audio/sfx/{sid}.wav"
        out_wav = proj / rel_wav
        preset = sfx.get("preset", "")
        if preset and (args.force or not out_wav.exists()):
            synthesize_procedural_sfx(preset, out_wav, float(sfx.get("duration", 0.0)))
            print(f"[SFX OK] {sid} ({preset}) -> {rel_wav}")

    # 2b. Synthesize organic multi-formant breath & effort cues if specified
    for idx, br in enumerate(manifest.get("breaths", [])):
        bid = br.get("id") or f"breath_{idx+1:02d}"
        rel_wav = br.get("wavFile") or f"audio/breaths/{bid}.wav"
        out_wav = proj / rel_wav
        preset = br.get("type") or br.get("preset") or "pushup_exhale"
        if args.force or not out_wav.exists():
            synthesize_breath_audio(
                preset=preset,
                out_path=out_wav,
                duration=float(br.get("duration", 0.0)),
                fatigue=float(br.get("fatigue", 0.5)),
                seed_offset=idx,
                proj=proj,
                ffmpeg_exe=ffmpeg_exe,
            )
            print(f"[BREATH OK] {bid} ({preset}) -> {rel_wav}")

    # 3. Synthesize ambient/music bed if preset specified and missing
    for idx, bed in enumerate(manifest.get("music", [])):
        mid = bed.get("id") or f"music_{idx+1:02d}"
        rel_wav = bed.get("wavFile") or f"audio/sfx/{mid}.wav"
        bed["wavFile"] = rel_wav
        out_wav = proj / rel_wav
        preset = bed.get("preset", "")
        if preset and (args.force or not out_wav.exists()):
            synthesize_procedural_sfx(preset, out_wav, float(bed.get("duration", 10.0)))
            print(f"[BED OK] {mid} ({preset}) -> {rel_wav}")

    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
