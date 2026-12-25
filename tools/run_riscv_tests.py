#!/usr/bin/env python3
"""Run the riscv-tests ISA suite against rv64vm and report pass counts.

The script fetches riscv-tests at a pinned commit (unless a checkout already
exists), builds the physical-memory (``*-p-*``) ISA tests with a RISC-V
bare-metal GCC, runs each ELF on the rv64vm CLI, and detects pass/fail through
the riscv-tests ``tohost`` convention.

    python3 tools/run_riscv_tests.py
    python3 tools/run_riscv_tests.py --groups rv64ui,rv64um,rv64ua --json out.json
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from dataclasses import asdict, dataclass
from pathlib import Path

from rv64elf import Elf, ElfError

REPO_ROOT = Path(__file__).resolve().parent.parent
RISCV_TESTS_REPO = "https://github.com/riscv-software-src/riscv-tests.git"
RISCV_TESTS_COMMIT = "d11abcf43810c3f3abcb3e033d4b7de165cd07e7"
DEFAULT_GROUPS = ["rv64ui", "rv64um", "rv64ua"]
DEFAULT_STEPS = 2_000_000
DEFAULT_TIMEOUT = 10.0


@dataclass
class TestResult:
    name: str
    group: str
    passed: bool
    reason: str = ""


def run(cmd: list[str], *, cwd: Path | None = None, capture: bool = True) -> subprocess.CompletedProcess:
    return subprocess.run(
        cmd,
        cwd=str(cwd) if cwd else None,
        check=True,
        text=True,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.PIPE if capture else None,
    )


def ensure_riscv_tests(path: Path) -> str:
    """Return the checked-out riscv-tests commit, cloning it if needed."""
    if not (path / "isa").is_dir() or not (path / "env" / "p").is_dir():
        path.parent.mkdir(parents=True, exist_ok=True)
        print(f"fetching riscv-tests @ {RISCV_TESTS_COMMIT[:8]} into {path} ...", flush=True)
        run(["git", "clone", "--depth", "1", RISCV_TESTS_REPO, str(path)], capture=False)
        try:
            run(["git", "-C", str(path), "fetch", "--depth", "1", "origin", RISCV_TESTS_COMMIT])
            run(["git", "-C", str(path), "checkout", "--detach", RISCV_TESTS_COMMIT])
        except subprocess.CalledProcessError:
            # The commit may already be the shallow tip; fall back to HEAD.
            pass
        run(["git", "-C", str(path), "submodule", "update", "--init", "--depth", "1"], capture=False)
    return run(["git", "-C", str(path), "rev-parse", "HEAD"]).stdout.strip()


def find_riscv_prefix(explicit: str | None) -> str:
    if explicit:
        return explicit if explicit.endswith("-") else explicit + "-"
    env_prefix = os.environ.get("RISCV_PREFIX")
    if env_prefix:
        return env_prefix if env_prefix.endswith("-") else env_prefix + "-"
    for prefix in ("riscv64-unknown-elf-", "riscv64-elf-", "riscv64-linux-gnu-"):
        if shutil.which(prefix + "gcc"):
            return prefix
    raise SystemExit(
        "error: no RISC-V bare-metal GCC found (tried riscv64-unknown-elf-gcc, "
        "riscv64-elf-gcc, riscv64-linux-gnu-gcc); install one or set RISCV_PREFIX"
    )


def group_tests(isa_dir: Path, group: str) -> list[tuple[str, Path]]:
    source_dir = isa_dir / group
    if not source_dir.is_dir():
        raise SystemExit(f"error: unknown riscv-tests ISA group '{group}'")
    tests = []
    for source in sorted(source_dir.glob("*.S")):
        stem = source.stem
        tests.append((f"{group}-p-{stem}", source))
    return tests


def build_tests(isa_dir: Path, prefix: str, targets: list[str], jobs: int) -> None:
    if not targets:
        return
    cmd = [
        "make",
        "-C",
        str(isa_dir),
        f"RISCV_PREFIX={prefix}",
        f"-j{jobs}",
        *targets,
    ]
    try:
        run(cmd)
    except subprocess.CalledProcessError as exc:
        sys.stderr.write(exc.stdout or "")
        sys.stderr.write(exc.stderr or "")
        raise SystemExit("error: building riscv-tests failed") from None


def tohost_address(elf_path: Path) -> int:
    try:
        elf = Elf.open(elf_path.read_bytes())
    except ElfError as exc:
        raise SystemExit(f"error: cannot parse {elf_path}: {exc}") from None
    for name, section in elf.named_sections():
        if name == ".tohost":
            if section.sh_addr == 0:
                break
            return section.sh_addr
    raise SystemExit(f"error: {elf_path} has no .tohost section")


def run_test(vm: Path, elf_path: Path, steps: int, timeout: float) -> TestResult:
    tohost = tohost_address(elf_path)
    cmd = [
        str(vm),
        str(elf_path),
        "--tohost",
        hex(tohost),
        "--steps",
        str(steps),
    ]
    try:
        proc = subprocess.run(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired:
        return TestResult(elf_path.name, "", False, f"timeout after {timeout:g}s")

    name = elf_path.name
    group = name.rsplit("-p-", 1)[0]
    if proc.returncode == 0:
        return TestResult(name, group, True)

    detail = (proc.stderr or proc.stdout or "").strip().splitlines()
    reason = detail[-1] if detail else f"exit code {proc.returncode}"
    return TestResult(name, group, False, reason)


def write_markdown(path: Path, summary: dict) -> None:
    lines = [
        "| ISA group | Passed | Total |",
        "| :--- | ---: | ---: |",
    ]
    for group in summary["groups"]:
        lines.append(f"| `{group['name']}` | {group['passed']} | {group['total']} |")
    totals = summary["totals"]
    lines.append(f"| **Total** | **{totals['passed']}** | **{totals['total']}** |")
    failures = summary["failures"]
    if failures:
        lines += ["", "Failures:", ""]
        for failure in failures:
            lines.append(f"- `{failure['name']}`: {failure['reason']}")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--riscv-tests",
        type=Path,
        default=REPO_ROOT / "target" / "riscv-tests",
        help="riscv-tests checkout (cloned at the pinned commit if missing)",
    )
    parser.add_argument(
        "--groups",
        default=",".join(DEFAULT_GROUPS),
        help=f"comma-separated ISA groups (default: {','.join(DEFAULT_GROUPS)})",
    )
    parser.add_argument("--prefix", help="RISC-V GCC prefix, e.g. riscv64-unknown-elf-")
    parser.add_argument("--vm", type=Path, default=REPO_ROOT / "target" / "release" / "riscv-vm")
    parser.add_argument("--steps", type=int, default=DEFAULT_STEPS)
    parser.add_argument("--timeout", type=float, default=DEFAULT_TIMEOUT)
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    parser.add_argument("--no-build", action="store_true", help="skip cargo build --release")
    parser.add_argument("--no-fetch", action="store_true", help="do not clone riscv-tests")
    parser.add_argument("--json", type=Path, help="write machine-readable results")
    parser.add_argument("--markdown", type=Path, help="write a Markdown results table")
    parser.add_argument("--verbose", action="store_true", help="print every test result")
    args = parser.parse_args()

    riscv_tests = args.riscv_tests.resolve()
    if args.no_fetch and not (riscv_tests / "isa").is_dir():
        raise SystemExit(f"error: {riscv_tests} is not a riscv-tests checkout")
    commit = ensure_riscv_tests(riscv_tests)
    prefix = find_riscv_prefix(args.prefix)

    if not args.no_build:
        print("building rv64vm release binary ...", flush=True)
        try:
            run(["cargo", "build", "--release", "--locked"], cwd=REPO_ROOT)
        except subprocess.CalledProcessError as exc:
            sys.stderr.write(exc.stdout or "")
            sys.stderr.write(exc.stderr or "")
            raise SystemExit("error: cargo build failed") from None
    vm = args.vm.resolve()
    if not vm.is_file():
        raise SystemExit(f"error: VM binary not found at {vm}; run without --no-build or pass --vm")

    isa_dir = riscv_tests / "isa"
    groups = [g.strip() for g in args.groups.split(",") if g.strip()]
    targets: list[str] = []
    for group in groups:
        targets.extend(name for name, _ in group_tests(isa_dir, group))

    print(f"building {len(targets)} riscv-tests ISA programs with {prefix}gcc ...", flush=True)
    build_tests(isa_dir, prefix, targets, args.jobs)

    started = time.time()
    results: list[TestResult] = []
    for target in targets:
        elf_path = isa_dir / target
        result = run_test(vm, elf_path, args.steps, args.timeout)
        results.append(result)
        if args.verbose or not result.passed:
            status = "PASS" if result.passed else f"FAIL ({result.reason})"
            print(f"  {target}: {status}", flush=True)

    group_summaries = []
    for group in groups:
        group_results = [r for r in results if r.group == group]
        passed = sum(1 for r in group_results if r.passed)
        group_summaries.append(
            {"name": f"{group}-p", "passed": passed, "total": len(group_results)}
        )

    failures = [asdict(r) for r in results if not r.passed]
    total = len(results)
    total_passed = total - len(failures)
    summary = {
        "suite": "riscv-tests",
        "commit": commit,
        "commit_short": commit[:8],
        "prefix": prefix,
        "steps": args.steps,
        "duration_seconds": round(time.time() - started, 3),
        "groups": group_summaries,
        "totals": {"passed": total_passed, "failed": len(failures), "total": total},
        "failures": failures,
    }

    print(f"\nriscv-tests @ {commit[:8]}")
    for group in group_summaries:
        print(f"  {group['name']}: {group['passed']}/{group['total']} passed")
    print(f"  TOTAL: {total_passed}/{total} passed")
    if failures:
        print("\nFailures:")
        for failure in failures:
            print(f"  {failure['name']}: {failure['reason']}")

    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(summary, indent=2) + "\n")
    if args.markdown:
        write_markdown(args.markdown, summary)
    return 0 if not failures else 1


if __name__ == "__main__":
    raise SystemExit(main())
