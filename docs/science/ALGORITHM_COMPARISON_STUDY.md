# Comparison of seven algorithms for MatsyaAI, and why XGBoost is used

## Result

**All seven algorithms predict about equally well.** On 2024, a year none of them had seen, their scores lie between 0.538 and 0.545, and no difference from XGBoost is larger than chance could explain. XGBoost has the fourth highest average, 0.003 behind Random Forest.

**XGBoost is chosen because it gives this accuracy at the lowest running cost:**

1. **Fastest answers.** 0.5 ms for one day over all 97 areas. Random Forest needs 96 ms.
2. **Quick and cheap to retrain.** 3.3 s on an ordinary processor. The networks took 14 to 60 s on a graphics card.
3. **Small.** 0.36 MB, against 55 MB for Random Forest.
4. **Keeps working when satellite data is missing.** It loses 0.003, while CNN loses 0.055 and ConvLSTM 0.108. This matters because same-day chlorophyll is already missing for about 9 cases in 10.
5. **Already in the system.** The server, the saved models and the tests use it. No alternative is accurate enough to justify replacing it.

LightGBM is an equally good choice. It trains faster (1.5 s), is slightly smaller, and has the same accuracy. Only reason 5 really separates them; XGBoost's other advantages over it are too small to matter in use.

## What is predicted

Whether an area will have **more than 1 hour of apparent fishing the next day**. An area is a 0.25 degree square (about 27 km), and there are 97 of them along Maharashtra. "Apparent fishing" comes from vessel tracking (Global Fishing Watch). It shows where tracked boats fish, not where fish are, and small boats without a transmitter are missing.

## How the comparison was made fair

| Rule | Detail |
|---|---|
| Same data | 175,764 real area-days, 15 January 2020 to 30 December 2024 |
| Split by time | Training to 17 March 2023, validation to 31 December 2023, test on 2024 |
| Same inputs | 49: recent fishing here and nearby, sea temperature, chlorophyll, waves, wind, current, depth, position, calendar |
| Same effort | 15 configurations each, the best chosen on validation, then 5 runs with different random seeds |
| Test year used once | Settings, stopping point, calibration and threshold all come from validation |
| Main score | PR-AUC: how well active areas are ranked above inactive ones. Only 6.1 % of the test cases are active, so plain accuracy would mislead: always answering "no" would be 94 % right |
| Chance | Weeks of 2024 resampled 2,000 times. A difference counts only if its 95 % range excludes zero |

These rules were set before any result was seen.

## The seven algorithms

| Algorithm | How it works | What it was given here |
|---|---|---|
| Random Forest | Averages many independent decision trees | 49 inputs of one area and day |
| XGBoost | Builds trees one after another, each correcting the last | The same |
| LightGBM | As XGBoost, but grows the most useful branch first | The same |
| CatBoost | As XGBoost, with symmetric trees and ordered training | The same |
| CNN | Learns patterns on a map | That day's 19 x 8 map of every input |
| LSTM | Learns from a sequence | The last 14 days of one area |
| ConvLSTM | Learns from a sequence of maps | The last 14 daily maps |

The networks worked on these maps of prepared inputs, not on raw satellite pictures, which the project does not store.

## Accuracy on 2024

![PR-AUC of each algorithm](../../ml/comparison/results/accuracy.png)

| Algorithm | PR-AUC (2024) | 95 % range | Difference from XGBoost (95 % range) | ROC-AUC | F1 | Precision | Recall | Brier | ECE | Right in the top 10 |
|---|---|---|---|---|---|---|---|---|---|---|
| Random Forest | 0.5453 ± 0.0008 | 0.480 - 0.597 | +0.0033 (-0.0028 to +0.0090) | 0.9254 | 0.5243 | 0.4581 | 0.6136 | 0.0386 | 0.0057 | 0.3083 |
| CNN | 0.5439 ± 0.0038 | 0.479 - 0.597 | +0.0019 (-0.0064 to +0.0098) | 0.9253 | 0.5311 | 0.4988 | 0.5689 | 0.0386 | 0.0040 | 0.3068 |
| ConvLSTM | 0.5424 ± 0.0014 | 0.477 - 0.596 | +0.0004 (-0.0073 to +0.0077) | 0.9254 | 0.5320 | 0.4880 | 0.5850 | 0.0386 | 0.0058 | 0.3077 |
| XGBoost | 0.5419 ± 0.0019 | 0.476 - 0.595 | - | 0.9240 | 0.5278 | 0.4896 | 0.5739 | 0.0388 | 0.0065 | 0.3079 |
| CatBoost | 0.5417 ± 0.0021 | 0.476 - 0.594 | -0.0002 (-0.0044 to +0.0039) | 0.9252 | 0.5279 | 0.4773 | 0.5911 | 0.0386 | 0.0042 | 0.3074 |
| LightGBM | 0.5412 ± 0.0012 | 0.474 - 0.596 | -0.0007 (-0.0055 to +0.0034) | 0.9243 | 0.5301 | 0.5039 | 0.5601 | 0.0388 | 0.0063 | 0.3047 |
| LSTM | 0.5378 ± 0.0048 | 0.470 - 0.593 | -0.0041 (-0.0108 to +0.0027) | 0.9203 | 0.5291 | 0.5031 | 0.5582 | 0.0389 | 0.0047 | 0.3041 |
| *Same as today* | 0.4160 | 0.352 - 0.469 | -0.1259 (-0.1356 to -0.1160) | 0.7642 | 0.5129 | 0.5098 | 0.5159 | 0.0433 | 0.0104 | 0.2926 |
| *7-day average* | 0.3815 | 0.314 - 0.440 | -0.1604 (-0.1918 to -0.1264) | 0.8509 | 0.4300 | 0.3236 | 0.6406 | 0.0471 | 0.0123 | 0.2652 |
| *XGBoost, project settings* | 0.5457 | 0.479 - 0.598 | +0.0038 (-0.0025 to +0.0099) | 0.9250 | 0.5274 | 0.4803 | 0.5848 | 0.0386 | 0.0045 | 0.3049 |

