import argparse
import struct
import sys

DESCRIPTION = ("Take the Classic lights, their light params, fog layers, zone lights, grading curves, contrast and "
               "water colours of a newer WoW Forever fog bake (format 16) into a fogdata.bin, keeping the lights, "
               "light params and band probes that tools/convert_client_lights.py added to it.")
FILE_MAGIC = b"VFD1"
BAKE_VERSION = 16
FORMAT_VERSION = 6
FORMAT_WITHOUT_LOOKS = 5
BAKE_HEADER_FORMAT = "<4s8I"
HEADER_FORMAT = "<4s10I"
HEADER_WITHOUT_LOOKS_FORMAT = "<4s9I"
LIGHT_FORMAT = "<Ii5f8I"
PARAMS_FORMAT = "<3If"
BAKE_KEY_FORMAT = "<2H3I112x3I2f"
BAKE_BLOOM_FORMAT = "<I4f"
BAKE_PICTURE_FORMAT = "<7f"
KEY_FORMAT = "<2H3I"
LAYER_FORMAT = "<4I11fI11f"
ZONE_LIGHT_FORMAT = "<IiI2f2I"
ZONE_POINT_FORMAT = "<2f"
GRADING_CURVE_FORMAT = "<I32B"
LIGHT_LOOK_FORMAT = "<I2f3I2f"
BAND_PROBE_FORMAT = "<3I"
RECORD_FORMATS = (LIGHT_FORMAT, PARAMS_FORMAT, KEY_FORMAT, LAYER_FORMAT, ZONE_LIGHT_FORMAT, ZONE_POINT_FORMAT,
                  GRADING_CURVE_FORMAT)
BAKE_KEY_SIZE = 148
BAKE_CLIENT_LIGHT_ID_BASE = 200000
GENERATED_ID_BASE = 1000000
HALF_MINUTES_PER_DAY = 2880
NO_GRADING_CURVE = 0
LAYER_FLAGS = 3
LAYER_DENSITY = 5
PICTURE_LIMIT = 100.0
CLIENT_SELECTED_FLAG = 0x8


def read_tables(data, header_format, version, record_formats, origin):
    magic, found, *counts = struct.unpack_from(header_format, data)
    if magic != FILE_MAGIC or found != version:
        raise SystemExit("%s is not a fogdata.bin of format %d" % (origin, version))
    offset = struct.calcsize(header_format)
    tables = []
    for record_format, count in zip(record_formats, counts):
        size = struct.calcsize(record_format)
        if offset + size * count > len(data):
            raise SystemExit("%s ends inside its tables" % origin)
        tables.append([struct.unpack_from(record_format, data, offset + i * size) for i in range(count)])
        offset += size * count
    return tables, offset


class Lighting:
    def __init__(self, tables, keeps):
        lights, params, self.keys, self.layers, zones, points, self.curves = tables
        self.lights = [light for light in lights if keeps(light[0])]
        self.looks = []
        wanted = {params_id for light in self.lights for params_id in light[7:] if params_id}
        self.params = [record for record in params if record[0] in wanted]
        self.zones = [(zone[:5], points[zone[5]:zone[5] + zone[6]]) for zone in zones if keeps(zone[2])]

    def keys_of(self, params):
        for half_minute, layer_count, first_layer, direct_rgb, curve in self.keys[params[1]:params[1] + params[2]]:
            grading = self.curves[curve - 1] if curve != NO_GRADING_CURVE else None
            yield half_minute, direct_rgb, grading, self.layers[first_layer:first_layer + layer_count]


def looks_of(params, keys, pictures):
    for record, picture in zip(params, pictures):
        own_keys = keys[record[1]:record[1] + record[2]]
        waters = {key[5:] for key in own_keys if key[8] > 0.0}
        if len(waters) > 1 or (waters and len(waters) != len({key[5:] for key in own_keys})):
            raise SystemExit("the water of light params %d changes over the day" % record[0])
        saturation, contrast = (min(max(value, -PICTURE_LIMIT), PICTURE_LIMIT) for value in picture[:2])
        absorption, top, bottom, presence, density = waters.pop() if waters else (0, 0, 0, 0.0, 0.0)
        if saturation or contrast or presence:
            yield record[0], saturation, contrast, absorption, top, bottom, density, presence


