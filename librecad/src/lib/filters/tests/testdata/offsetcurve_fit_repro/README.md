# Mixed control and fit point SPLINE witness

`mixed-quadratic-control-fit.dxf` is a compact degree-2 SPLINE whose raw
control net and ordered fit points describe the same file curve. It pins the
current mixed-input import behavior: `RS_FilterDXFRW` receives the four
controls, seven knots and five fit points, then the application imports the
entity as fit-driven `LC_SplinePoints` with five generated controls. The
application curve does not match the control-net curve.

## Fixture identity

| Field | Value |
| --- | --- |
| SHA-256 | `5d4a6ded4e2fb478f107f1fd3883b0c299159d075637a1ceb0fbcab3447ab869` |
| Size | 386 bytes |
| Degree | 2 |
| Raw controls | `(0,0)`, `(2,8)`, `(8,-1)`, `(10,0)` |
| Knots | `[0,0,0,0.5,1,1,1]` |
| Fit parameters | `[0,0.2,0.4,0.8,1]` |
| Fit tolerance | `1e-10` |

The five fit points were evaluated independently from the raw net using the
de Boor algorithm; they agree with the raw curve to binary64 rounding.
`lc_offset_fit_source_characterization_tests.cpp` verifies the input hash and
raw fields, recomputes those fit points with a test-local homogeneous de Boor
evaluator, and measures the imported entity against that independently
evaluated file curve. Its lower bound is deliberately coarse so normal
platform-level floating-point variation does not change the characterization.

## Recorded current behavior

The exact-head Linux ARM64 Release probe used code SHA
`66005d601821f9a84289508d8ffbf0550f10d39f` and library archive SHA-256
`fe2fac12be900291d940c9b8bc001d962547694304936a9bd40f8eb31365eab7`.
The imported fit-driven curve had five fit points and five regenerated controls.
An independent 20,001-point de Boor sample and 4,001 imported-curve jet samples
produced directed sampled nearest-polyline distances of:

| Direction | Maximum sampled distance | Witness point |
| --- | ---: | --- |
| Imported curve to file control-net curve | `0.6153784861735268` | `(5.643804760975247, 3.645673818627893)` |
| File control-net curve to imported curve | `0.615379536484223` | `(5.13568471, 3.2985340950000004)` |

These are sampled distances, not a continuous Hausdorff bound. The probe's
unchanged DXF export SHA-256 was
`9989696a9eb4baa6bd683c4831759eca678b4da736060a55324449a0e301b4f3`; it wrote
zero controls, five fit points and zero knots. The end-to-end export regression
belongs to the following A2.b packet.

Run the focused characterization from a configured build with:

```sh
./librecad_offset_fit_source_characterization_tests \
  "[dxf][filter][spline][fit-points][mixed-control-fit][characterization]" \
  --reporter compact
```
