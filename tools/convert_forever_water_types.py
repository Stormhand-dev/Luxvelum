import argparse
import os
import re
import struct

DESCRIPTION = ("Replace the liquid presets and FFT tiles of data/waterdata.bin with the rows of WoW Forever's water "
               "type bake, and write its per-chunk water types to data/watertypes.bin.")
ROWS_SOURCE = "PbrWaterTypeBake.cpp"
CHUNKS_SOURCE = "PbrChunkRows.cpp"

GENERIC_LIQUIDS = (1240, 1288, 1250, 1290)
FOAM_FALLBACK_LIQUID = 1240
KNOWN_FOAM_MASKS = 6
MASK_SLOTS = 6
PRESET_TILES = 4
MAX_TILES = 12
NO_INDEX = -1

ROW_VALUES = 58
ABSORPTION = slice(0, 4)
SCATTERING_INTENSITIES = slice(4, 8)
SCATTERING_TOP = slice(8, 12)
SCATTERING_BOTTOM = slice(12, 16)
DEPTH_FADE_FOAM = slice(16, 20)
SHORE_FOAM = slice(20, 24)
WAVE_FOAM = slice(24, 26)
WAVE_FOAM_SCALING = slice(28, 31)
RAPIDS_FOAM = slice(32, 35)
ROUGHNESS_AND_REFLECTION = slice(40, 43)
FOAM_MASKS = slice(52, 58)

WATER_MAGIC = b"VWD1"
WATER_HEADER = "<4s13I"
PRESET_FORMAT = "<I40f4i6i"
TILE_FORMAT = "<I10f"
MASK_RECORD_BYTES = 44
HEADER_PRESETS = 3
HEADER_TILES = 6
HEADER_MASKS = 9
HEADER_MIP_DATA = 12

TYPES_MAGIC = b"VWT1"
TYPES_VERSION = 1
TYPES_HEADER = "<4s3I"
TYPES_RECORD = "<2I"

NUMBER = re.compile(r"-?\d+(?:\.\d+)?(?:e-?\d+)?")


def braced(source, name):
    start = source.index("{", source.index(name))
    return source[start:source.index("};", start)]


def integers(text):
    return [int(value, 0) for value in re.findall(r"0x[0-9a-f]+|-?\d+", text)]


def labelled_rows(text):
    return {int(liquid): [float(value) for value in NUMBER.findall(row)]
            for liquid, row in re.findall(r"/\* id (\d+) \*/ \{(.*)\},", text)}


def read(folder, name):
    with open(os.path.join(folder, name), encoding="utf-8") as handle:
        return handle.read()


def fft_tiles(source):
    records = re.findall(r"\{ (\d+), \{(.*?)\} \}", braced(source, "kFftTiles["))
    return {int(tile): [float(value) for value in NUMBER.findall(values)] for tile, values in records}


def chunk_liquids(folder, liquids):
    source = read(folder, CHUNKS_SOURCE)
    keys = integers(braced(source, "kKeys["))
    after_keys = source[source.index("kKeys["):]
    after_keys = after_keys[after_keys.index("};") + 2:]
    rows = integers(re.search(r"\w+\[%d\] = (\{.*?)\};" % len(keys), after_keys, re.S).group(1))
    if len(rows) != len(keys) or keys != sorted(set(keys)):
        raise SystemExit("the chunk keys and rows do not pair up")
    return [(key, liquids[row]) for key, row in zip(keys, rows) if row != NO_INDEX]


def used_tiles(liquids, tile_links):
    ordered = []
    for liquid in liquids:
        for tile in tile_links[liquid]:
            if tile and int(tile) not in ordered:
                ordered.append(int(tile))
    if len(ordered) > MAX_TILES:
        raise SystemExit("the water types use %d FFT tiles, more than %d" % (len(ordered), MAX_TILES))
    return ordered


