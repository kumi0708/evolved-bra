# evolved-bra

[日本語](README.md)　｜　**English**

How does changing a bra pattern affect motion and pressure? This project simulates soft tissue and fabric on an NVIDIA GPU, searches for patterns using evolutionary optimization, and replays two simulations side by side in Three.js.

[![Standard and Evolved sports designs at the same running phase](docs/images/viewer.png)](https://kumi0708.github.io/evolved-bra/)

**[Open the viewer](https://kumi0708.github.io/evolved-bra/)** · [UE5 clip](Unreal/Runner.mp4) · [Compare B and J](https://kumi0708.github.io/evolved-bra/?cup=J) · [Original article by Yu-muimi](https://yu.muimiapps.com/writing/evolved-bra) · [Upstream repository](https://github.com/Yu-muimi/evolved-bra)

## Using the viewer

The interface is in Japanese. Pick a design and a cup on each side. Set the same cup to compare patterns, or the same pattern to compare body shapes. Drag the bottom slider to inspect a shared point in the motion cycle. The motion menu lists the intersection of the two available datasets.

| Control | Meaning |
|---|---|
| ブラなし / スポブラ / 普通のブラ | Unsupported / sports / regular |
| 立体表示 / 硬さ解析 | Shaded view / material stiffness |
| 正面 / 側面 / 背面 | Front / side / back |
| 歩く / 階段を上る / 階段を下りる | Walk / climb stairs / descend stairs |
| 走る / 速く走る / ジャンプ | Run / fast run / jump |
| FEM / 補間 | Independently simulated size / interpolated slider position |
| 原記事と結果 | Published results and link to the original article |

![Rear view of the fabric mesh and strap layout](docs/images/stiffness.png)

The rear view shows where the band and straps carry different materials. Blue indicates a lower elastic modulus and red a higher one, in MPa. Shoulder contact pressure appears separately in kPa. Skin shading, fine wrinkles and visual strap adjustments do not enter the solver.

## What this fork adds

The original small, medium and large models correspond approximately to AA, A and B for this torso. The fork adds eight geometries from C through J. Each keeps the B attachment width and varies forward projection from 57.6 to 127.3 mm. Density and material parameters stay fixed. Changing the volume changes the mass. Each geometry has its own unsupported reference, fabric fit and contact simulation.

[Cup labels](cup_labels.py) use the difference between the maximum standing bust circumference and an underbust of about 84.5 cm. Cross sections are approximated by convex hulls. We use the nearest [Japanese size chart](https://www.wacoal.jp/advice/contents/post-15.html) center through I and extend the spacing by 2.5 cm for J. These are modeling assumptions. The added geometries have no wearer validation and cannot predict commercial fit.

The 11 cup selections load FEM data directly. The other 127 slider positions blend neighboring sizes at a matching phase. [volume.js](web/volume.js) maps band vertices by row and strap vertices by position along the strap. AA and A ship with running only. Each size's `moves/index.json` lists the available design and motion pairs.

![Running results by cup with the same evolved sports pattern](docs/images/cups.svg)

For Sports Evolved #306, the C simulation gives 54.9% less sway and 57.6% less root load, with a tightness index of 0.49 and shoulder pressure of 1.83 kPa. The J simulation gives 21.3% and 5.1% reductions, 0.66 tightness and 2.74 kPa. The baseline changes with size, so these percentages alone cannot tell you the absolute excursion in mm. Each size uses the same design parameters without retraining. Rebuild the figure with `python plot_cups.py` from the [C](web/data/c/moves/sports_evolved-run.json) through [J](web/data/j/moves/sports_evolved-run.json) exports.

### Where is the fabric stiff?

![Oblique view of the two fabric meshes colored by assigned modulus](docs/images/fabric-panels.svg)

Both views use the first stored running frame at 770 mL. The colors show the assigned elastic modulus of each fabric panel element. All 1,848 Standard faces use 1.676 MPa. Evolved distributes six values from 0.205 to 3.102 MPa across the mesh. Straps are modeled separately and omitted here. Contact pressure also depends on deformation during wear.

| Running at 770 mL | Sway change | Root load change | Tightness | Shoulder pressure |
|---|---:|---:|---:|---:|
| [Standard](web/data/moves/sports_standard-run.json) | −55.8% | −73.2% | 1.00 | 2.66 kPa |
| [Evolved](web/data/moves/sports_evolved-run.json) | −57.4% | −69.9% | 0.49 | 1.77 kPa |

In this run, Evolved reduced sway slightly more and had lower standing pressure. Standard reduced root load more. The root load ranking reverses when averaged over six activities.

## Original six-motion results

![The five original comparison conditions](docs/images/results.png)

| Metric | Sports Standard | Sports Evolved | Regular Standard | Regular Evolved |
|---|---:|---:|---:|---:|
| Sway change | −58% | −59% | −33% | −33% |
| Root load change | −39% | −53% | −29% | −30% |
| Tightness index | 1.00 | 0.49 | 2.32 | 0.56 |
| Shoulder pressure | 2.7 kPa | 1.8 kPa | 4.6 kPa | 2.7 kPa |
| Underwire | None | None | Steel | None |

These are [upstream simulation results](results/six_moves.json) for one asymmetric body, size B in the viewer. Motion and load changes average six activities. Tightness and pressure come from standing. Standard is a reference design. Evolved identifies selected candidates #306 and #368. The article panel preserves the original values. A replay uses the selected motion and may differ slightly after recomputation. See [reproduction notes](docs/REPRODUCE.md) and [limitations](docs/RESULTS.md) in Japanese.

![Breakdown by activity](docs/images/by_motion.png)

## From geometry to playback

```mermaid
flowchart LR
    A[Body and materials] --> C[Dressing and contact]
    B[Pattern variables] --> C
    C --> D[Five cycles on GPU]
    D --> E[Motion and forces]
    E --> F[Score and select]
    F --> B
    D --> G[Export final cycle]
    G --> H[Three.js playback]
```

1. **Geometry.** [model.py](model.py) creates a 75 × 55 × 10 grid with 35,964 hexahedra. Positive axes point left, up and forward. Internal distances are in meters. [run.py](run.py) estimates a gravity-free reference and applies gravity in stages. Garments prepared on a symmetric body are fitted to body 11, whose left side is about 13% larger. Contact and friction transfer force between fabric and skin.
2. **Integration.** [solver.py](solver.py) uses NVIDIA Warp. The motion step is 40 µs for C–F, 20 µs for G–H and 10 µs for I–J to improve numerical stability. Each activity starts from the standing state at zero velocity. The torso drives five cycles. The last cycle supplies 60 samples for displacement analysis.
3. **Sway.** [multi.measure_lr](multi.py) filters each torso-relative tip trajectory in frequency space with gain `1 / (1 + (f / 10 Hz)^4)`. The three peak-to-peak ranges in mm form a vector on each side. Divide its length by the corresponding unsupported length. The mean of one minus these ratios, in percent, is `sway`. The viewer shows a reduction with a minus sign.
4. **Root load.** Each side uses the largest skin tension across upper, lower, inner and outer sectors. Normalize by the corresponding unsupported maximum. The load ratio weights the mean side ratio and the worse side equally. The exported reduction is `100 × (1 − ratio)`.
5. **Tightness.** [score.py](score.py) averages normalized torso, side and shoulder pressures raised to the power 1.5. It adds twice the shoulder pressure excess above 4 kPa. The viewer uses a shared B Standard sports reference. This index is a design heuristic.
6. **Playback.** [export.py](export.py) retains 60 frames for F–G jumps and all H–J activities except the standard run. Other exports retain 30 frames per cycle. Each frame contains skin, fabric and straps. A binary file contains unsigned 16-bit coordinates, decoded as `−0.35 + value × 0.7 / 65535` meters. The matching JSON supplies torso motion, connectivity, material values and metrics. [viewer.js](web/viewer.js) interpolates time between frames.

## Reproduce and extend

Use a browser for the hosted viewer. Local simulation requires an NVIDIA GPU. The original setup used Windows 11 and Python 3.10. Run from the repository root.

```powershell
git clone https://github.com/kumi0708/evolved-bra.git
cd evolved-bra
python -m venv .venv
.\.venv\Scripts\Activate.ps1
python -m pip install -r requirements.txt
python serve.py
```

On Linux, activate with `source .venv/bin/activate`. Linux has not been tested here.

| Command | Purpose |
|---|---|
| `python check_article.py` | Check published design IDs and aggregate results without a GPU |
| `python test_evolve.py` | Replay candidate selection from the recorded search |
| `python test_fem.py` | Compare FEM calculations with analytical cases |
| `python test_back.py` | Check band and dressing conditions |
| `python test_cups.py` | Validate running trajectories, mesh indices and metrics without a GPU |
| `python test_cups.py c --all-moves` | Check all six C motions |
| `python export.py --size j --moves run` | Recompute J running and all four garment designs |
| `python export.py --size c` | Recompute all six C motions |
| `python export.py` | Regenerate the original size and overwrite the local results table |

Run GPU commands sequentially. Export overwrites matching files. Use a separate clone to preserve local comparisons. Runtime varies significantly with the GPU, activity and time step.

## Design search

Sports patterns have 53 variables and regular patterns have 34. The search combines promising patterns into 600 proposals and uses a Gaussian process to shortlist 12 for evaluation. The score subtracts 15 times tightness and 30 times the hard fabric fraction from the combined motion and load benefit. These weights are design choices.

```sh
python evolve.py sports
python evolve.py regular
python export.py --log runs/sports.jsonl --id 40 --name my_bra
python validate.py sports hold
```

Resume by repeating the search command. New runs go to `runs/`. Published history lives in `logs/`. Driver and GPU differences can change candidate ranking. [pick.py](pick.py) reproduces the article's design selection.

![Search score by design ID and running maximum](docs/images/search-history.svg)

Each purple dot represents one of the 377 scored entries in the [380-entry sports log](logs/sports.jsonl). The green line tracks the highest score so far. Regenerate both the fabric and search figures with `python docs/build_figures.py`.

After 32 initial designs, [each generation](evolve.py) selects five proposals with the default weights, five with varied weights and two that favor uncertain predictions. The [score](score.py) uses positive reductions in percentage points.

```text
score = 0.7 × sway reduction + 0.3 × root load reduction − 15 × tightness − 30 × hard fabric fraction
```

Design #344 scored highest. For the published comparison, [pick.py](pick.py) prefers candidates that beat baseline sway reduction by at least one percentage point, match or improve root load reduction, and lower both tightness and shoulder pressure under the search conditions. This selects #306.

## Native chest comparison in Unreal Engine 5

[Full-body running clip (MP4, 7.86 s)](docs/social/Runner-FullBody.mp4) shows an earlier full-body view with both sports designs at 770 mL.

[![Two garment meshes in the UE5 chest viewer](Unreal/Studio.png)](Unreal/Runner.mp4)

[Running clip](Unreal/Runner.mp4) · [Build and verification notes in Japanese](Unreal/README.md) · [Compute shader](Unreal/Shaders/LabFem.usf)

**Social clips (15.12 seconds, 50 fps, silent)**

| Comparison | Vertical 9:16 | Wide 16:9 | Cover |
|---|---|---|---|
| Revised · Regular Standard at 310 mL vs. Sports Evolved at 770 mL | [MP4](docs/social/EvolvedBra-310vs770-Vertical.mp4) | [MP4](docs/social/EvolvedBra-310vs770-Wide.mp4) | [JPEG](docs/social/Cover-310vs770.jpg) |
| Original · Sports Standard vs. Sports Evolved, both at 770 mL | [MP4](docs/social/EvolvedBra-UE5-Vertical.mp4) | [MP4](docs/social/EvolvedBra-UE5-Wide.mp4) | [JPEG](docs/social/Cover.jpg) |

Both clips replay simulated running. Sway changes are relative to the unsupported reference for each size. Use the original clip to compare patterns at a fixed size.

With the Python environment ready, install the UE 5.9 C++ toolchain on Windows. Run `Unreal\Start.cmd` or specify the engine directory with `.\Unreal\Launch.ps1 -Engine 'D:\Epic Games\UE_5.9'`. On first launch [prepare.py](Unreal/prepare.py) uses Warp to generate the dressed initial states. The C++ viewer supports three sizes (310, 515 and 770 mL) and five garment conditions, including the unsupported reference.

| Stage | Work per simulation step |
|---|---|
| Contact candidates | Refresh the skin spatial hash every tenth step. Nine threads share the 27 neighboring cells. |
| Tissue | Eight threads per hexahedron integrate eight Gauss points. Element pressure, viscosity and fiber tension contribute to nodal forces. |
| Garment and skin | Accumulate forces from quadrilateral membranes, springs, friction, strap sliding, back contact and skin self-contact. |
| Time integration | For each free node, update velocity from force divided by mass plus gravity, then update position with the new velocity. Prescribed nodes follow the torso. |

**Physics throughput and playback speed.** A 40 µs step requires 25,000 steps per second for real time. The existing two-model RTX 2060 benchmark measured 698 steps per second, about 2.8% of real time. The clip uses recorded playback. GPU FEM keeps the fixed step and allows normal-speed replay after computing a cycle. Run `.\Launch.ps1 -VerifyGpu` from the Unreal directory to compare against Warp and benchmark locally. The initial 20-step check only tests short-term agreement.

[Material parameters](docs/PARAMETERS.md) · [References](docs/REFERENCES.md) · [Research history](docs/HISTORY.md) · [Third-party notices](THIRD_PARTY.md) · [MIT license](LICENSE)
