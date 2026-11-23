"""Побайтовое сравнение C++ и эталона на деревьях из make_trees.py — пункт 7 в docs/roadmap.md.

Пока C++ не догнал эталон по L3, задача запускается вручную с --skip l3_:
деревья l3_* намеренно расходятся, их проверяет только эталон.

    python3 testdata/compare.py --skip l3_ --cpp build/default/bin/Release/binoriq_cli \\
        --ref "reference/.venv/bin/python -m binoriq_ref" <каталог деревьев>

Каждое дерево передаётся обоим ядрам одним и тем же относительным путём из
каталога деревьев, поэтому input.path одинаковый. Сравниваются код возврата
и stdout байт в байт; stderr не сравнивается (правило 6). При кодах 0 и 1
вывод ещё проверяется по schema.json, если установлен jsonschema.

Если реализации расходятся, правым считается Python (docs/roadmap.md), а
расхождение — баг, даже если ничего не упало. Для человека оба вывода
раскладываются по строкам и печатается дифф.

Код выхода 0 — всё совпало, 1 — есть расхождения.
"""

import argparse
import difflib
import json
import os
import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SCHEMA = REPO / "docs" / "output-schema" / "schema.json"


def run(command: list[str], tree: str, cwd: Path) -> tuple[int, bytes, bytes]:
    proc = subprocess.run([*command, tree], cwd=cwd, capture_output=True, check=False)
    return proc.returncode, proc.stdout, proc.stderr


def pretty(stdout: bytes) -> list[str]:
    try:
        return json.dumps(json.loads(stdout), indent=2, ensure_ascii=False, sort_keys=True).splitlines()
    except ValueError:
        return stdout.decode("utf-8", "replace").splitlines()


def validator():
    try:
        import jsonschema
    except ImportError:
        return None
    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    return jsonschema.Draft202012Validator(schema)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cpp", required=True, help="путь к binoriq_cli")
    parser.add_argument("--ref", required=True, help="команда эталона, например 'python -m binoriq_ref'")
    parser.add_argument(
        "--skip",
        action="append",
        default=[],
        metavar="PREFIX",
        help="не сравнивать деревья с этим префиксом; можно указать несколько раз",
    )
    parser.add_argument("trees", type=Path, help="каталог, который собрал make_trees.py")
    args = parser.parse_args()

    cpp = [os.path.abspath(args.cpp)]
    ref = shlex.split(args.ref)
    # Ядра запускаются из каталога деревьев: относительный путь к программе считается от текущего
    if os.sep in ref[0]:
        ref[0] = os.path.abspath(ref[0])
    check = validator()
    if check is None:
        print("jsonschema не установлен: проверка по схеме пропущена", file=sys.stderr)

    failed = 0
    # Плюс корень, которого нет: код 2 у обоих
    trees = [
        p.name
        for p in sorted(args.trees.iterdir())
        if not any(p.name.startswith(s) for s in args.skip)
    ]
    trees.append("missing-tree")
    for tree in trees:
        cpp_rc, cpp_out, cpp_err = run(cpp, tree, args.trees)
        ref_rc, ref_out, ref_err = run(ref, tree, args.trees)

        problems = []
        if cpp_rc != ref_rc:
            problems.append(f"код возврата: C++ {cpp_rc}, Python {ref_rc}")
        if cpp_out != ref_out:
            problems.append("stdout различается")
        if ref_rc in (0, 1):
            # Код 1 без JSON бывает и у самого запуска: python -m без модуля выходит с 1
            try:
                document = json.loads(ref_out)
            except ValueError:
                problems.append(f"эталон с кодом {ref_rc} вывел не JSON")
            else:
                errors = [] if check is None else [e.message for e in check.iter_errors(document)]
                if errors:
                    problems.append("вывод не по схеме: " + "; ".join(errors[:3]))
        # Кривой вход (код 2) сравнивается так же: оба ядра молчат в stdout
        if ref_rc not in (0, 1, 2):
            problems.append(f"эталон упал (код {ref_rc}): {ref_err.decode(errors='replace')}")

        if not problems:
            print(f"ok    {tree} (код {cpp_rc}, {len(cpp_out)} байт)")
            continue

        failed += 1
        print(f"FAIL  {tree}: " + "; ".join(problems))
        diff = difflib.unified_diff(pretty(ref_out), pretty(cpp_out), "python", "c++", lineterm="")
        print("\n".join(diff))
        if cpp_err:
            print("stderr C++:\n" + cpp_err.decode(errors="replace"))
        if ref_err:
            print("stderr Python:\n" + ref_err.decode(errors="replace"))

    print(f"\n{len(trees) - failed} из {len(trees)} деревьев совпали")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
