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
* Resolves localization keys (`global.ini`) and builds a fast lookup catalog indexing **63,000+ JSON entity files**, internal names, and UUID cross-references.
* Extracts readable vehicle-definition XML with Starbreaker as well as DataCore JSON, so vehicle reports can show typed hardpoints, min/max component sizes, accepted component types, port restrictions, translated slot labels, and nested stock loadouts.

### 2. Dual-MLP Neural Architecture
* **MLP #1 — Entity Search (`6 -> 8 -> 1`):** Scores and ranks candidate files by matching query tokens, exact words, file sizes, and filtering out noisy variants (paints, wrecks, AI templates, cinematic assets) unless explicitly requested.
* **MLP #2 — Intent Router (`8 -> 12 -> 5`):** Classifies the user's question across five domains (**Combat**, **Survival**, **Mobility**, **Utility**, and **General**) to dynamically extract and highlight relevant stats.

### 3. Deep Stat Extraction
Depending on the queried item and detected intent, the engine automatically follows linked files (ammo params, magazines, vehicle XML/JSON definitions, armor pieces) and computes:
* **Weapons & Ballistics:** Per-mode damage, pellets and burst shots, theoretical DPS, damage types, fire rate (RPM), magazine capacity, projectile velocity and lifetime, explosion radius and damage, penetration, beam DPS, energy draw, range falloff and spread. Missing fields are shown as unavailable instead of being treated as zero.
* **Ships & Ground Vehicles:** Typed component ports and stock-fit names, accepted size ranges and item types, total hull HP and per-part HP breakdown, shield pool and regeneration rate ($HP/s$), SCM / Max Boost / Quantum speeds ($m/s$), mass ($kg$), and cargo capacity ($SCU$).
* **Armor Sets:** Automatically detects individual pieces (`Helmet`, `Core`, `Arms`, `Legs`) and aggregates the full 4-piece set averages for damage resistance multipliers/percentages, temperature tolerances ($^\circ C$), and storage capacity ($mSCU$ / $\mu SCU$).
* **Specialized Tools:**
  * *Tractor Beams / MaxLift:* Per-mode minimum and maximum force ($N$), range, full-strength distance, target-volume limit, maximum angle, tether-break time, and vehicle cargo-mode force/range when the record defines them. A liftable mass is not inferred from force or volume when the game data provides no direct mass value.
  * *Mining Lasers & Gadgets:* Min/max laser power, optimal and max range, extraction rate, instability, charge window, and resistance modifiers.
  * *Medical Items & Healing Beams:* MedPen and other consumable effects are resolved from the game's consumable subtype database; medical beam modes show their actual range, resource consumption, and supported treatment types. The analyzer does not treat an item's durability as player health or invent a healing amount when the game data does not provide one.
* *Other support tools:* Salvage/repair beams, fire extinguishers, melee weapons, grenades and explosives expose their own useful fields instead of generic weapon or health statistics. Shield, cooler, power, quantum drive, radar, EMP and interdiction components use type-specific sections when the extracted record contains those fields. Weapon attachments show only non-neutral combat modifiers.

### 4. Head-to-Head Comparisons (`VS`)
Compare any **two ships, weapons, armor sets, tools or ship components** in a single query. Weapons and numeric stats render in a side-by-side table with each value and its difference; component-port lists are aligned by category and displayed slot label, including size ranges, stock fit, accepted types and restrictions. Stats with incompatible units are shown side by side without a misleading numeric delta.

---

## Interface graphique

L’application s’ouvre dans une fenêtre Dear ImGui au format conversation : les requêtes et réponses restent visibles pendant la session, avec une zone de saisie en bas. Le thème reprend les tons cyan et ambre des écrans de cockpit. Saisis un objet ou une comparaison telle que `Arrow vs Gladius`. En mode comparaison, choisis un résultat pour chaque cible. Les boutons de feedback enregistrent ta correction et mettent à jour les poids des MLP.

Si Star Citizen n’est pas détecté automatiquement, une boîte de dialogue permet de sélectionner `Data.p4k`. L’extraction et l’indexation se font au démarrage et leur état apparaît dans la fenêtre.

---

## Building from Source

If you wish to recompile the executable yourself on Windows using **Visual Studio (MSVC)**:

1. Open `NeuralNetwork.slnx` in Visual Studio and choose **Release / x64**.
2. Dear ImGui 1.93.1 is included under `NeuralNetwork/ThirdParty`; the project builds its Win32 and Direct3D 11 backends directly.
3. Build with **Ctrl + Shift + B**. The project requires the Windows SDK and the MSVC C++ desktop workload.
