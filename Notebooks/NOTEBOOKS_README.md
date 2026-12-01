# Nafas Notebooks and Models

This document covers the two notebooks used to build the Nafas asthma-risk model and the model files they produce.

| File | Purpose |
|---|---|
| `Nafas.ipynb` | Data preparation: merges three Kaggle asthma datasets into the Nafas schema, fills in wristband features, and balances the classes |
| `train1.ipynb` | Model training: tunes and evaluates a Random Forest and an XGBoost classifier on `Nafas_CTGAN_MultiClass.csv` and saves them |
| `Nafas_RF_MultiClass_v2.joblib` | Random Forest, **the production model** loaded by `app.py` |
| `Nafas_XGB_MultiClass_v2.joblib` | XGBoost, kept as a fallback/baseline |

See `README.md` for the inference service and `DATASET_README.md` for the data files.

## Pipeline overview

```
1st.csv + 2nd.csv + 3rd.csv
        │   Nafas.ipynb
        ▼
Nafas_v1.csv  ──►  Nafas_11k_Balanced.csv   (binary: asthma / no asthma)
        .
        .   (3-class generation step: not in these notebooks)
        ▼
Nafas_CTGAN_MultiClass.csv   (0 normal / 1 warning / 2 attack)
        │   train1.ipynb
        ▼
Nafas_RF_MultiClass_v2.joblib  +  Nafas_XGB_MultiClass_v2.joblib
```

> **Gap in the pipeline:** `Nafas.ipynb` ends with a **binary** dataset (`Nafas_11k_Balanced.csv`). `train1.ipynb` starts from a **3-class** dataset (`Nafas_CTGAN_MultiClass.csv`). The step that creates the `warning` class and runs CTGAN is not in either notebook. Add that notebook or script to the repo so the pipeline can be reproduced.

---

## 1. `Nafas.ipynb`: data preparation

Environment: written for a SageMaker notebook. Needs `pandas` and `numpy`, plus `1st.csv`, `2nd.csv`, and `3rd.csv` in the working directory. The notebook describes these as raw Kaggle datasets.

### Steps

1. **Map columns to the Nafas schema.** Each source file is renamed and trimmed to the columns it can contribute:

   | Source | Columns kept (→ Nafas name) |
   |---|---|
   | `1st.csv` | Gender → `sex`, Age, BMI, Air_Pollution_Level → `IAQI`, Physical_Activity_Level → `activity_level`, Peak_Expiratory_Flow → `latest_pefr`, Has_Asthma → `attack_predicted` |
   | `2nd.csv` | Gender, Age, BMI, Air_Pollution_Index → `IAQV`, Dust_Exposure_Level → `VOC_index`, Oxygen_Saturation → `SpO2_percent`, Asthma → `attack_predicted` |
   | `3rd.csv` | Gender, Age, BMI, PollutionExposure → `IAQV`, DustExposure → `VOC_index`, PhysicalActivity → `activity_value`, Diagnosis → `attack_predicted` |

2. **Filter to ages 5–12** and concatenate. This leaves **1,252 real rows**: 855 from `1st.csv`, 172 from `2nd.csv`, and 225 from `3rd.csv`. Of these, 284 are asthma cases and 968 are not.
3. **Fill in the features the sources lack**, one function per feature. Each rule is applied row by row and, for most, depends on the label:

   | Feature | Rule |
   |---|---|
   | `IAQV` / `IAQI` | Keep the value if present, otherwise draw 0–100 (no asthma) or 201–300 (asthma). `IAQI` is then set from `IAQV`: ≤ 100 Excellent, ≤ 200 Moderate, else Polluted |
   | `latest_pefr` / `pefr_zone` | Fill gaps with 100–199.9 (asthma) or 320–400 (no asthma). Zone: < 200 `r`, < 320 `y`, else `g` |
   | `SpO2_percent` / `SpO2_category` | Fill gaps with 90–96.9 (asthma) or 97–100 (no asthma). Category: ≥ 97 `normal`, else `low` |
   | `activity_value` / `activity_level` | Fill gaps from the level (rest 0.95–1.05, moderate 1.2–3.0, active 3.01–5.0). Level is then set from the value; values in the 1.06–1.19 gap become `undefined` |
   | `VOC_index` | **Overwritten** for every row from `IAQI` (Polluted 101–300, Excellent 0–99.9, Moderate 80–120) |
   | `temp`, `humidity` | Generated from the label: no asthma gets 18–28 °C and 35–55 %; asthma gets a 50/50 mix of cold and dry (0–12 °C, 15–30 %) or hot and humid (30–42 °C, 65–95 %) |
   | `heart_rate` | Age-based normal range, shifted up for asthma, low SpO₂, and high activity |

