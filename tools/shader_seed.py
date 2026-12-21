"""Makes the starter shaders a release carries (src/d3d/shader_store.h) from the shader caches of seed tours.

    python tools/shader_seed.py OUT_DIR CACHE_DIR [CACHE_DIR ...]

Each CACHE_DIR is a game's shadercache folder after a tour (XBE_SEED_TOUR, src/common/seed_tour.h, tools/seed_tour.txt):
one on Direct3D 12, whose pipeline keys Direct3D 11 uses too, and one on Vulkan. OUT_DIR gets nightfireRuntime-shaders.seed
and drivingRuntime-shaders.seed with only the pipeline keys and the templates, in the order the tours met them.

Nothing of the game goes in: no compiled shader and no recipe, which hold the game's own vertex programs and combiners or
what they compiled to. A template keeps the hash of those alone (src/d3d/backend_common.cpp); the game fills it again
from its own files as a level loads. The check below refuses a template that still holds program words or combiners.
"""
import struct
import sys
from pathlib import Path

MARK = 0x5348444E
HEAD = struct.Struct("<IIIIQ")  # mark, kind, size, check, key
TEMPLATE, PIPELINE, PIPELINE11, PIPELINE_VK = 5, 2, 6, 7
KEEP = {TEMPLATE: "templates", PIPELINE: "D3D12 pipelines", PIPELINE11: "D3D11 pipelines", PIPELINE_VK: "Vulkan pipelines"}
PSO_KEY = 192  # sizeof(PsoKey)
# a template: kind, pad, from (16 bytes), then RecipeHead: 12 words, regs, words, decode, FixedKey (24 bytes), PixelKey
WORDS_AT = 16 + 13 * 4
PIXEL_AT = 16 + 14 * 4 + 8 + 24
COMBINERS = (PIXEL_AT + 4, PIXEL_AT + 4 + 4 + 4 * 32 + 8)  # count, rgb_in/out, a_in/out, final_abcd/efg
LATER = (PIXEL_AT + 4 + 4 + 4 * 32 + 8 + 4, PIXEL_AT + 4 + 4 + 4 * 32 + 8 + 16)  # dot_mapping, input_texture, compare_mode


def records(data):
    at = 0
    while len(data) - at >= HEAD.size:
        mark, kind, size, check, key = HEAD.unpack_from(data, at)
        if mark != MARK or size > len(data) - at - HEAD.size:
            break
        yield kind, key, data[at:at + HEAD.size + size], data[at + HEAD.size:at + HEAD.size + size]
        at += HEAD.size + size


def clean(kind, body):
    """False for what could carry the game's own code."""
    if kind in (PIPELINE, PIPELINE11, PIPELINE_VK):
        return len(body) == PSO_KEY
    if kind != TEMPLATE or len(body) < LATER[1]:
        return False
    made_from = struct.unpack_from("<I", body, 0)[0]
    words = struct.unpack_from("<I", body, WORDS_AT)[0]
    if words:
        return False
    if made_from == 2 and any(body[COMBINERS[0]:COMBINERS[1]] + body[LATER[0]:LATER[1]]):
        return False
    return True


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out = Path(sys.argv[1])
    caches = [Path(p) for p in sys.argv[2:]]
    out.mkdir(parents=True, exist_ok=True)
    for runtime in ("nightfireRuntime", "drivingRuntime"):
        kept, seen, counts, refused = [], set(), {k: 0 for k in KEEP}, 0
        for cache in caches:
            path = cache / f"{runtime}-shaders.bin"
            if not path.is_file():
                continue
            for kind, key, whole, body in records(path.read_bytes()):
                if kind not in KEEP or key in seen:
                    continue
                if not clean(kind, body):
                    refused += 1
                    continue
                seen.add(key)
                kept.append(whole)
                counts[kind] += 1
        if refused:
            sys.exit(f"{runtime}: {refused} records hold more than hashes and state, none written")
        data = b"".join(kept)
        (out / f"{runtime}-shaders.seed").write_bytes(data)
        print(f"{runtime}: {len(data) / 1024:.0f} KB,", ", ".join(f"{n} {KEEP[k]}" for k, n in counts.items()))


if __name__ == "__main__":
    main()
