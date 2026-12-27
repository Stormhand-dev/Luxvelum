import argparse
import io
import os
import re
import struct
import sys
import zipfile

DESCRIPTION = "Pack the WoW Forever local fog volumes, one <map>_fogs.wdt per map, into data/fogvolumes.bin."
MAPS = {"Azeroth": 0, "Kalimdor": 1, "PVPZone01": 30}
FOGS_NAME = re.compile(r"(?:.*/)?([A-Za-z0-9]+)_fogs\.wdt$")

FILE_MAGIC = b"VFV1"
FORMAT_VERSION = 1
HEADER_FORMAT = "<4s3I"
RECORD_FORMAT = "<2i34f"

CHUNK_HEADER_FORMAT = "<4sI"
VOLUME_CHUNK, EXTENSION_CHUNK, SECOND_EXTENSION_CHUNK = b"GOFV", b"XEFV", b"2EFV"
VOLUME_BYTES, EXTENSION_BYTES, SECOND_EXTENSION_BYTES = 0x68, 0x60, 0xB0
VOLUME_ID = 0x64
EXTENSION_ID = 0x44
SECOND_EXTENSION_ID = 0x4C

COLOUR = 0x00
DENSITY = 0x0C
CENTRE = 0x1C
ROTATION = 0x2C
FAR_DISTANCE = 0x3C
FLAGS = 0x58
SHAPE = VOLUME_BYTES
SIZE = 0x6C
NOISE_VELOCITY = 0x7C
NOISE_TILE = 0x88
EDGE_FADE = 0xD4
EDGE_EXPONENT = 0xD8
HEIGHT_CURVE = 0xDC
NOISE_CONTRAST = 0x108
NOISE_PIVOT = 0x10C
NOISE_SECOND_TILE = 0x110
NEAR_DISTANCE = 0x118
FAR_DENSITY = 0x124
SCENE_COLOUR_SHARE = 0x12C

NOISY_FLAG = 0x1
SKY_FOG_COLOUR_FLAG = 0x8
HIDDEN_FLAG = 0x8000
ELLIPSOID = 1
YARDS_PER_NOISE_SCALE = 100.0
SMALLEST_SIDE = 0.1


def fog_files(source):
    if zipfile.is_zipfile(source):
        with zipfile.ZipFile(source) as archive:
            for name in archive.namelist():
                if FOGS_NAME.match(name):
                    yield name, archive.read(name)
        return
    for folder, _, names in os.walk(source):
        for name in names:
            if FOGS_NAME.match(name):
                with open(os.path.join(folder, name), "rb") as handle:
                    yield name, handle.read()


def chunks(name, data):
    offset = 0
    while offset < len(data):
        if offset + struct.calcsize(CHUNK_HEADER_FORMAT) > len(data):
            raise SystemExit("%s ends inside a chunk header" % name)
        tag, size = struct.unpack_from(CHUNK_HEADER_FORMAT, data, offset)
        offset += struct.calcsize(CHUNK_HEADER_FORMAT)
        if offset + size > len(data):
            raise SystemExit("%s ends inside a chunk" % name)
        yield tag, data[offset:offset + size]
        offset += size


def pieces(body, size):
    return [body[start:start + size] for start in range(0, len(body) - size + 1, size)]


def volumes(name, data):
    records, extensions, second_extensions = [], {}, {}
    for tag, body in chunks(name, data):
        if tag == VOLUME_CHUNK:
            records = pieces(body, VOLUME_BYTES)
        elif tag == EXTENSION_CHUNK:
            extensions.update((struct.unpack_from("<i", piece, EXTENSION_ID)[0], piece)
                              for piece in pieces(body, EXTENSION_BYTES))
        elif tag == SECOND_EXTENSION_CHUNK:
            second_extensions.update((struct.unpack_from("<i", piece, SECOND_EXTENSION_ID)[0], piece)
                                     for piece in pieces(body, SECOND_EXTENSION_BYTES))
    for record in records:
        volume_id = struct.unpack_from("<i", record, VOLUME_ID)[0]
        if volume_id not in extensions or volume_id not in second_extensions:
            raise SystemExit("%s: fog volume %d has no extension records" % (name, volume_id))
        yield volume_id, record + extensions[volume_id] + second_extensions[volume_id]


def floats(record, offset, count=1):
    values = struct.unpack_from("<%df" % count, record, offset)
    return values if count > 1 else values[0]


def packed(map_id, volume_id, record):
    flags = struct.unpack_from("<I", record, FLAGS)[0]
    shape = struct.unpack_from("<I", record, SHAPE)[0] & 0xFFFF
    size = floats(record, SIZE, 3)
    if flags & HIDDEN_FLAG or min(size) <= SMALLEST_SIDE or floats(record, DENSITY) <= 0.0:
        return None
    if shape != ELLIPSOID:
        raise SystemExit("fog volume %d is not an ellipsoid" % volume_id)
    scene_share = 1.0 if flags & SKY_FOG_COLOUR_FLAG else floats(record, SCENE_COLOUR_SHARE)
    tile = abs(floats(record, NOISE_TILE)) * YARDS_PER_NOISE_SCALE
    return struct.pack(
        RECORD_FORMAT, map_id, volume_id, *floats(record, CENTRE, 3), *floats(record, ROTATION, 4), *size,
        *floats(record, COLOUR, 3), floats(record, DENSITY), scene_share, floats(record, EDGE_FADE),
        floats(record, EDGE_EXPONENT), *floats(record, HEIGHT_CURVE, 3), *floats(record, NEAR_DISTANCE, 3),
        *floats(record, FAR_DISTANCE, 2), floats(record, FAR_DENSITY), 1.0 if flags & NOISY_FLAG else 0.0,
        *floats(record, NOISE_VELOCITY, 3), tile, tile * abs(floats(record, NOISE_SECOND_TILE)),
        floats(record, NOISE_PIVOT), floats(record, NOISE_CONTRAST))


def convert(source):
    body, maps = io.BytesIO(), {}
    for name, data in sorted(fog_files(source)):
        map_name = FOGS_NAME.match(name).group(1)
        if map_name not in MAPS or map_name in maps:
            raise SystemExit("%s names an unknown map or one that came before" % name)
        records = [packed(MAPS[map_name], *volume) for volume in volumes(name, data)]
        maps[map_name] = [record for record in records if record]
        body.write(b"".join(maps[map_name]))
    count = sum(len(records) for records in maps.values())
    if not count:
        raise SystemExit("%s holds no <map>_fogs.wdt with fog volumes" % source)
    size = struct.calcsize(HEADER_FORMAT) + body.tell()
    return struct.pack(HEADER_FORMAT, FILE_MAGIC, FORMAT_VERSION, size, count) + body.getvalue(), maps


def main():
    parser = argparse.ArgumentParser(description=DESCRIPTION)
    parser.add_argument("source", help="folder or zip archive with the <map>_fogs.wdt files")
    parser.add_argument("output", help="output path, normally data/fogvolumes.bin")
    args = parser.parse_args()
    blob, maps = convert(args.source)
    with open(args.output, "wb") as handle:
        handle.write(blob)
    print("%s: %s, %d bytes" % (args.output, ", ".join("%s %d" % (name, len(records))
                                                        for name, records in maps.items()), len(blob)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
