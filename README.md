# Cricket07CPUGameplay 1.3

Cricket07CPUGameplay fixes how the CPU judges batting pace in live matches and adds separate scoring controls for the game's statistical autoplay. It runs as a 32-bit ASI plugin for EA Sports Cricket 07 on Windows and applies its changes in memory.

## Live CPU batting

- **Chase run-rate fix.** Converts required runs per ball to runs per over before the chase rate is compared with the game's configured phase `RunRate` floor. This applies to ordinary and lofted shot intent. For example, 90 runs needed from 60 balls is 9 runs per over.
- **First-innings intent fix.** The ordinary shot selector now compares the batting pace with the phase `RunRate` directly when picking the `StrokeProb` row. The stock calculation scales the target by the allotted overs.

## Statistical autoplay

- **Separate settings by match length.** Fixtures of 20 overs or fewer and fixtures over 20 overs get independent pacing and scoring settings.
- **First-innings acceleration by phase.** Corrects the first-innings score sign so the decision uses the batting team's runs. Four configurable innings phases each have their own run-rate target. Only the active phase can trigger acceleration, and the shipped settings remove the halfway restriction.
- **Chase acceleration by required rate.** Each match-length group has a configurable second-innings threshold. The native late-innings acceleration trigger also applies.
- **Scoring chances and boundary mix.** Each group has its own scoring-opportunity setting and separate boundary chances and four-versus-six splits for Aggressive, Moderate and Defensive batting.
- **Scoring during acceleration.** Accelerated deliveries use the configured Aggressive boundary cutoff and four-versus-six split. Each match-length group can scale the accelerated run distribution. A separate, shared divisor controls the scoring-opportunity calculation during acceleration.

The autoplay settings apply when Cricket 07 generates deliveries statistically. Live CPU intent uses the game's phase tables through the two fixes above.

## Download and install

Download `Cricket07CPUGameplay-v1.3.zip` from this repository's **Releases**. It contains `Cricket07CPUGameplay.asi` and the shipped `Cricket07CPUGameplay.ini`.

1. Close Cricket 07 and open the folder that contains `Cricket07.exe`.
2. Keep your existing ASI loader if it supports `InitializeASI`. For a fresh setup, put the 32-bit `ddraw.dll` beside `Cricket07.exe`. [Ultimate ASI Loader releases](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest)
3. Extract the ASI and INI into the game folder. If you're updating, back up your existing INI and keep one active copy of the ASI.
4. Launch the game. Look for `INITIALIZATION SUCCESS` in `Cricket07CPUGameplay.log` beside the plugin.

To uninstall, close the game and remove `Cricket07CPUGameplay.asi` and `Cricket07CPUGameplay.ini`.

## Compatibility and verification

The reference Windows x86 build of `Cricket07.exe` has the following SHA-256.

```text
d776dba0cc506b968f7d228e036cf42aeb4abe45a8d1ad0d7226cdebf91553a2
```

Run `Get-FileHash -LiteralPath .\Cricket07.exe -Algorithm SHA256` from the game folder to identify your build. The hash is diagnostic. The plugin applies its changes only after finding the statistical delivery routine and matching the instruction signatures required by the enabled fixes. If you see `NOT APPLIED`, include the log and executable hash when reporting the issue.

**Cricket07FieldingFixes 1.24** is optional. Both plugins applied successfully in the same game session on the reference build. FieldingFixes handles fielding reactions, catches, keeper behaviour, running between wickets, LBW and uneven bounce through its own settings.

## INI reference

Edit `Cricket07CPUGameplay.ini` beside the ASI while the game is closed, then restart Cricket 07. The tables show the values in the release INI. Missing entries use built-in defaults, which differ for some pacing and scoring settings. Keep the shipped INI as your starting point.

### Global settings

| Section | Key | Shipped | Accepted | Effect |
| --- | --- | ---: | --- | --- |
| `[CPUPacing]` | `FixChaseRunRate` | `1` | `0` or `1` | `1` enables both live intent fixes. `0` restores both stock calculations. |
| `[Acceleration]` | `RemoveHalfwayGate` | `1` | `0` or `1` | `1` allows autoplay acceleration before halfway. `0` retains the native halfway restriction. |
| `[Acceleration]` | `AccelerationQDivisor` | `1` | Integer `1–32767` | Divides the intermediate integer `q` in the scoring-opportunity calculation during acceleration. `1` leaves `q` as it is. |

### First-innings autoplay acceleration

Use `[TwentyOversFirstInningsRunrate]` for matches of 20 overs or fewer and `[FiftyOversFirstInningsRunrate]` for matches over 20 overs. Prefix each key in the table with the corresponding `TwentyOvers` or `FiftyOvers`. For example, the short-format section contains `TwentyOversPhase1Percent`.

