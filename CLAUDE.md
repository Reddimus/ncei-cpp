# Development

Run make build, make test, make lint, and make consumers. make debug uses
build-debug; sanitizers require -DNCEI_ENABLE_SANITIZERS=ON. make bench is
offline. python3 tools/test_install_hooks.py verifies custom-hook preservation.

C++23, namespace ncei, tabs, 100 columns. Use explicit local types except
iterators, structured bindings, and lambda closures.

Layers: core, HTTP, models, CDO/Data Service clients, ncei::ncei umbrella.
Glaze 9 is private. Use src/json.hpp for complete bounded JSON; null scalar
fields retain defaults. Successful reads replace previous model outputs.

CDO uses a token header, one-based pagination, five requests/second and
10,000/day per token. Every retry consumes both budgets. UTC daily counters
cover this limiter only. Data Service needs no token. Encode opaque URL
components with src/url.hpp; keep CSV separators outside encoded items.

Clients need external synchronization; caches and token buckets are thread-safe.
Date helpers validate input and may throw; get_data_all converts invalid dates
to Result errors. Raw PDF/NetCDF download does not imply decoding support.

See README for dependency/compiler floors. CI builds/tests Linux, macOS,
and Windows. Merge passing PRs before signed version tags trigger releases.

## Pre-release council

Right before creating a new release (or when running the `council` skill),
evaluate the frozen candidate against every applicable category in
[RELEASING.md](RELEASING.md) (plus newly identified categories) and benchmark it
against real-world peer weather/climate C++ SDKs using frozen, reproducible
evidence.

- **Panel and effort:** Use two independent read-only judges—the current model
  and a model from another family (falling back to the same family one tier down
  if unavailable). Run at `medium` effort until top 2 in every applicable
  category is reached, then re-verify with both judges at `xhigh`.
- **Attribution and privacy:** Keep council briefs, evidence bundles, and
  verdicts private (outside Git). Do not add council score tables, model names,
  or tool attribution to commit messages, pull requests, or repository files
  (this overrides the `council` skill's default PR score table).
