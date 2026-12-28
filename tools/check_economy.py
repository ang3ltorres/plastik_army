"""Audit a built game against a private, extracted PC skirmish pack."""
import argparse
import itertools
import math
from pathlib import Path
import re
import subprocess

from check_mission import build, link, root


def read(path):
    return path.read_text(encoding='latin1')


def blocks(text, name):
    return re.findall(rf'{name}\(\)\s*{{([^}}]*)}}', text)


def amounts(text):
    costs = dict(re.findall(r'Add\("(Plastic|Electricity)",\s*(\d+)\)', text))
    return tuple(int(costs.get(k, 0)) for k in ('Plastic', 'Electricity'))


def check(label, got, expected):
    if got != expected:
        raise SystemExit(f'{label} differs. Game {got}, expected {expected}')


def prerequisites(item, cfg):
    # Each gate is evaluated for a live HQ with every combination of
    # missing, ordinary or upgraded factories, including post-raid states.
    required = re.findall(r'Add\("army\.building\.(\w+)"\)', ''.join(blocks(cfg, 'Prereqs')))
    upgrade = re.fullmatch(r'(hq|barracks|garage)([23])', item)
    for hq, barracks, garage in itertools.product(range(1, 4), range(3), range(3)):
        levels = dict(hq=hq, barracks=barracks, garage=garage)
        valid = all(levels[key[:-1]] >= int(key[-1]) for key in required)
        if upgrade:
            valid &= levels[upgrade[1]] == int(upgrade[2])-1
        yield valid, levels


def compare_orders(folder, entries):
    index = read(folder/'obj_army.cfg').split('// Heroes')[0]
    compared = gates = 0
    for filename in re.findall(r'#include "(obj_army_\w+\.cfg)"', index):
        for obj in read(folder/filename).split('CreateObjectType("')[1:]:
            price = blocks(obj, 'ResourceCost')
            if not price:
                continue
            name = obj.split('"')[0].split('.')[-1]
            duration = re.search(r'ConstructionTime\((\d+)\)', obj)
            if name not in entries:
                raise SystemExit(f'Missing price for {name}')
            *cost, eligibility = entries.pop(name)
            check(name, tuple(map(int, cost)), (*amounts(price[0]), int(duration[1]) if duration else 0))
            compared += 1
            if eligibility != '-':
                for flag, (valid, levels) in zip(eligibility, prerequisites(name, obj), strict=True):
                    check(f'{name} at {levels}', flag == '1', valid)
                    gates += 1
    check('Unmatched prices', list(entries), [])
    cfg = read(folder/'obj_army_dumptruck.cfg')
    return compared, gates, amounts(blocks(cfg, 'Capacity')[0])


def layout(path):
    for line in path.read_text().splitlines():
        if line and not line.startswith('#'):
            model, x, z, yaw, kind, stock = line.split()
            yield model, float(x), float(z), float(yaw), kind, int(stock)


def compare_yard(base, maps, key, bank):
    mission, north = {'hill': ('4koth.x', 496), 'hose': ('4hose.x', 512)}[key]
    field = base/'missions/mp'/mission
    check(f'{key} banks', [amounts(b) for b in blocks(read(field/'game.cfg'), 'Storage')], [bank]*4)
    resources = base/'base.x/objects/resource/configs'
    definitions = {'gnome': ('prop', 0)}
    for file in resources.glob('*/*.cfg'):
        text = read(file)
        name = re.search(r'CreateObjectType\("resource\.(\w+)",\s*"Source"', text)
        if name and 'Capacity(' in text:
            stock = int(re.search(r'Capacity\((\d+)\)', text)[1])
            kind = 'energy' if 'Resource("Electricity"' in text else 'plastik'
            definitions[name[1]] = kind, stock

    expected = []
    for obj in read(field/'objects.cfg').split('CreateObject("')[1:]:
        kind = obj.split('"')[0]
        if not kind.startswith('resource.') and kind != 'yard.prop.gnome':
            continue
        name = kind.split('.')[-1]
        # Transform the original position and basis independently of
        # the converter. One game metre is two PC world units.
        pos, right = re.findall(r'(?:Pos|Right)\(([^)]+)\)', obj)[:2]
        x, _, z = map(float, pos.split(','))
        rx, _, rz = map(float, right.split(','))
        expected.append((name, (x-512)/2, (north-z)/2, round(math.atan2(rz, rx), 5), *definitions[name]))
    expected.sort(key=lambda row: row[0]=='gnome')
    actual = list(layout(maps/(key+'.txt')))
    check(f'{key} rows', len(actual), len(expected))
    for i, (got, want) in enumerate(zip(actual, expected)):
        check(f'{key} row {i+1}', got, want)
    return len(actual)


def compare_range(maps):
    # The custom yard has no PC equivalent. Check rotational fairness.
    cells = {(x, z): (name, kind, amount)
             for name, x, z, _, kind, amount in layout(maps/'range.txt')}
    check('Range deposits', len(cells), 24)
    for (x, z), value in cells.items():
        check(f'Range rotation at {x}, {z}', cells.get((-z, x)), value)
    for material, total in [('plastik', 84000), ('energy', 32000)]:
        check(f'Range {material}', sum(a for _, k, a in cells.values() if k == material), total)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=root/'assets/ripp/army_men_rts/extracted')
    parser.add_argument('--maps', type=Path, default=build/'assets/maps')
    args = parser.parse_args()
    folder = args.source/'base.x/objects/army/configs'
    if not (folder/'obj_army.cfg').is_file():
        parser.error('Provide the extracted directory containing base.x and missions via --source')
    entries = {}
    maps = set()
    for line in subprocess.check_output([link('price_list')], text=True).splitlines():
        key, *values = line.split()
        if key == 'map':
            level, p, e = values
            maps.add(level)
            if level == 'range':
                compare_range(args.maps)
                print('Range matches all four rotations and both resource totals')
            else:
                count = compare_yard(args.source, args.maps, level, (int(p), int(e)))
                print(f'{level} matches all four banks and {count} object records')
        elif key == 'capacity':
            capacity = int(values[0])
        else:
            entries[key] = values
    check('Map catalog', maps, {'hill', 'hose', 'range'})
    prices, gates, expected = compare_orders(folder, entries)
    check('Truck capacity', (capacity, capacity), expected)
    print(f'Checked {prices} prices and times, {gates} production states and both cargo limits')


if __name__ == '__main__':
    main()
