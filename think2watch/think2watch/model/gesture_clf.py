"""Gesture classifier: a scikit-learn pipeline over segment features, with save/load.

Small, fast, and inspectable on purpose. With one MyoWare channel and a few dozen examples per
gesture, logistic regression on 11 features is the right size of model; swap `kind` for "rf" or
"svm" if the confusion matrix says the boundary is non-linear. Multi-channel bands and CTC-style
sequence models (emg2qwerty) replace this class behind the same predict_proba() interface.
"""
from __future__ import annotations

from pathlib import Path

import joblib
import numpy as np
from sklearn.ensemble import RandomForestClassifier
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import confusion_matrix
from sklearn.model_selection import StratifiedKFold, cross_val_predict
from sklearn.pipeline import make_pipeline
from sklearn.preprocessing import StandardScaler
from sklearn.svm import SVC


def _estimator(kind: str):
    if kind == "logreg":
        return LogisticRegression(C=10.0, max_iter=5000)
    if kind == "rf":
        return RandomForestClassifier(n_estimators=300, random_state=0)
    if kind == "svm":
        return SVC(C=2.0, probability=True, random_state=0)
    raise ValueError(f"unknown classifier kind {kind!r} (logreg | rf | svm)")


class GestureClassifier:
    def __init__(self, classes: list[str] | None = None, kind: str = "logreg"):
        self.kind = kind
        self.classes: list[str] = list(classes) if classes else []
        self.pipe = make_pipeline(StandardScaler(), _estimator(kind))
        self.feature_names: list[str] | None = None
        self.meta: dict = {}

    def fit(self, X: np.ndarray, y) -> "GestureClassifier":
        self.pipe.fit(np.asarray(X, dtype=float), np.asarray(y))
        self.classes = [str(c) for c in self.pipe.classes_]
        return self

    def predict_proba_batch(self, X: np.ndarray) -> np.ndarray:
        return self.pipe.predict_proba(np.atleast_2d(np.asarray(X, dtype=float)))

    def predict_proba(self, x: np.ndarray) -> dict[str, float]:
        p = self.predict_proba_batch(x)[0]
        return {c: float(v) for c, v in zip(self.classes, p)}

    def predict(self, x: np.ndarray) -> str:
        probs = self.predict_proba(x)
        return max(probs, key=probs.get)

    def score(self, X: np.ndarray, y) -> float:
        return float(self.pipe.score(np.asarray(X, dtype=float), np.asarray(y)))

    def save(self, path: str | Path) -> Path:
        path = Path(path)
        path.parent.mkdir(parents=True, exist_ok=True)
        joblib.dump(
            {"kind": self.kind, "classes": self.classes, "pipe": self.pipe,
             "feature_names": self.feature_names, "meta": self.meta},
            path,
        )
        return path

    @classmethod
    def load(cls, path: str | Path) -> "GestureClassifier":
        d = joblib.load(path)
        clf = cls(d["classes"], d["kind"])
        clf.pipe = d["pipe"]
        clf.feature_names = d.get("feature_names")
        clf.meta = d.get("meta", {})
        return clf


def cross_validate(X: np.ndarray, y, kind: str = "logreg", folds: int = 5, seed: int = 0):
    """Return (accuracy, confusion_matrix, labels) from stratified k-fold cross-validation."""
    y = np.asarray(y)
    labels = sorted(set(y.tolist()))
    counts = np.bincount(np.searchsorted(labels, y))
    folds = max(2, min(folds, int(counts.min())))
    pipe = make_pipeline(StandardScaler(), _estimator(kind))
    cv = StratifiedKFold(n_splits=folds, shuffle=True, random_state=seed)
    pred = cross_val_predict(pipe, np.asarray(X, dtype=float), y, cv=cv)
    acc = float((pred == y).mean())
    return acc, confusion_matrix(y, pred, labels=labels), labels