| Key suffix | TwentyOvers | FiftyOvers | Accepted | Effect |
| --- | ---: | ---: | --- | --- |
| `Phase1Percent` | `30` | `20` | `0–100` | Exclusive end of phase 1. |
| `Phase1RunRate` | `9` | `6` | `0–1000` | Runs-per-over threshold for phase 1. |
| `Phase2Percent` | `60` | `50` | `0–100` | Exclusive end of phase 2. |
| `Phase2RunRate` | `8` | `5` | `0–1000` | Runs-per-over threshold for phase 2. |
| `Phase3Percent` | `80` | `80` | `0–100` | Exclusive end of phase 3. |
| `Phase3RunRate` | `9` | `5` | `0–1000` | Runs-per-over threshold for phase 3. |
| `Phase4Percent` | `100` | `100` | `0–100` | Exclusive end of phase 4. |
| `Phase4RunRate` | `10` | `6` | `0–1000` | Runs-per-over threshold for phase 4. |

Percentages and run-rate thresholds accept decimals. List phase ends in ascending order. Phase 1 starts at 0%, and each subsequent phase includes the previous phase's end. Progress uses legal balls bowled out of the allotted balls. The batting rate is runs divided by completed overs with the fraction dropped. Before the first completed over, it is treated as zero. Acceleration requires a batting rate strictly below the active phase's threshold. At or beyond the final phase end, this rule stops requesting acceleration.

### Second-innings autoplay acceleration

`RunrateThreshold` accepts an integer from `0` to `127`. The chase-rate trigger requires the truncated runs per over needed to be strictly above the threshold. The native late-innings trigger still applies.

| Section | Shipped `RunrateThreshold` | First truncated rate that triggers acceleration |
| --- | ---: | ---: |
| `[TwentyOversSecondInnings]` | `10` | `11` |
| `[FiftyOversSecondInnings]` | `9` | `10` |

### Autoplay scoring

Use `[TwentyOversScoring]` or `[FiftyOversScoring]`, with the matching format prefix on each key. For example, `FiftyOversAggressiveSixPercent` is the long-format Aggressive setting.

| Key suffix | TwentyOvers | FiftyOvers | Accepted | Effect |
| --- | ---: | ---: | --- | --- |
| `ScoringOpportunity` | `55` | `36` | Integer `1–100` | Requested scoring-opportunity percentage. |
| `AggressiveBoundaryPercent` | `36` | `30` | `0–100` | Aggressive boundary cutoff percentage, also used during acceleration. |
| `ModerateBoundaryPercent` | `27` | `22` | `0–100` | Moderate boundary cutoff percentage. |
| `DefensiveBoundaryPercent` | `18` | `14` | `0–100` | Defensive boundary cutoff percentage. |
| `AggressiveSixPercent` | `40` | `30` | Integer `0–100` | Chance that an Aggressive boundary is a six. Also applies during acceleration. |
| `ModerateSixPercent` | `30` | `20` | Integer `0–100` | Chance that a Moderate boundary is a six. |
| `DefensiveSixPercent` | `20` | `10` | Integer `0–100` | Chance that a Defensive boundary is a six. |
| `AccelerationPercent` | `100` | `100` | Integer `0–300` | Scales the run-distribution roll during acceleration. |

- **Scoring opportunity.** The game constant `C` is `trunc(15000 / percent)` for `TwentyOvers` and `trunc(12000 / percent)` for `FiftyOvers`. The shipped values of `55` and `36` give `C=272` and `C=333`, respectively. Integer rounding in the native roll can shift the realised rate slightly.
- **Boundaries and sixes.** Boundary percentages accept decimals. The run-distribution roll starts in the range `0–499` and must be strictly below `trunc(5 × BoundaryPercent)`. The native outcome logic can still yield one or three runs after that cutoff passes. Once the delivery reaches the four-or-six branch, `SixPercent` is the percentage chance of six, with four as the other outcome.
- **Acceleration.** The plugin changes the run-distribution roll `t` to `trunc(t × 100 / (100 + AccelerationPercent))`. Values `0`, `100`, `200` and `300` leave `t` as it is, halve it, divide it by three and quarter it, respectively. Those settings give roughly 1×, 2×, 3× and 4× the chance of passing the same cutoff, capped at 100%. At `0`, the Aggressive override and other acceleration effects still apply. Older INIs can drop `RunDistributionDivisor`, which has been replaced by the two format-specific `AccelerationPercent` keys.

## Build from source

Use Windows PowerShell or PowerShell 7, Zig 0.15.2, and a local game folder containing the reference `Cricket07.exe`. The supplied `build.ps1` targets 32-bit Windows (`x86-windows-gnu`) and runs the native test suite by default. Extract the Zig build for your Windows architecture. [Zig downloads](https://ziglang.org/download/)

Run the following command from the repository root with your Zig and game paths.

```powershell
.\build.ps1 -Zig 'C:\Tools\zig-x86_64-windows-0.15.2\zig.exe' -GameDirectory 'C:\Games\Cricket07'
```

If `zig.exe` is on `PATH`, you can omit `-Zig`. The ASI and INI are written to `dist\`. The tests check pacing, the scoring helpers and the runtime hooks using a private mapping of `Cricket07.exe`. `-SkipTests` compiles without running them and still requires the game path because the script hashes the executable before and after the build.

Add `-Install` with the game closed to copy the build into the given game directory. The installer backs up existing plugin files and preserves existing INI values. It removes the obsolete `RunDistributionDivisor` entry and adds the live pacing switch if it is missing.
