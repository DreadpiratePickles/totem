"""think2watch: sEMG -> gesture -> word/command -> watch, through a System-1/System-2 decision engine.

Pipeline (all stages are swappable):

    SampleSource  ->  SegmentDetector  ->  segment_features  ->  GestureClassifier
        (sim/csv/serial/bridge)  (burst on/off)   (7 TD + 4 shape)   (sklearn, p(gesture))
                                                                          |
                                                                          v
    FerrumBridge  <-  DecisionEngine  <-  System1Backend (argmax | Laya) + System2 (LLM, optional)
      (watch)        (sequence decoder, execute / confirm / reject thresholds)
"""

__version__ = "0.1.0"
