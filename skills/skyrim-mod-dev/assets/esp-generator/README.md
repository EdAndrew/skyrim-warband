# ESP generator

- build_esp.py: generator (FACT, QUST, DLBR, DIAL, INFO + CTDA, SEQ, STRINGS for 9 languages, translation STRINGS, forms map).
- plugin.example.json: the Skyrim Warband plugin (14 factions, 1 quest, 1 topic, 14 responses). Regenerating it reproduces the in-game-verified plugin record for record.

Run: python build_esp.py plugin.example.json --out out/main --l10n-out out/l10n --forms out/forms.json

Text fields accept a string (English only) or {"en": ..., "zh": ...}. Responses are emitted in list order and chained through PNAM; put unconditioned fallbacks last.