class Writer:
    def __init__(self):
        self.looks = []
        self.lights, self.params, self.keys, self.layers = [], [], [], []
        self.zones, self.points, self.curves = [], [], []

    def add(self, lighting):
        self.lights.extend(lighting.lights)
        self.looks.extend(lighting.looks)
        for params in lighting.params:
            first_key = len(self.keys)
            for half_minute, direct_rgb, grading, layers in lighting.keys_of(params):
                self.keys.append((half_minute, len(layers), len(self.layers), direct_rgb, self.curve_number(grading)))
                self.layers.extend(layers)
            self.params.append((params[0], first_key, len(self.keys) - first_key, params[3]))
        for placement, outline in lighting.zones:
            self.zones.append(placement + (len(self.points), len(outline)))
            self.points.extend(outline)

    def curve_number(self, grading):
        if grading is None:
            return NO_GRADING_CURVE
        if grading not in self.curves:
            self.curves.append(grading)
        return self.curves.index(grading) + 1

    def blob(self, band_probes):
        tables = (self.lights, sorted(self.params), self.keys, self.layers, self.zones, self.points, self.curves,
                  sorted(self.looks))
        counts = [len(rows) for rows in tables] + [len(band_probes)]
        header = struct.pack(HEADER_FORMAT, FILE_MAGIC, FORMAT_VERSION, *counts)
        formats = RECORD_FORMATS + (LIGHT_LOOK_FORMAT,)
        body = [struct.pack(record_format, *row) for record_format, rows in zip(formats, tables) for row in rows]
        return header + b"".join(body + [struct.pack(BAND_PROBE_FORMAT, *probe) for probe in band_probes])


def read_bake(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if struct.calcsize(BAKE_KEY_FORMAT) != BAKE_KEY_SIZE:
        raise SystemExit("the key record of the bake has %d bytes, not %d"
                         % (struct.calcsize(BAKE_KEY_FORMAT), BAKE_KEY_SIZE))
    formats = RECORD_FORMATS[:2] + (BAKE_KEY_FORMAT,) + RECORD_FORMATS[3:]
    tables, offset = read_tables(data, BAKE_HEADER_FORMAT, BAKE_VERSION, formats, path)
    params, keys = tables[1:3]
    offset += struct.calcsize(BAKE_BLOOM_FORMAT) * len(params)
    size = struct.calcsize(BAKE_PICTURE_FORMAT)
    pictures = [struct.unpack_from(BAKE_PICTURE_FORMAT, data, offset + i * size) for i in range(len(params))]
    looks = list(looks_of(params, keys, pictures))
    tables[2] = [key[:5] for key in keys]
    lighting = Lighting(tables, lambda light_id: light_id < BAKE_CLIENT_LIGHT_ID_BASE)
    wanted = {record[0] for record in lighting.params}
    lighting.looks = [look for look in looks if look[0] in wanted]
    return lighting


def read_client_part(path):
    with open(path, "rb") as handle:
        data = handle.read()
    has_looks = struct.unpack_from("<4sI", data)[1] == FORMAT_VERSION
    tables, _ = read_tables(data, HEADER_FORMAT if has_looks else HEADER_WITHOUT_LOOKS_FORMAT,
                            FORMAT_VERSION if has_looks else FORMAT_WITHOUT_LOOKS,
                            RECORD_FORMATS + ((LIGHT_LOOK_FORMAT,) if has_looks else ()) + (BAND_PROBE_FORMAT,), path)
    return Lighting(tables[:7], lambda light_id: light_id >= GENERATED_ID_BASE), tables[-1]


def check(lighting):
    for params in lighting.params:
        previous = -1
        for half_minute, _, _, layers in lighting.keys_of(params):
            if not previous < half_minute < HALF_MINUTES_PER_DAY:
                raise SystemExit("light params %d has keys out of order" % params[0])
            previous = half_minute
            for layer in layers:
                if layer[LAYER_DENSITY] > 0.0 and not layer[LAYER_FLAGS] & CLIENT_SELECTED_FLAG:
                    raise SystemExit("light params %d has a layer the client does not select" % params[0])


def main():
    parser = argparse.ArgumentParser(description=DESCRIPTION)
    parser.add_argument("bake", help="the newer fog bake with the Classic lights")
    parser.add_argument("fogdata", help="the fogdata.bin whose client lights and band probes stay")
    parser.add_argument("output", help="output path, normally the same fogdata.bin")
    args = parser.parse_args()
    classic = read_bake(args.bake)
    check(classic)
    client, band_probes = read_client_part(args.fogdata)
    shared = {light[1] for light in classic.lights} & {light[1] for light in client.lights}
    if shared:
        raise SystemExit("maps %s have Classic lights now; convert the client's lights again" % sorted(shared))
    writer = Writer()
    writer.add(classic)
    writer.add(client)
    blob = writer.blob(band_probes)
    with open(args.output, "wb") as handle:
        handle.write(blob)
    print("%s: %d Classic lights with %d light params and %d zone lights from the bake, %d client lights kept, "
          "%d keys, %d layers, %d grading curves, %d light params with their own contrast or water; %d bytes"
          % (args.output, len(classic.lights), len(classic.params), len(classic.zones), len(client.lights),
             len(writer.keys), len(writer.layers), len(writer.curves), len(writer.looks), len(blob)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
