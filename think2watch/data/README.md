# Data layout

```
data/raw/<label>/000.csv            one detected burst, DC-removed ADC counts
data/raw/<label>/session_*_raw.csv  the whole recording session, raw ADC counts (for reprocessing)
```

CSV format (same shape your lab guide used, extended to N channels):

```
# fs=1000 n_channels=1 label=fist duration_ms=412.0 dc=2047.3
t_ms,ch0
0.000,12.000
1.000,-9.000
...
```

The first line is optional metadata (`key=value` pairs). `t_ms` is relative to the start of the file.
Add `ch1 ... chN` columns for more sensors; nothing else changes.