*"±" is the spread over the 5 runs. Brier and ECE measure how honest the probabilities are; lower is better. "Right in the top 10" is the share of each day's ten highest areas that were really active, counting days without any fishing. Rows in italics are for reference.*

![Difference from XGBoost](../../ml/comparison/results/difference.png)

- **Every algorithm clearly beats simple rules.** "The same as today" scores 0.416, so learning adds about 30 %.
- **The extra view of maps and history did not help the networks measurably.** The 49 inputs already include the past 14 days and the neighbouring areas.
- **More tuning did not help XGBoost.** The project's present settings score 0.546, the tuned ones 0.542. This is also within chance, so there is no reason to change them.

## Cost and robustness

| Algorithm | Training | On | Answer for one day, 97 areas | Size | PR-AUC without satellite data |
|---|---|---|---|---|---|
| Random Forest | 21.4 s | processor | 96.34 ms | 55.16 MB | 0.5447 |
| CNN | 13.7 s | graphics card | 0.85 ms | 0.27 MB | 0.4886 |
| ConvLSTM | 59.8 s | graphics card | 6.29 ms | 0.15 MB | 0.4340 |
| XGBoost | 3.3 s | processor | 0.50 ms | 0.36 MB | 0.5390 |
| CatBoost | 13.7 s | processor | 0.85 ms | 0.29 MB | 0.5405 |
| LightGBM | 1.5 s | processor | 0.96 ms | 0.22 MB | 0.5353 |
| LSTM | 24.9 s | graphics card | 8.01 ms | 0.90 MB | 0.5223 |

*Measured one at a time on a laptop with 12 processor threads and an RTX 3050 graphics card. Answer times are on the processor, as on the server. The last column replaces all sea temperature and chlorophyll values with "missing" in models trained with them, an extreme case.*

## Without fishing history

The same algorithms with only ocean, weather, position and calendar inputs, 3 runs each:

| Algorithm, ocean inputs only | PR-AUC (2024) | Difference from XGBoost (95 % range) |
|---|---|---|
| ConvLSTM | 0.2452 ± 0.0180 | +0.0301 (-0.0086 to +0.0717) |
| LightGBM | 0.2208 ± 0.0047 | +0.0057 (-0.0021 to +0.0157) |
| XGBoost | 0.2151 ± 0.0082 | - |
| LSTM | 0.2061 ± 0.0141 | -0.0090 (-0.0416 to +0.0245) |
| Random Forest | 0.2040 ± 0.0005 | -0.0111 (-0.0227 to +0.0041) |
| CNN | 0.1989 ± 0.0030 | -0.0163 (-0.0440 to +0.0135) |
| CatBoost | 0.1983 ± 0.0462 | -0.0168 (-0.0344 to -0.0001) |

- **Scores fall from about 0.54 to about 0.2.** Most of the skill comes from where boats fished recently, not from the ocean data.
- ConvLSTM has the highest average here, but its lead over XGBoost is not proven. It is the one worth testing again if more ocean data becomes available.
- CatBoost's result is unstable: one of its three runs scored 0.145, the others 0.224 and 0.226.
- Settings were tuned for the full inputs and reused here, so treat this table as an indication.

## Limits

- **One test year.** The ranking of seven nearly equal algorithms could change in another year.
- **A coarse, small map.** 97 areas are few for a CNN or ConvLSTM. Finer satellite pictures could favour them.
- **Gaps in the inputs.** Wave data is missing for 2020 and most of 2021. Same-day chlorophyll exists for about 10 % of cases.
- **Simplified setup.** The server's model has two stages (PR-AUC 0.544 on the same test year). Here each algorithm is used in one stage, so that only the algorithm differs.
- **Library version.** The study used XGBoost 2.0.3; the server is pinned to 3.2.0.

## Running it again

```
pip install -r ml/comparison/requirements.txt        # in a separate environment, see below
python -m ml.comparison.run tune
python -m ml.comparison.run final
python -m ml.comparison.run timing                   # with nothing else running
python -m ml.comparison.report
python -m ml.comparison.write
```

**Do not install LightGBM in the environment that trains the server's model.** `build_stage1_estimator` in `ml/models/phase4_pipeline.py` silently switches the first stage from XGBoost to LightGBM when it finds it.

Code: `ml/comparison/`. All numbers, including every configuration tried: `ml/comparison/results/`. The server's model was not changed by this study.
