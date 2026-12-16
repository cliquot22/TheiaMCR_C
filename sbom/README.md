# SBOM of the bundled components

`TheiaMCR_C.cdx.json` is the software bill of materials (CycloneDX 1.5) for the components built into the library: spdlog, the fmt library bundled with it, and the library's own code. GitHub's dependency graph cannot see code copied into `include/`, so this file is kept by hand.

**When you change the bundled code** (for example update spdlog in `include/spdlog`), change the version, `purl` and `cpe` of that component in this file in the same pull request, and update the version comment in `CMakeLists.txt` and `history.txt`.

The "CRA Security Evidence Report" workflow runs when a release is published. It checks this file against `include/spdlog/version.h` and `include/spdlog/fmt/bundled/base.h` (a mismatch is shown as a workflow warning), sets the release version and the timestamp, and attaches the result to the release as `theiaMCR_C-vX.Y.Z-sbom.cdx.json`.