4. **Save** the cleaned data as `Nafas_v1.csv`.
5. **Balance to 11,000 rows (5,500 per class).** Each class is bootstrapped with replacement (4,532 extra no-asthma rows, 5,216 extra asthma rows), and 2 % Gaussian noise is added to the continuous columns of the new rows only. The result is saved as `Nafas_11k_Balanced.csv`.

### Caveats

- **Most wristband features are simulated, not measured.** `temp`, `humidity`, `heart_rate`, and `VOC_index` are generated entirely from the label by hand-written rules, and `latest_pefr`, `SpO2_percent`, `IAQV`, and `activity_value` are filled the same way wherever the sources lack them. A model trained on them mostly learns these rules back, so high scores on this data do not show real-world accuracy.
- **Only 1,252 real rows** underlie the 11,000, and only 284 of them are asthma cases. Many of the 11,000 are bootstrap copies of the same rows with small noise.
- **The 5–12 age cutoff** means the model only suits children in that range.
- **Not reproducible as written.** `np.random` and `DataFrame.sample` are not seeded, so each run produces different data.
- **The activity thresholds differ slightly from the service.** The notebook uses rest 0.95–1.05, moderate 1.2–3.0, and active > 3.0, while `app.py` uses < 1.15, ≤ 3.0, and above. Values between 1.05 and 1.2 are `undefined` in the notebook but get a level in production.
- **Sex encoding.** The final `sex_m` column is not created in this notebook; it is produced in the later step that is missing from the repo.

---

## 2. `train1.ipynb`: model training

Environment: Google Colab (GPU runtime selected, though neither model needs it). Requires `pandas`, `numpy`, `matplotlib`, `seaborn`, `scikit-learn`, and `xgboost`. The last cell uses `google.colab.files` to download the models and will not run elsewhere.

### Method

1. **Load** `Nafas_CTGAN_MultiClass.csv` and encode the categoricals as integers:

   | Column | Mapping |
   |---|---|
   | `IAQI` | Excellent 0, Moderate 1, Polluted 2 |
   | `pefr_zone` | g 0, y 1, r 2 |
   | `activity_level` | rest 0, moderate 1, active 2 |
   | `SpO2_category` | low 0, normal 1 |

   The target is `patient_state` (0 = Normal, 1 = Warning, 2 = Attack). The remaining 15 columns are the features.
2. **Split:** stratified 80/20 train/test (`random_state=42`), giving 8,800 training rows and 2,200 test rows. Cross-validation is 5-fold stratified.
3. **Tune** each model with `RandomizedSearchCV` (50 iterations, scored by weighted F1):

   | Model | Search space |
   |---|---|
   | Random Forest (`class_weight='balanced'`) | `n_estimators` 100–300, `max_depth` 5–12, `min_samples_split` 5–20, `min_samples_leaf` 5–15, `min_impurity_decrease` 0–0.005 |
   | XGBoost (`multi:softmax`, 3 classes) | `n_estimators`, `max_depth` 3–7, `learning_rate`, `subsample`, `colsample_bytree`, `gamma`, `reg_lambda`, `min_child_weight` |

4. **Evaluate** on three views: training data (memorization check), out-of-fold cross-validation, and the held-out test set. Confusion-matrix figures are saved as PNGs.
5. **Save** both models with `joblib` into `deployment_models/`. The XGBoost model is also saved in its native JSON format (not included here).

