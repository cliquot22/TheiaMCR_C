"""Extract the code examples from docs/*.md so the build can compile them.

Usage: python check_doc_snippets.py <docs folder> <output folder>

- ```cpp blocks that contain #include or `int main(` are written as they are (snippet_N.cpp).
- Other ```cpp blocks are put in a function with `TheiaMCR::MCRControl& MCR` as its parameter.
- ```c blocks are written as C files (snippet_N.c).
- `int main(` is renamed so the examples can be built into one library.
- ```python blocks are checked for syntax here (an error stops the CMake configure step).
- A block on the line after <!-- signature --> is skipped (it only shows a declaration).

CMake (BUILD_TESTS) compiles the output folder as the doc_snippets target, so an example that no longer matches the
API fails the build.
"""
import pathlib
import re
import sys

FENCE = re.compile(r"^```(\w+)\s*$")
CPP_PRELUDE = """#include "TheiaMCR.h"
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <tuple>
"""


def blocks(path):
    """Yield (language, first line number, code, skip) for each fenced block."""
    lines = path.read_text(encoding="utf-8").splitlines()
    i = 0
    while i < len(lines):
        m = FENCE.match(lines[i])
        if not m:
            i += 1
            continue
        skip = i > 0 and lines[i - 1].strip() == "<!-- signature -->"
        start = i + 1
        j = start
        while j < len(lines) and lines[j].strip() != "```":
            j += 1
        yield m.group(1).lower(), start + 1, "\n".join(lines[start:j]) + "\n", skip
        i = j + 1


def main():
    docs = pathlib.Path(sys.argv[1])
    out = pathlib.Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    for old in out.glob("snippet_*"):
        old.unlink()
    errors = 0
    n = 0
    for md in sorted(docs.rglob("*.md")):
        rel = md.relative_to(docs).as_posix()
        for lang, line, code, skip in blocks(md):
            if skip:
                continue
            origin = f"// {rel} line {line}\n"
            if lang == "cpp":
                n += 1
                if "#include" in code or "int main(" in code:
                    text = origin + code.replace("int main(", f"int snippet_main_{n}(")
                else:
                    text = (origin + CPP_PRELUDE +
                            f"\nint snippet_{n}(TheiaMCR::MCRControl& MCR) {{\n{code}    return 0;\n}}\n")
                (out / f"snippet_{n}.cpp").write_text(text, encoding="utf-8")
            elif lang == "c":
                n += 1
                code = code.replace("int main(", f"int snippet_main_{n}(")   # one object library: no duplicate main
                (out / f"snippet_{n}.c").write_text(f"/* {rel} line {line} */\n" + code, encoding="utf-8")
            elif lang == "python":
                try:
                    compile(code, f"{rel}:{line}", "exec")
                except SyntaxError as e:
                    print(f"{rel} line {line}: Python syntax error: {e}", file=sys.stderr)
                    errors += 1
    print(f"doc snippets: {n} C/C++ examples written to {out}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
