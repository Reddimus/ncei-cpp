# Releasing

Pushing a signed `vX.Y.Z` tag triggers `.github/workflows/release.yml`, which
verifies the tag matches `CMakeLists.txt` `PROJECT_VERSION`, extracts release
notes from the matching `## [X.Y.Z]` section of `CHANGELOG.md`, and publishes
the GitHub Release.

## Pre-release competitive quality bar

Right before cutting a new release, benchmark the release candidate against the
strongest real-world C++ NOAA/NCEI climate-data clients and HTTP SDKs. The
release target is **top 2 in every applicable category**, backed by
reproducible evidence:

- **Features:** CDO and Data Service endpoint coverage, pagination, token-bucket
  rate limiting (per-second and UTC daily budgets), URL encoding, and date
  validation contracts.
- **Testing:** deterministic offline unit, JSON-parsing, rate-limiter, hook, and
  consumer tests across Linux, macOS, and Windows without redundant bloat.
- **Documentation:** accurate, concise `README.md`, `CONTRIBUTING.md`,
  `CHANGELOG.md`, dependency/compiler floors, and examples.
- **Visual aids:** use images, videos, GIFs, SVGs, and Mermaid diagrams
  wherever they clarify architecture, request/rate-limit flows, or workflows as
  much as reasonably possible.
- **Time/space complexity and performance:** measured bounded JSON parsing,
  caching, memory footprint, and request throughput/latency under realistic
  datasets.
- **UI/UX, animations, and visual fidelity** *(where applicable to rendered
  docs or CLI/example output)*: clear hierarchy, scannable layout, and readable
  presentation.
- **User and contributor friendliness:** clear onboarding for both
  non-technical evaluators (supported data services, token requirements, quick
  start) and developers/contributors (build/test/lint/hook tests, clean module
  boundaries).
- **System design and architecture:** clean core/HTTP/models/CDO/Data Service
  layering, private Glaze boundary, and explicit synchronization guarantees.
- **Repository leanness and density:** high delivered value per line relative to
  total standing across the other categories—keep documentation, comments, and
  tests as short as reasonably possible without dropping real clarity or
  coverage.

Before every release, actively look for **new categories** relevant to climate
and weather SDKs and refresh the list of **competitors and reference examples**
so blind spots do not accumulate across releases.

## Release checklist

1. Run local tests, lint, hook tests (`python3 tools/test_install_hooks.py`),
   and Markdown lint (`npx --yes markdownlint-cli2 "**/*.md"`).
2. Confirm `CMakeLists.txt` `PROJECT_VERSION` matches `X.Y.Z` and
   `CHANGELOG.md` contains a populated `## [X.Y.Z]` section.
3. Merge passing PRs to the default branch and confirm CI passes across Linux,
   macOS, and Windows.
4. Push a signed `vX.Y.Z` tag and verify `.github/workflows/release.yml`
   publishes the GitHub Release cleanly.
5. Compute the released source tarball `sha256` / `SHA512` and update
   `Formula/ncei-cpp.rb`, `ports/ncei-cpp/portfile.cmake`, and
   `versions/n-/ncei-cpp.json` (`git-tree`) in a follow-up PR.