### Best parameters

| Model | Parameters |
|---|---|
| Random Forest | `n_estimators=100`, `max_depth=12`, `min_samples_split=20`, `min_samples_leaf=5`, `min_impurity_decrease=0.0` |
| XGBoost | `n_estimators=200`, `max_depth=3`, `learning_rate=0.05`, `subsample=0.9`, `colsample_bytree=0.9`, `gamma=0.1`, `reg_lambda=5.0`, `min_child_weight=3` |

### Results

| Metric (held-out test, 2,200 rows) | Random Forest | XGBoost |
|---|---|---|
| Accuracy | 0.838 | 0.841 |
| Weighted F1 | 0.837 | 0.840 |
| Cross-validation weighted F1 | 0.829 | 0.834 |
| Training accuracy | 0.88 | 0.85 |

Per-class test F1 (Random Forest): Normal 0.88, Warning 0.86, Attack 0.77. XGBoost is almost identical (0.87 / 0.87 / 0.78). **Attack is the weakest class, with recall of 0.76 for both models.** About a quarter of attacks are missed, which matters for a safety application.

### Feature importance (top 5)

| Rank | Random Forest | XGBoost |
|---|---|---|
| 1 | `SpO2_category` (0.170) | `SpO2_category` (0.481) |
| 2 | `IAQI` (0.136) | `activity_level` (0.170) |
| 3 | `pefr_zone` (0.134) | `IAQI` (0.116) |
| 4 | `activity_level` (0.097) | `pefr_zone` (0.098) |
| 5 | `activity_value` (0.080) | `activity_value` (0.029) |

The coarse category columns outrank the raw numeric readings they supposedly come from, which fits the finding in `DATASET_README.md` that the categories were generated separately from the numbers.

### Model files

- Both models were trained on a pandas DataFrame, so they carry the 15 feature names. The Random Forest's input order is: `age, BMI, IAQI, activity_level, latest_pefr, IAQV, VOC_index, SpO2_percent, activity_value, temp, humidity, heart_rate, pefr_zone, SpO2_category, sex_m`. This matches the feature list in `app.py`.
- Classes are `[0, 1, 2]`.
- The service passes plain lists, so scikit-learn warns about missing feature names. `app.py` silences that warning.
- Load with the **same scikit-learn version** used in Colab, and `xgboost` installed for the XGBoost file. The notebook does not record versions, so pin them in `requirements.txt`.

### Why Random Forest in production

The notebook calls the Random Forest "your chosen production model", but XGBoost scores slightly higher on test and shows a smaller gap between training and validation. The two are within noise of each other, so the choice is reasonable (and simpler to deploy, since `app.py` needs no `xgboost`), but it is worth documenting the reason.

## Reproducing the results

```bash
pip install pandas numpy matplotlib seaborn scikit-learn xgboost joblib
```

1. Run `Nafas.ipynb` with the three source CSVs in the same folder.
2. Run the (missing) 3-class generation step to produce `Nafas_CTGAN_MultiClass.csv`.
3. Run `train1.ipynb`. Remove or skip the final `google.colab` cell outside Colab.

Training takes a few minutes on CPU. The split and search are seeded (`random_state=42`), but the data preparation is not, so results will differ slightly if you regenerate the data.

## Known issues to address

1. **Missing 3-class generation step** (see the gap above).
2. **Training/serving mismatch.** `Nafas.ipynb` derives categories from numeric thresholds, matching `app.py`, but `Nafas_CTGAN_MultiClass.csv` does not follow them, and the model is trained on that file. At inference the service computes categories by threshold, so inputs may not resemble the training data.
3. **Synthetic-on-synthetic evaluation.** The test split comes from the same generated file as the training rows, so 84 % accuracy is not an estimate of performance on real wristband data.
4. **Unseeded data generation** and **no pinned library versions.**
5. **Attack recall of 0.76.** Consider tuning for recall on the attack class, or lowering the alert threshold, before using this to alert caregivers.
