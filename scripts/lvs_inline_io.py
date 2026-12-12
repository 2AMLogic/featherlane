#!/usr/bin/env python3
"""Copy design_trtl.mag to design_lvs.mag with the io_* cells merged in.

    scripts/lvs_inline_io.py design_trtl.mag design_lvs.mag

streamout.c places each IO pin as an instance of a metal-only io_n/s/e/w
cell and puts the pin's label in the top cell, over the instance's metal.
Magic's hierarchical extraction does not always bind such a label to the
subcell's net, so some ports come out connected to nothing, though a flat
extraction shows the metal is connected. Painting the io cells' geometry
into the top cell puts each label on top-level metal and avoids that. The
io cells hold no devices, so this changes nothing electrically. Their
labels (VDD, VSS, wells) and well paint are dropped; the top cell has its own.
"""
import os
import sys

# The io cells' wells hold no devices; merged into the top cell they would
# only add floating nodes.
WELLS = {"nwell", "pwell"}


def read_mag(path):
    """Return (header lines, {layer: [rects]}, other sections as raw lines)."""
    header, layers, rest = [], {}, []
    section = None
    with open(path) as f:
        for line in f:
            line = line.rstrip("\n")
            if line.startswith("<< ") and line.endswith(" >>"):
                section = line[3:-3]
                continue
            if section is None:
                header.append(line)
            elif line.startswith("rect ") and section not in ("labels", "properties"):
                layers.setdefault(section, []).append(tuple(int(v) for v in line.split()[1:5]))
    return header, layers


def main():
    src, dst = sys.argv[1:3]
    mag_dir = os.path.join(os.path.dirname(os.path.abspath(src)), "mag")
    with open(src) as f:
        lines = f.read().splitlines()

    io_cells, keep, extra = {}, [], {}
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("use io_"):
            cell = line.split()[1]
            j = i + 1
            transform = None
            while j < len(lines) and not lines[j].startswith(("use ", "<< ")):
                if lines[j].startswith("transform "):
                    transform = [int(v) for v in lines[j].split()[1:7]]
                j += 1
            if transform is None:
                sys.exit(f"lvs_inline_io: {line!r} has no transform")
            if cell not in io_cells:
                io_cells[cell] = read_mag(os.path.join(mag_dir, cell + ".mag"))[1]
            a, b, c, d, e, f = transform
            for layer, rects in io_cells[cell].items():
                if layer in WELLS:
                    continue
                for x0, y0, x1, y1 in rects:
                    xa, ya = a * x0 + b * y0 + c, d * x0 + e * y0 + f
                    xb, yb = a * x1 + b * y1 + c, d * x1 + e * y1 + f
                    extra.setdefault(layer, []).append(
                        (min(xa, xb), min(ya, yb), max(xa, xb), max(ya, yb)))
            i = j
            continue
        keep.append(line)
        i += 1

    # Add the io paint to the top cell's layer sections. Paint sections come
    # before the first `use` line (or << labels >> / << end >> if the cell
    # has no instances); layers the top cell lacks are added there.
    out, seen = [], set()
    section, flushed = None, False

    def flush_current():
        if section in extra and section not in seen:
            out.extend(f"rect {x0} {y0} {x1} {y1}" for x0, y0, x1, y1 in extra[section])
            seen.add(section)

    def flush_missing():
        for layer, rects in extra.items():
            if layer not in seen:
                out.append(f"<< {layer} >>")
                out.extend(f"rect {x0} {y0} {x1} {y1}" for x0, y0, x1, y1 in rects)
                seen.add(layer)

    for line in keep:
        is_header = line.startswith("<< ") and line.endswith(" >>")
        name = line[3:-3] if is_header else None
        if not flushed and (line.startswith("use ") or name in ("labels", "properties", "end")):
            flush_current()
            flush_missing()
            flushed, section = True, None
        elif is_header and not flushed:
            flush_current()
        if is_header:
            section = name
        out.append(line)
    if seen != set(extra):
        sys.exit(f"lvs_inline_io: could not place layers {sorted(set(extra) - seen)}")
    first_use = next((i for i, l in enumerate(out) if l.startswith("use ")), len(out))
    if any(l.startswith("<< ") and l[3:-3] not in ("labels", "properties", "end") for l in out[first_use:]):
        sys.exit("lvs_inline_io: paint after the first use line; refusing to write a malformed cell")
    with open(dst, "w") as f:
        f.write("\n".join(out) + "\n")
    n = sum(1 for l in lines if l.startswith("use io_"))
    print(f"lvs_inline_io: merged {n} io cells ({sum(len(r) for r in extra.values())} rects) into {dst}")


if __name__ == "__main__":
    main()
