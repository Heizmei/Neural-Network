# Star Citizen Neural Data Analyzer

A C++ command-line intelligence and data-mining tool for **Star Citizen**. It automatically extracts and indexes game files from `Data.p4k` and uses two custom **Multi-Layer Perceptrons (MLPs)** to understand natural-language queries (in English and French), retrieve game entities, and perform head-to-head statistical comparisons.

---

## Pre-Built Executable & Pre-Trained Weights (`Build/`)

At the root of this repository, you will find the **`Build/`** folder containing:
* The compiled executable (`.exe`)
* The pre-trained neural network weight files:
  * `search_mlp.weights` (Entity Search & Ranking network)
  * `intent_mlp_v2.weights` (Query Intent Classification network)

> **Important:** If you want to use the **pre-trained neural network** right away without having to retrain it from scratch, make sure to keep or copy the **`.weights` files alongside the `.exe`** in the same directory structure. If the `.weights` files are missing, the program will automatically bootstrap default weights on first launch.

---

## Key Features

### 1. Automated Extraction & Catalog Indexing
* Synchronizes and extracts raw entity data from Star Citizen's `Data.p4k` archive using Starbreaker.
* Resolves localization keys (`global.ini`) and builds a fast lookup catalog (`raw_catalog_v3.json`) indexing **63,000+ JSON entity files**, internal names, and UUID cross-references.

### 2. Dual-MLP Neural Architecture
* **MLP #1 — Entity Search (`6 -> 8 -> 1`):** Scores and ranks candidate files by matching query tokens, exact words, file sizes, and filtering out noisy variants (paints, wrecks, AI templates, cinematic assets) unless explicitly requested.
* **MLP #2 — Intent Router (`8 -> 12 -> 5`):** Classifies the user's question across five domains (**Combat**, **Survival**, **Mobility**, **Utility**, and **General**) to dynamically extract and highlight relevant stats.

### 3. Deep Stat Extraction
Depending on the queried item and detected intent, the engine automatically follows linked files (ammo params, magazines, vehicle XML/JSON definitions, armor pieces) and computes:
* **Weapons & Ballistics:** Theoretical DPS, damage per shot / per pellet (with damage-type breakdown), fire rate (RPM), magazine capacity, projectile velocity ($m/s$), maximum range ($m$), bullet drop under gravity, aerodynamic drag, and spread.
* **Ships & Ground Vehicles:** Total hull HP and per-part HP breakdown (parsed directly from vehicle definition XML/JSON files), shield pool and regeneration rate ($HP/s$), SCM / Max Boost / Quantum speeds ($m/s$), mass ($kg$), and cargo capacity ($SCU$).
* **Armor Sets:** Automatically detects individual pieces (`Helmet`, `Core`, `Arms`, `Legs`) and aggregates the full 4-piece set averages for damage resistance multipliers/percentages, temperature tolerances ($^\circ C$), and storage capacity ($mSCU$ / $\mu SCU$).
* **Specialized Tools:**
  * *Tractor Beams / MaxLift:* Maximum liftable mass ($kg$ / tonnes), pulling force ($N$) and 1G lift equivalent, min/max range ($m$), reel speed, and break angle.
  * *Mining Lasers & Gadgets:* Min/max laser power, optimal and max range, extraction rate, instability, charge window, and resistance modifiers.

### 4. Head-to-Head Comparisons (`VS`)
Compare any **two ships, weapons, armor sets, or ship components** in a single query. The tool aligns both profiles side by side and calculates exact numerical differences (`+` / `-`), percentage gains, and identifies the better value for each metric.

---

## Terminal Usage & Interactive Commands

Once launched, type your request directly into the terminal prompt:

### Example Queries
* **Single Entity Lookup:**
  * `stats of Anvil Arrow` / `donne moi les stats du arrow`
  * `pv du gladius` / `gladius hull health`
  * `CF-337 Panther` / `dps du attrition 4`
  * `ADP armor` / `novikov`
  * `MaxLift` / `Helix mining laser`
* **Side-by-Side Comparisons:**
  * `Anvil Arrow vs Aegis Gladius`
  * `compare CF-337 and Attrition-4`
  * `comparer P4-AR et FS-9`
  * `difference dps Scorpius vs Hurricane`
  * `ADP vs Pembroke`

### Live Reinforcement Feedback (Online Training)
After every search or comparison, you can train both neural networks directly from the terminal:

| Command | Action |
| :--- | :--- |
| `oui` / `yes` / `+` | Validates the top result(s) and detected intent, reinforcing and saving both `.weights` files. |
| `non` / `no` / `-` | Penalizes the current prediction and updates the weights. |
| `0` .. `14` | *(Single search)* Selects the correct file index from the Top 15 candidates, re-displays its stats, and trains MLP #1. |
| `a0` .. `a4` | *(Comparison mode)* Replaces the **1st item** with candidate `0..4` from list #1, updates the comparison, and trains MLP #1. |
| `b0` .. `b4` | *(Comparison mode)* Replaces the **2nd item** with candidate `0..4` from list #2, updates the comparison, and trains MLP #1. |
| `exit` | Exits the application. |

---

## Building from Source

If you wish to recompile the executable yourself on Windows using **Visual Studio (MSVC)**:

1. Open the solution in **Visual Studio** and switch the configuration to **`Release` (`x64`)** (recommended for fast JSON indexing).
2. Set the C++ Language Standard to **ISO C++17 (`/std:c++17`)** or higher (*Project Properties -> General -> C++ Language Standard*).
3. Build the solution (`Ctrl + Shift + B`), or compile from the **x64 Native Tools Command Prompt**:
   ```bat
   cl /std:c++17 /O2 /EHsc /utf-8 *.cpp /Fe:Build\StarCitizenStats.exe
   ```