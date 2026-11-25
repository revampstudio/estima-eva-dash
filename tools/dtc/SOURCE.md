# Where the fault-code meanings come from

Retrieved 25 Nov 2026. Nothing here was typed from memory or copied from an SAE document.

| File | From | Licence | Use |
|---|---|---|---|
| `dtc-database.csv` | [Wal33D/dtc-database](https://github.com/Wal33D/dtc-database), commit `04c43d7` (16 Feb 2026), `data/dtc_codes.db`, English rows | MIT, `LICENSE.dtc-database` | The text that is shown |
| `second-source-OBDIICodes.csv` | [fabiovila/OBDIICodes](https://github.com/fabiovila/OBDIICodes), commit `a146d47`, `codes.json` | MIT, `LICENSE.OBDIICodes` | Compared against only (`python3 tools/gen_dtc.py --compare`); one wording taken from it (P3400) |
| `overrides.csv` | this project | as the repo | Hand wordings kept, and corrections, each with its reason |

Rows taken from dtc-database: the `GENERIC` set for codes P0xxx, P2xxx, P3xxx and U0xxx (8409 rows), and the
`TOYOTA` set for P1xxx (45 rows). Left out: its generic P1 rows (P1 codes mean different things on each make),
other makes, and all body (B) and chassis (C) codes, which this car's engine ECU does not report.

`python3 tools/gen_dtc.py` turns these into `firmware/logic/dtc_table.c`. It upper-cases the text and drops
quotation marks; nothing else is changed.

## How far it was checked

- The second source has 2097 of the codes. Wording agrees closely for 1864; of the rest, a reading of every
  one that differs most (51) and a sample of 36 spread over the range found the same meaning in other words,
  or a "reserved" placeholder in the older second list, with one real error in the first list (P3400, corrected).
- The other 6357 codes, including every U0 code and most hybrid and diesel-aftertreatment codes, are in the first list only: not cross-checked.
- Toyota P1: 41 of the 45 were compared with a second published list
  (otomotifcenter.blogspot.com/2009/01/toyota-trouble-code-info.html, read 25 Nov 2026, not copied). They agree except:
  the second list gives no bank or sensor position for P1150, P1153 and P1155 where the first says "Bank 1 Sensor 2"
  (left out here, see overrides); it puts igniter circuit No. 2 at P1310 where the first has P1305 (kept as the first has it, unresolved);
  and P1600 reads "ECM" there against "ECM BATT Malfunction". P1700, P1705, P1765 and P1895 are in the first list only.
- Both lists descend from the same public wording of the standard codes, so their agreement shows the
  transcription is sound, not that either is authoritative. The upstream authors do not say where their text came from.
- None of it has been checked against this car: which of these codes a 2002 2AZ-FE ECU can actually set is unknown.