def pack_preset(liquid, rows, tile_links, tile_order):
    row = rows[liquid]
    if len(row) != ROW_VALUES:
        raise SystemExit("water type %d has %d values, not %d" % (liquid, len(row), ROW_VALUES))
    foam = row if max(row[FOAM_MASKS]) < KNOWN_FOAM_MASKS else rows[FOAM_FALLBACK_LIQUID]
    tiles = [tile_order.index(int(tile)) if tile else NO_INDEX for tile in tile_links[liquid]]
    return struct.pack(PRESET_FORMAT, liquid, *row[ABSORPTION], *row[SCATTERING_INTENSITIES], *row[SCATTERING_TOP],
                       *row[SCATTERING_BOTTOM], *foam[DEPTH_FADE_FOAM], *foam[SHORE_FOAM], *foam[WAVE_FOAM], 0.0, 0.0,
                       *foam[WAVE_FOAM_SCALING], 0.0, *foam[RAPIDS_FOAM], 0.0, *row[ROUGHNESS_AND_REFLECTION], 0.0,
                       *tiles, *(int(mask) for mask in foam[FOAM_MASKS]))


def pack_tile(tile, values):
    size, amplitude, alignment, wind, *rates = values
    return struct.pack(TILE_FORMAT, tile, size, amplitude, wind, alignment, *rates)


def with_presets(water, presets, tiles):
    header = list(struct.unpack_from(WATER_HEADER, water))
    if header[0] != WATER_MAGIC or header[HEADER_MASKS + 1] != KNOWN_FOAM_MASKS:
        raise SystemExit("the water data does not hold the six foam masks")
    masks_start = header[HEADER_MASKS]
    masks = water[masks_start:masks_start + header[HEADER_MASKS + 1] * MASK_RECORD_BYTES]
    mips = water[header[HEADER_MIP_DATA]:header[HEADER_MIP_DATA] + header[HEADER_MIP_DATA + 1]]
    header[HEADER_PRESETS:HEADER_PRESETS + 2] = [struct.calcsize(WATER_HEADER), len(presets)]
    header[HEADER_TILES] = header[HEADER_PRESETS] + sum(map(len, presets))
    header[HEADER_TILES + 1] = len(tiles)
    header[HEADER_MASKS] = header[HEADER_TILES] + sum(map(len, tiles))
    header[HEADER_MIP_DATA] = header[HEADER_MASKS] + len(masks)
    header[2] = header[HEADER_MIP_DATA] + len(mips)
    return struct.pack(WATER_HEADER, *header) + b"".join(presets) + b"".join(tiles) + masks + mips


def main():
    parser = argparse.ArgumentParser(description=DESCRIPTION)
    parser.add_argument("bake", help="folder with %s and %s" % (ROWS_SOURCE, CHUNKS_SOURCE))
    parser.add_argument("water_data", help="waterdata.bin, whose foam masks are kept")
    parser.add_argument("water_types", help="watertypes.bin to write")
    arguments = parser.parse_args()

    source = read(arguments.bake, ROWS_SOURCE)
    liquids = integers(braced(source, "kTypeIds["))
    rows = labelled_rows(braced(source, "kRows["))
    tile_links = labelled_rows(braced(source, "kFftTileIds["))
    chunks = chunk_liquids(arguments.bake, liquids)
    regional = sorted({liquid for _, liquid in chunks} - set(GENERIC_LIQUIDS))
    chosen = list(GENERIC_LIQUIDS) + regional
    tile_order = used_tiles(chosen, tile_links)
    tile_rows = fft_tiles(source)

    with open(arguments.water_data, "rb") as handle:
        water = handle.read()
    water = with_presets(water, [pack_preset(liquid, rows, tile_links, tile_order) for liquid in chosen],
                         [pack_tile(tile, tile_rows[tile]) for tile in tile_order])
    records = b"".join(struct.pack(TYPES_RECORD, key, liquid) for key, liquid in chunks)
    types = struct.pack(TYPES_HEADER, TYPES_MAGIC, TYPES_VERSION, struct.calcsize(TYPES_HEADER) + len(records),
                        len(chunks)) + records
    with open(arguments.water_data, "wb") as handle:
        handle.write(water)
    with open(arguments.water_types, "wb") as handle:
        handle.write(types)
    print("%d presets, %d FFT tiles, %d chunks" % (len(chosen), len(tile_order), len(chunks)))
    print("presets %s" % chosen)
    print("tiles %s" % tile_order)


if __name__ == "__main__":
    main()
