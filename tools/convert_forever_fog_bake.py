import argparse
import struct
import sys

DESCRIPTION = ("Take the Classic lights, their light params, fog layers, zone lights and grading curves of a newer "
               "WoW Forever fog bake (format 16) into a fogdata.bin, keeping the lights, light params and band probes "
               "that tools/convert_client_lights.py added to it.")
FILE_MAGIC = b"VFD1"
BAKE_VERSION = 16
FORMAT_VERSION = 5
BAKE_HEADER_FORMAT = "<4s8I"
HEADER_FORMAT = "<4s9I"
LIGHT_FORMAT = "<Ii5f8I"
PARAMS_FORMAT = "<3If"
BAKE_KEY_FORMAT = "<2H3I120x12x"
KEY_FORMAT = "<2H3I"
LAYER_FORMAT = "<4I11fI11f"
ZONE_LIGHT_FORMAT = "<IiI2f2I"
ZONE_POINT_FORMAT = "<2f"
GRADING_CURVE_FORMAT = "<I32B"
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
        wanted = {params_id for light in self.lights for params_id in light[7:] if params_id}
        self.params = [record for record in params if record[0] in wanted]
        self.zones = [(zone[:5], points[zone[5]:zone[5] + zone[6]]) for zone in zones if keeps(zone[2])]

    def keys_of(self, params):
        for half_minute, layer_count, first_layer, direct_rgb, curve in self.keys[params[1]:params[1] + params[2]]:
            grading = self.curves[curve - 1] if curve != NO_GRADING_CURVE else None
            yield half_minute, direct_rgb, grading, self.layers[first_layer:first_layer + layer_count]


class Writer:
    def __init__(self):
        self.lights, self.params, self.keys, self.layers = [], [], [], []
        self.zones, self.points, self.curves = [], [], []

    def add(self, lighting):
        self.lights.extend(lighting.lights)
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
        tables = (self.lights, sorted(self.params), self.keys, self.layers, self.zones, self.points, self.curves)
        counts = [len(rows) for rows in tables] + [len(band_probes)]
        header = struct.pack(HEADER_FORMAT, FILE_MAGIC, FORMAT_VERSION, *counts)
        body = [struct.pack(record_format, *row) for record_format, rows in zip(RECORD_FORMATS, tables)
                for row in rows]
        return header + b"".join(body + [struct.pack(BAND_PROBE_FORMAT, *probe) for probe in band_probes])


def read_bake(path):
    with open(path, "rb") as handle:
        data = handle.read()
    if struct.calcsize(BAKE_KEY_FORMAT) != BAKE_KEY_SIZE:
        raise SystemExit("the key record of the bake has %d bytes, not %d"
                         % (struct.calcsize(BAKE_KEY_FORMAT), BAKE_KEY_SIZE))
    formats = RECORD_FORMATS[:2] + (BAKE_KEY_FORMAT,) + RECORD_FORMATS[3:]
    tables, _ = read_tables(data, BAKE_HEADER_FORMAT, BAKE_VERSION, formats, path)
    return Lighting(tables, lambda light_id: light_id < BAKE_CLIENT_LIGHT_ID_BASE)


def read_client_part(path):
    with open(path, "rb") as handle:
        data = handle.read()
    tables, _ = read_tables(data, HEADER_FORMAT, FORMAT_VERSION, RECORD_FORMATS + (BAND_PROBE_FORMAT,), path)
    return Lighting(tables[:7], lambda light_id: light_id >= GENERATED_ID_BASE), tables[7]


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
          "%d keys, %d layers, %d grading curves; %d bytes"
          % (args.output, len(classic.lights), len(classic.params), len(classic.zones), len(client.lights),
             len(writer.keys), len(writer.layers), len(writer.curves), len(blob)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
