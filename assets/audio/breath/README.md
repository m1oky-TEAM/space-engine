# Breath & Exertion Local CC0 Samples (Optional)

Drop optional local CC0 WAV samples here (or inside `<project>/assets/audio/breath/`) to override the built-in multi-formant vocal-tract breath synthesizer:

- `sharp_inhale.wav` — quick gasp / inhale before a shout
- `anger_exhale.wav` — tense exhale after shouting
- `pushup_inhale.wav` — rhythmic inhale when lowering during physical exertion
- `pushup_exhale.wav` — strained exhale / subtle effort grunt when pushing up
- `tired_pant.wav` — heavy cold-air panting when fatigued

When a WAV file is not present, `assets/web_studio/tools/tts_bridge.py` synthesizes a physically modeled 48 kHz 3-formant vocal-tract breath cue automatically.
