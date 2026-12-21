# Plan: Krachpedal site

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Krachpedal site

The public download site www.krachpedale.de for 20 pedals in six sections (Effects, Reverb, Pitch and chorus, Amps, Rotary
speaker, Synth; the list is in `manifest.json` of the site repository), a purely static English page with the German
impressum and its translation, in its own private
repository `jaypacks-krachpedale` (sibling of this one; its `CLAUDE.md` has the strong rules for the live server, the layout and the
refresh recipe). OpenSpec change `add-krachpedale-site` (`openspec/changes/add-krachpedale-site/`, 2026-10-25), specs
`krachpedale-site` and `krachpedale-publishing`; the steps below are the task groups of the change. This repository supplies the
bundles (`tools/jp.py build-dwarf`), the snapshots (`docs/plugins/images/`) and the versions (the bundle TTL); a changed
snapshot or a new release means running `tools/refresh.py` there and publishing through staging.

| Step | Content | Status |
|---|---|---|
| 1 | Page and style: `index.html`, `site.css`, five snapshots, impressum (German, English), artwork notice; checked at 360 and 1280 px, light and dark | done (impressum on the current law, Par. 5 DDG) |
| 2 | Bundles and manifest: five bundles built, `tools/refresh.py` (deterministic zips, version from the TTL, manifest, cards, `--check`) | done except the wording of the card descriptions (task 2.4) |
| 3 | Install guide for the Dwarf: unpack, send the folder to `/sdk/install` with one line of `tar`, `base64` and `curl`, find the pedal in the web UI; tested on the Dwarf with a downloaded zip (a plain `scp` into `/root/.lv2` is not seen by mod-ui, see `docs/device.md`) | done |
| 4 | Local review, site `CLAUDE.md` and licence note, this roadmap | done |
| 5 | Staging on the server (`public_html/staging/`): uploaded and checked over HTTPS, impressum updated and uploaded; the rehearsal of go live and rollback was skipped by the author | done |
| 6 | Go live on 2026-10-25 at the author's explicit word: the old site moved to `public_html.old-20261025`, the staged tree copied up; checked over HTTPS (root, 11 links, five checksums as served, old pages 404, the other virtual hosts answer); `PUBLISHED.md` in the site repository lists what is live | done |
| 7 | Second release (2026-12-03): chronochroma 0.2.0 and jaysbman 0.1.0 added, eigenghost 0.1.2 (wet default -30 dB) and jaystwin 0.1.1 (colour Amp) refreshed with versions bumped, snapshots of shipahoy and morphexsynth refreshed (pixel noise only); built, tested on the Dwarf, refreshed in the site repository, uploaded to staging, live on 2026-12-03 at the author's word (previous files moved to `public_html.old-20261203`); checked over HTTPS (all links 200, seven checksums as served, old zips 404) | done |
| 8 | Third release (2026-12-21): sections and 13 further pedals. The page gets a jump list and one section per kind of pedal (Effects, Reverb, Pitch and chorus, Amps, Rotary speaker, Synth); in Amps and Rotary speaker the whole pedal comes first and the parts follow under a label. Added: jaysbasement, khansvoice, jaystetrachoir, jayschorus, jplr4, rotary, jaystwinpreamp, jaysspringtank, jaystwincab, rotormotor, rotorhorn, rotordrum, strangersghost; left out: jayscopycat (in progress then), the test tools. Versions bumped: eigenghost 0.2.0, jaystwin 0.5.0, morphexsynth 0.1.2; bundles of shipahoy, dissanova, chronochroma and jaysbman rebuilt with unchanged versions (new checksums). Refreshed in the site repository, uploaded to staging, live on 2026-12-21 at the author's word (previous files moved to `public_html.old-20261221`); checked over HTTPS (20 links and images 200, 20 checksums as served, old zips 404, the other virtual hosts answer) | done |
