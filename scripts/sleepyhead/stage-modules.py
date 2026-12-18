#!/usr/bin/env python3
"""Stage selected Linux 7 modules and dependency metadata for Android.

The flat layout is based on Miguel Barreto's 5.15 build/modules/stage.py.
"""

import argparse
import shutil
from pathlib import Path


def module_name(path):
    return Path(path).name.removesuffix(".ko").replace("-", "_")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("installed", type=Path)
    parser.add_argument("listing", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    dependencies = {}
    for line in (args.installed / "modules.dep").read_text().splitlines():
        module, children = line.split(":", 1)
        name = module_name(module)
        if name in dependencies or not module.endswith(".ko"):
            parser.error(f"Expected one uncompressed module per name: {module}")
        dependencies[name] = module, children.split()

    built_in = {
        module_name(path) for path in (args.installed / "modules.builtin").read_text().splitlines()
    }
    softdep_lines = {}
    softdep_file = args.installed / "modules.softdep"
    if softdep_file.is_file():
        for line in softdep_file.read_text().splitlines():
            fields = line.split("#", 1)[0].split()
            if len(fields) >= 2 and fields[0] == "softdep":
                softdep_lines.setdefault(module_name(fields[1]), []).append((line, fields))

    requested = [
        module_name(line.split("#", 1)[0].strip())
        for line in args.listing.read_text().splitlines()
        if line.split("#", 1)[0].strip()
    ]
    requested = [name for name in requested if name not in built_in]
    packed = {}
    softdeps = {}
    queue = list(reversed(requested))
    while queue:
        name = queue.pop()
        if name in packed or name in built_in:
            continue
        if name not in dependencies:
            parser.error(f"Module {name} was not built")
        module, children = dependencies[name]
        packed[name] = (module, children)
        queue.extend(module_name(child) for child in children)
        # depmod also emits legacy declarations for modules outside this bundle.
        # Only validate metadata reached by the selected modules or their dependencies.
        for line, fields in softdep_lines.get(name, ()):
            if len(fields) < 4 or fields[2] not in ("pre:", "post:"):
                parser.error(f"Invalid soft dependency: {line}")
            phases = softdeps.setdefault(name, {"pre:": [], "post:": []})
            for field in fields[2:]:
                if field in ("pre:", "post:"):
                    phase = field
                    continue
                dependency = module_name(field)
                if dependency in dependencies:
                    phases[phase].append(dependency)
                    queue.append(dependency)

    args.output.mkdir(parents=True, exist_ok=False)
    for module, _ in packed.values():
        shutil.copyfile(args.installed / module, args.output / Path(module).name)

    (args.output / "modules.load").write_text(
        "".join(f"{Path(packed[name][0]).name}\n" for name in dict.fromkeys(requested))
    )
    with (args.output / "modules.dep").open("w") as result:
        for module, children in sorted(packed.values()):
            deps = (Path(packed[module_name(child)][0]).name for child in children
                    if module_name(child) not in built_in)
            result.write(f"{Path(module).name}: {' '.join(deps)}".rstrip() + "\n")
    with (args.output / "modules.softdep").open("w") as result:
        for name in sorted(packed.keys() & softdeps.keys()):
            fields = [f"{phase} {' '.join(children)}" for phase, children in softdeps[name].items()
                      if children]
            if fields:
                result.write(f"softdep {name} {' '.join(fields)}\n")

    with (args.output / "modules.alias").open("w") as result:
        for line in (args.installed / "modules.alias").read_text().splitlines():
            fields = line.split()
            if len(fields) == 3 and fields[0] == "alias" and fields[2] in packed:
                result.write(line + "\n")


if __name__ == "__main__":
    main()
