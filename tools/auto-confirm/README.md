# WingmanQOL auto-confirmation harness (0.3.25)

External VM/PC tooling for Phase 3 groups 1 to 8, consolidated into one
confirmation run.

- It does not install WingmanQOL.
- It does not change the MPC card.
- Dry-run is the default and sends nothing.

## Manual-first rule

- Documented stock behaviour and prior hardware proof are known.
- Known behaviour is listed per group as `knownNoRetest` and is never
  retested: no synthetic SAMPLE/SEQ page retest, no synthetic
  PAD BANK + pad retest, no stock Time Correct, Song, metronome, or
  automation-erase walkthrough.
- Only the truly unknown WingmanQOL claims listed per group
  (`unknownClaims`) are tested.
- Kramer is asked only for the screen, light, or ear judgement that
  automation cannot make.

## Rapid marker queue assumption

- 0.3.25 markers go into an append-only queue, consumed once in order.
- A consolidated run therefore sends the group 1–8 markers rapidly,
  with no pause between them.
- Pre-0.3.25 single-slot builds could lose rapid markers, so
  consolidated rapid mode is 0.3.25-only.
- The assumption is checked, not trusted:
  - every marker response must report `markerSent` not false;
  - a supplied surface log (`--log`) must show every
    `phase3_confirm_itemN` marker, in sent order.
- A missing or out-of-order marker keeps that group's verdict unknown.

## Bank indicator lag polling (group 8)

- The harness polls `get_pad_bank` with timestamps while Kramer taps
  physical PAD BANK once.
- It records the baseline bank, the changed bank, and the API-side lag
  from polling start to the first changed sample.
- API polling measures service-side bank truth only.
- Companion screen refresh lag stays `unknown` in the evidence until
  Kramer's screen report; polling alone never claims the screen fix.
- No change within `--bank-timeout` seconds is unknown, not fail.

## Honest verdicts

- Every group starts at verdict `unknown`.
- `pass` needs both halves:
  - claim evidence: project compare, audio analysis, LED log events,
    or an observed bank change, as listed in `requiredEvidenceAnyOf`;
  - Kramer's manual `pass`.
- A marker, state snapshot, or Mirror status alone is never claim
  evidence, so marker + manual pass without claim evidence stays
  `unknown`.
- Manual `fail` is `fail`.
- Missing evidence, a failed marker write, or a polling timeout is
  `unknown`, never dressed up as pass or fail.
- Model-only routes stay not applied until unit evidence proves a
  change; this harness sends markers and polling only, no controls.

## Safety rules

1. Throwaway project only for destructive or unknown tests.
2. Only measured synthetic identities are ever sent, and the current
   plans send no controls at all — markers and `get_pad_bank` polling
   only. Unknown buttons, SHIFT+PAD, and pads 9 to 16 while PAD BANK
   is held are refused by validation.
3. PAD BANK release and STOP are attempted once in cleanup after a
   live run, including after an API error.
4. Group 4 requires recording and restoring the original
   TRACK MUTE STATE PER SEQUENCE setting.
5. Project compare uses file hashes and sizes. Audio analysis
   supports 16-bit WAV peak, RMS, silence, and transient times. LED
   log parsing recognises PAD BANK controller 35 and bank letters
   57 to 64.

## Usage

Dry-run, consolidated groups 1–8, sends nothing:

```sh
python3 harness.py --groups 1-8 --out auto-confirm-evidence.json
```

A live consolidated run is refused unless both approvals are explicit:

```sh
python3 harness.py --groups 1-8 --execute --throwaway-approved --access-approved
```

Single group, with claim evidence attached:

```sh
python3 harness.py --groups 4 --execute --throwaway-approved --access-approved \
  --project-before before.prj --project-after after.prj --log surface.log
```

Group 8 lag polling with a longer tap window:

```sh
python3 harness.py --groups 8 --execute --throwaway-approved --access-approved \
  --bank-timeout 15
```

## Tests

```sh
python3 -m unittest discover -s tests -v
```
