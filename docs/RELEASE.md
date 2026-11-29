# Release procedure

## Version policy

- One version number for the Python package, liblzr and the CLI. The source of truth
  is `LZR_LIB_VERSION_MAJOR/MINOR/PATCH` in `include/lzr.h`; `setup.py`, the Makefile,
  CMake and the extension module (`lzrans.__version__`) read it. The man page header
  (`docs/lzr.1`) is updated by hand; `tests/test_version.py` checks it.
- Semantic versioning (docs/INSTALL.md, "Versions and compatibility"). A Python-only
  fix still bumps the patch version of everything.
- Tags are `vMAJOR.MINOR.PATCH` (for example `v1.0.0`) on a commit of `main`.

## 1.0.0 plan

| Step | What | Status |
|---|---|---|
| 1 | Release tooling: wheels workflow, version 1.0.0 in the tree, LICENSE, CHANGELOG, install docs | done |
| 2 | Windows: Win32 threads, CLI file handling, MSVC + MinGW builds, Windows wheels, CLI zip and CI | done |
| 3 | Final benchmark on the release candidate (Silesia, enwik8, custom sets) | after 2 |
| 4 | Tag `v1.0.0` on main and publish to PyPI | needs the maintainer's go-ahead |

## Checklist for a release

1. `main` is green: CI (Linux, macOS, Windows MSVC and MinGW), Wheels, ClusterFuzzLite.
2. Bump the version in `include/lzr.h` and `docs/lzr.1`; add the CHANGELOG section
   with the date. Open a PR "Release X.Y.Z", merge it.
3. Check the Wheels run of that PR (or run the workflow manually on main): every
   wheel built and passed its tests, the sdist installs and passes.
4. One-time PyPI setup (first release only): on pypi.org create the project's
   trusted publisher: owner `qbit-core`, repository `lzrans`, workflow `wheels.yml`,
   environment `pypi`. In the GitHub repository settings, create the environment
   `pypi` with "Required reviewers" so every publish waits for a manual approval.
5. Tag and push:

   ```sh
   git checkout main && git pull
   git tag -a v1.0.0 -m "lzrans 1.0.0"
   git push origin v1.0.0
   ```

   The Wheels workflow builds everything again, checks the tag matches the sdist
   version, waits for the `pypi` environment approval, uploads to PyPI and creates
   a draft GitHub release with the wheels, the sdist and the Windows CLI zip attached.
6. Edit the draft release notes (copy the CHANGELOG section), publish the release.
7. Smoke test: `pip install lzrans==X.Y.Z` in a fresh virtual environment on Linux,
   macOS and Windows; `python -c "import lzrans; assert lzrans.decompress(lzrans.compress(b'x'*99)) == b'x'*99"`.

A bad upload cannot be replaced on PyPI under the same version: yank it and release
the next patch version.
