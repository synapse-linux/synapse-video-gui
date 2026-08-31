# Localization

The GUI uses the pinned 64-locale Synapse release inventory. Source and fallback text are deterministic `en_US`. Unknown locale requests fall back to `en_US`; Arabic and other RTL locales load through Qt layout direction without changing command IDs or argv.

During development, non-English catalogs are generated from the `en_US` catalog with English fallback text. Their existence proves catalog loading and structural coverage only; it is not a claim of translation completeness.

Translated text never becomes a path, command, option, JSON key, schema ID, plan ID or action mapping.
