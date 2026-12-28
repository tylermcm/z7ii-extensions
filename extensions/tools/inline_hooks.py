"""Check the main module's active inline hooks before emitting a BIN."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess


class HookConflict(ValueError):
    pass


# LLVM folds address expressions and preserves nested descriptors in arrays.
SITE = re.compile(r"%struct\.z72_inline_site \{ i32 (-?\d+), i32 -?\d+, i32 -?\d+, i32 (-?\d+) \}")
LOAD = re.compile(r"\bload (?:atomic )?(?:volatile )?(i\d+|ptr), \S+ inttoptr \(i32 (-?\d+) to ")
# Hooks in one plain array may share an island if they all call one function. This
# check cannot see the function, so the array's name has to promise it. The
# installer refuses the island for any other target.
ARRAY = re.compile(r"\[\d+ x %struct\.z72_inline_site\] \[")
SAME_TARGET = "same_target_"
CODE_START, CODE_END = 0x10000000, 0x10900000


def inspect_unit(compiler, source):
    ir = subprocess.check_output([*compiler, "-S", "-emit-llvm", source, "-o", "-"])
    hooks, reads = [], []
    for line in ir.decode("utf-8").splitlines():
        if line.startswith("@") and "%struct.z72_inline_site" in line:
            name = line[1:line.index(" ")]
            descriptors = SITE.findall(line)
            if not descriptors or len(descriptors) != line.count("%struct.z72_inline_site {"):
                raise HookConflict(f"{source} ({name}): expected constant z72_inline_site descriptors")
            shared = name.startswith(SAME_TARGET) and bool(ARRAY.search(line))
            for site, island in descriptors:
                hooks.append((int(site), int(island), source, name, shared))
        elif line.startswith("define "):
            function = line.split("@", 1)[1].split("(", 1)[0]
        elif "alloca %struct.z72_inline_site" in line:
            raise HookConflict(f"{source} ({function}): use a static const z72_inline_site")
        elif "inttoptr" in line and (match := LOAD.search(line)):
            kind, value = match.groups()
            address = int(value)
            width = 4 if kind == "ptr" else (int(kind[1:]) + 7) // 8
            if address < CODE_END and address + width > CODE_START:
                reads.append((address, width, source, function))
    return hooks, reads


def check(compiler, sources):
    hooks, loads = [], []
    with ThreadPoolExecutor(max_workers=4) as pool:
        for descriptors, reads in pool.map(lambda source: inspect_unit(compiler, source), sources):
            hooks.extend(descriptors)
            loads.extend(reads)

    reserved, modified, arrays = {}, {}, {}
    for site, island, source, name, shared in hooks:
        owner = f"{source} ({name}, hook {site:#010x})"
        for kind, start, alignment in (("site", site, 2), ("island", island, 8)):
            if start % alignment or not CODE_START <= start <= CODE_END - 8:
                raise HookConflict(f"{owner}: invalid {kind} {start:#010x}")
            if kind == "island" and shared:
                if arrays.get(start) == (source, name):
                    continue
                arrays[start] = source, name
            # The installer also checks the four bytes following the branch.
            for address in range(start, start + 8):
                if address in reserved:
                    raise HookConflict(f"Inline hook overlap at {address:#010x}: "
                                       f"{reserved[address]} and {owner} {kind}")
                reserved[address] = f"{owner} {kind}"
                if kind == "island" or address < start + 4:
                    modified[address] = (source, name, owner)

    for start, width, source, function in loads:
        for address in range(start, start + width):
            if address not in modified:
                continue
            unit, name, owner = modified[address]
            # Only the SDK's hook-aware check accepts both stock and redirected code.
            if (source == unit and Path(unit).name == "inline_call.c" and
                    name == "property_reader" and function == "z72_property_reader_ready"):
                continue
            raise HookConflict(f"{source} ({function}) reads patched code at {address:#010x} "
                               f"owned by {owner}. Use a shared SDK readiness check.")
