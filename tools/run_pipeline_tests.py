#!/usr/bin/env python3
"""Run the canonical pipeline regression suites in this plugin repository.

The suites come from miyako/4d-plugin-template. A few of them assert properties of the
canonical source repository itself and cannot hold in a plugin repository that carries
the canonical sources; those are excluded here, by exact test id, with the reason.
"""

import concurrent.futures
import os
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

CANONICAL_REPOSITORY_ONLY = {
    # Asserts that .github/workflows holds only canonical-checks.yml; a plugin repository
    # also holds its generated Bump version / Build and Test / Build workflows.
    "test_pipeline_generation.PipelineGenerationTests.test_exactly_three_inert_canonical_workflows":
        "plugin repository holds generated workflows",
    # Prepare the separate example delivery from a commit that exists only in the
    # canonical repository's history.
    "test_example_update.ExampleUpdateTests.test_existing_output_is_never_overwritten":
        "needs canonical example commit f8e20f05",
    "test_example_update.ExampleUpdateTests.test_real_example_preserves_methods_manifest_and_header":
        "needs canonical example commit f8e20f05",
}


def filtered(suite):
    for test in suite:
        if isinstance(test, unittest.TestSuite):
            yield from filtered(test)
        elif test.id() in CANONICAL_REPOSITORY_ONLY:
            print(f"excluded {test.id()}: {CANONICAL_REPOSITORY_ONLY[test.id()]}")
        else:
            yield test


def groups(tests):
    """One group per class, so that classes can run in processes of their own."""
    found = {}
    for test in tests:
        found.setdefault(test.id().rsplit(".", 1)[0], []).append(test.id())
    return found


def main():
    if len(sys.argv) > 1:                  # a worker: the tests to run, by id
        sys.path.insert(0, str(ROOT / "scripts/tests"))
        result = unittest.TextTestRunner(verbosity=1).run(unittest.defaultTestLoader.loadTestsFromNames(sys.argv[1:]))
        sys.exit(0 if result.wasSuccessful() else 1)
    suite = unittest.defaultTestLoader.discover(str(ROOT / "scripts/tests"), pattern="test_*.py",
                                                top_level_dir=str(ROOT / "scripts/tests"))
    failed = total = 0
    # Large classes are split too: each test makes its own temporary folder.
    parts = [ids[i:i + 12] for ids in groups(filtered(suite)).values() for i in range(0, len(ids), 12)]
    with concurrent.futures.ThreadPoolExecutor(max(2, (os.cpu_count() or 4) // 2)) as pool:
        for ids, r in zip(parts, pool.map(lambda ids: subprocess.run([sys.executable, __file__, *ids], capture_output=True, text=True), parts)):
            total += len(ids)
            if r.returncode:
                failed += 1
                print(r.stdout + r.stderr)
    print(f"{total} tests, {failed} of {len(parts)} groups failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
