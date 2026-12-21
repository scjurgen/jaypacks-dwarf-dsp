# Plan: Licence split

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Licence split

Code stays MIT; the pedal artwork and the brand names are reserved (plan of 2026-10-23). Artwork covered:
`generator/graphics.py`, `generator/style.py`, `generator/assets/*.png`, `generator/templates/modgui/icon.*`,
`documentation/Graphics/`, `docs/plugins/images/` (also the README images), later any logo. Not covered: the Inter font,
`third_party/`, the blueprints in `plugins/` (categories and ports, no design). Rule: building and using on your own
devices is allowed; forks under MIT must replace the artwork and not use the brand names (`jaypack`, `Krachpedal`,
`Krachpedale`); redistributing or selling built bundles with the artwork needs written permission. The generated TTL keeps
`doap:license MIT` (it describes the plugin code); `ARTWORK-LICENSE.txt` says the modgui folder of a bundle falls under
the artwork terms.

| Step | Content | Status |
|---|---|---|
| 1 | `ARTWORK-LICENSE.txt`, `BRANDING.md`, `LICENSE` exclusions note and "Jürgen", README licence section and layout row, references row, roadmap, `CLAUDE.md` rule | done |
| 2 | A logo, if the author adds one: its path into `ARTWORK-LICENSE.txt` and `BRANDING.md` | open |
| 3 | Optional: lawyer review of the custom artwork terms; trademark registration of the brand names | open |
