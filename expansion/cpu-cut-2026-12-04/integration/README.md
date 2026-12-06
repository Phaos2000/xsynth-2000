# CPU cuts on the integration tree

- `CpuCutGoldenInteg.cpp`: exactness oracle for the integration parameter layout (380 cases per
  distortion mode: 57 route destinations x 3 sources x 2 amounts, 13 sources to cutoff, 24 mixed
  12-route patches, no route). Build with `../cloud/build.sh <port> CpuCutGoldenInteg.cpp <exe>`
  (copy `../cloud/support` beside it, see build.sh).
- `apply-cuts-7-8.py <port dir>`: cuts 7 (band-choice memo) and 8 (vector filter state); keeps CRLF.
- `cuts-4-7-8.patch`: cuts 4 (no-route fast path, `../work/apply-ctrl0-edit.js`), 7 and 8 against
  integration f3f7934. 380/380 identical in modes 6 and 2.
