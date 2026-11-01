# Route 0 — Run the neuromotor models on your Mac

Goal: watch Meta's generic models decode real sEMG into gestures, text, and wrist
angle, on your Mac, for $0. Your machine is Apple Silicon (arm64), macOS 26, with no
conda yet and only system Python 3.9, which is too old. The repo wants Python 3.12 via
conda, so step 0 installs conda.

Everything runs on CPU by design (the eval notebooks force `accelerator="cpu"` and load
the checkpoint with `map_location="cpu"`). The models are only 4–6.5M params, so CPU is
fine. The eval notebooks also auto-download the 3-user "small_subset" dataset and the
pretrained model themselves, so you do not need to run the download commands by hand.

## Step 0 — Install Miniforge (conda for Apple Silicon)

```bash
curl -L -o /tmp/Miniforge3.sh "https://github.com/conda-forge/miniforge/releases/latest/download/Miniforge3-MacOSX-arm64.sh"
```

```bash
bash /tmp/Miniforge3.sh -b -p "$HOME/miniforge3" && source "$HOME/miniforge3/bin/activate" && conda init zsh
```

Then open a new terminal tab so `conda` is on your PATH.

## Step 1 — Clone the repo

```bash
mkdir -p ~/projects && cd ~/projects && git clone https://github.com/facebookresearch/generic-neuromotor-interface.git && cd generic-neuromotor-interface
```

## Step 2 — Create the environment and install the package

```bash
conda env create -f environment.yml && conda activate neuromotor && pip install -e .
```

This pulls PyTorch 2.4.1 and friends (a few GB). The `nvidia` channel in the env file is
harmless on a Mac; nothing CUDA is requested, so you get the CPU/MPS build.

## Step 3 — Run an eval notebook (the payoff)

```bash
jupyter lab notebooks/discrete_gestures-eval.ipynb
```

In JupyterLab, Run All. The first cells download the small dataset and the pretrained
gesture model, then it decodes gestures on a held-out recording and plots the model's
output against the real gesture events. This is the whole pipeline working end to end.

The other notebooks (real filenames use a hyphen before `eval`):
- `notebooks/explore_data.ipynb` — see raw 16-channel sEMG and the labels.
- `notebooks/handwriting-eval.ipynb` — decode handwriting to text (character error rate).
- `notebooks/wrist-eval.ipynb` — decode continuous wrist angle.

Note: the README calls these `discrete_gestures_eval.ipynb` with an underscore, but the
actual files use a hyphen (`discrete_gestures-eval.ipynb`). Use the hyphen names.

## If something snags

- **conda solve is slow or fails:** Miniforge uses the fast libmamba solver by default, so
  it should be quick. If a single pinned package has no arm64 build, relax that one pin in
  `environment.yml` and re-run, or tell me the error.
- **jupyter not found:** make sure `conda activate neuromotor` succeeded; jupyterlab is in
  that env, not the base one.
- **Downloads:** the small subset is modest; the full dataset (optional, commented out in
  the notebooks) is tens of GB per task, so stay on `small_subset` for Route 0.

## What you've proven after this

The full software path, from raw sEMG to decoded intent, running locally on generic models
with no calibration. From here, Route 1 gets real signals on your own arm, and Route 3
personalizes a model to you. See `neuromotor-build-roadmap.md`.
