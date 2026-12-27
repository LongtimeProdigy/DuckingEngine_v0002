"""월드 나무 배치에서 숲 한 구역을 떼어 새 나무와 숲 바닥 식생으로 바꾼다.

사용법: python build_forest_section.py <terrain.xml> <build_world_vegetation.py의 출력 폴더> <출력 폴더>
출력: ForestValleyWorldTrees.xml(구역을 뺀 나무), ForestValleyForestSection.xml, 구역의 풀과 지면 색을 바꾼 두 맵
"""
import os, re, struct, sys, zlib
import numpy as np
from terrain_common import *

SECTION_BOX = (-1760.0, -1040.0, -2810.0, -2090.0)     # x0, x1, z0, z1
EDGE_FADE = 70.0
SEED = 20261225
MODEL_DIRECTORY = "Object/Model/ForestValley/"
MAP_SIZE = 4096


def read_png(path):
    """write_png가 저장한 8비트 RGBA PNG를 읽는다."""
    data = open(path, "rb").read()
    position, body = 8, []
    while position < len(data):
        length = struct.unpack(">I", data[position:position + 4])[0]
        kind, chunk = data[position + 4:position + 8], data[position + 8:position + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color = struct.unpack(">IIBB", chunk[:10])
            assert depth == 8 and color == 6
        if kind == b"IDAT":
            body.append(chunk)
        position += 12 + length
    rows = np.frombuffer(zlib.decompress(b"".join(body)), np.uint8).reshape(height, width * 4 + 1)
    assert not rows[:, 0].any(), "write_png가 저장한 파일만 읽는다"
    return rows[:, 1:].reshape(height, width, 4).copy()


def inside(x, z, margin=0.0):
    return (x >= SECTION_BOX[0] - margin) & (x < SECTION_BOX[1] + margin) & (z >= SECTION_BOX[2] - margin) & (z < SECTION_BOX[3] + margin)


def jittered(random, cell):
    """구역을 cell m 격자로 나눠 칸마다 한 점씩 흔들어 놓은 좌표를 반환한다."""
    xs, zs = np.arange(SECTION_BOX[0], SECTION_BOX[1], cell), np.arange(SECTION_BOX[2], SECTION_BOX[3], cell)
    x, z = (a.ravel() for a in np.meshgrid(xs, zs))
    return x + random.uniform(0, cell, x.size), z + random.uniform(0, cell, x.size)


def thin(x, z, keep_x, keep_z, distance):
    """(keep_x, keep_z)의 점에서 distance m 넘게 떨어진 점만 True인 배열을 반환한다."""
    buckets = {}
    for px, pz in zip(keep_x, keep_z):
        buckets.setdefault((int(px // distance), int(pz // distance)), []).append((px, pz))
    result = np.ones(x.size, bool)
    for i, (px, pz) in enumerate(zip(x, z)):
        cx, cz = int(px // distance), int(pz // distance)
        result[i] = all((px - qx) ** 2 + (pz - qz) ** 2 > distance * distance for a in (-1, 0, 1) for b in (-1, 0, 1) for qx, qz in buckets.get((cx + a, cz + b), ()))
    return result


def main(manifest, vegetation, output):
    world = CookedWorld(manifest)
    first_x, first_z = int((SECTION_BOX[0] - 8 - WORLD_MIN) * 2), int((SECTION_BOX[2] - 8 - WORLD_MIN) * 2)
    heights = HEIGHT_OFFSET + HEIGHT_SCALE / 65535 * world.region_raw(first_x, first_x + int((SECTION_BOX[1] - SECTION_BOX[0] + 16) * 2), first_z, first_z + int((SECTION_BOX[3] - SECTION_BOX[2] + 16) * 2)).astype(np.float64)

    def ground(x, z):
        u, v = (x - WORLD_MIN) * 2 - first_x, (z - WORLD_MIN) * 2 - first_z
        i, j = np.floor(u).astype(int), np.floor(v).astype(int)
        fu, fv = u - i, v - j
        return (heights[j, i] * (1 - fu) + heights[j, i + 1] * fu) * (1 - fv) + (heights[j + 1, i] * (1 - fu) + heights[j + 1, i + 1] * fu) * fv

    def gradient(x, z, reach):
        return (ground(x + reach, z) - ground(x - reach, z)) / (2 * reach), (ground(x, z + reach) - ground(x, z - reach)) / (2 * reach)

    grass = read_png(os.path.join(vegetation, "ForestValleyWorldGrassPlacement.png"))
    coverage = read_png(os.path.join(vegetation, "forest_valley_world_ground_coverage.png"))
    forest_map = coverage[..., 1].astype(np.float32) / 255
    rock_map = coverage[..., 3].astype(np.float32) / 255

    def sample(a, x, z):
        u, v = (x - WORLD_MIN) / 2 - 0.5, (z - WORLD_MIN) / 2 - 0.5
        i, j = np.floor(u).astype(int), np.floor(v).astype(int)
        fu, fv = u - i, v - j
        return (a[j, i] * (1 - fu) + a[j, i + 1] * fu) * (1 - fv) + (a[j + 1, i] * (1 - fu) + a[j + 1, i + 1] * fu) * fv

    # 월드 나무에서 구역 안의 나무와 관목을 빼고, 나무 위치만 새 나무에 물려준다.
    instance = re.compile(r'<Instance X="([^"]+)" Y="([^"]+)" Z="([^"]+)" Yaw="([^"]+)" Scale="([^"]+)"')
    inherited, kept, model = {}, [], None
    for line in open(os.path.join(vegetation, "ForestValleyWorldTrees.xml"), encoding="utf-8").read().splitlines():
        header = re.search(r'<Model Path="[^"]*/(\w+)\.glb"', line)
        if header:
            model = header.group(1)
            # 월드 전체의 나무도 바람에 흔들리게 한다.
            line = re.sub(r' WindBendMeters="[^"]*"', "", line).replace(">", ' WindBendMeters="%s">' % ("0.09" if model == "WoodlandShrub" else "0.16"))
        match = instance.search(line)
        if match and inside(float(match.group(1)), float(match.group(3))):
            inherited.setdefault(model, []).append((float(match.group(1)), float(match.group(3))))
        else:
            kept.append(line)

    random = np.random.default_rng(SEED)
    canopy = {"WoodlandTall": inherited.get("BroadleafTall", []), "WoodlandSpreading": inherited.get("BroadleafSpreading", []), "WoodlandRound": inherited.get("BroadleafRound", [])}
    all_x = np.array([p[0] for points in canopy.values() for p in points])
    all_z = np.array([p[1] for points in canopy.values() for p in points])
    print("inherited", all_x.size)
    # 숲 안쪽은 나무 사이가 5 m 안팎이 되게 채우고, 빈터는 남겨 햇빛이 바닥까지 닿게 한다.
    x, z = jittered(random, 5.5)
    glade = smoothstep(0.05, 0.40, fbm(x, z, 62, 3, SEED + 1))
    chance = 0.62 * sample(forest_map, x, z) * (1 - 0.92 * glade) * (1 - sample(rock_map, x, z))
    chosen = (random.random(x.size) < chance) & thin(x, z, all_x, all_z, 3.6)
    kinds = random.random(x.size)
    for name, low, high in (("WoodlandTall", 0, 0.58), ("WoodlandSpreading", 0.58, 0.70), ("WoodlandRound", 0.70, 1.0)):
        mask = chosen & (kinds >= low) & (kinds < high)
        canopy[name] = canopy[name] + list(zip(x[mask], z[mask]))
    tree_x = np.array([p[0] for points in canopy.values() for p in points])
    tree_z = np.array([p[1] for points in canopy.values() for p in points])

    # 심은 나무에서 수관 밀도를 구한다. 풀과 숲 바닥은 실제 나무 그늘을 따른다.
    shade = np.zeros((MAP_SIZE, MAP_SIZE), np.float32)
    reach = 5
    for px, pz in zip(tree_x, tree_z):
        i, j = int((px - WORLD_MIN) / 2), int((pz - WORLD_MIN) / 2)
        a, b = np.meshgrid(np.arange(i - reach, i + reach + 1), np.arange(j - reach, j + reach + 1))
        distance = np.hypot((a + 0.5) * 2 + WORLD_MIN - px, (b + 0.5) * 2 + WORLD_MIN - pz)
        shade[j - reach:j + reach + 1, i - reach:i + reach + 1] += 0.75 * (1 - smoothstep(2.0, 9.0, distance))
    shade = np.clip(shade, 0, 1)

    axis = WORLD_MIN + (np.arange(MAP_SIZE) + 0.5) * 2
    row = slice(int((SECTION_BOX[2] - WORLD_MIN) / 2), int((SECTION_BOX[3] - WORLD_MIN) / 2))
    column = slice(int((SECTION_BOX[0] - WORLD_MIN) / 2), int((SECTION_BOX[1] - WORLD_MIN) / 2))
    mx, mz = np.meshgrid(axis[column], axis[row])
    border = np.minimum(np.minimum(mx - SECTION_BOX[0], SECTION_BOX[1] - mx), np.minimum(mz - SECTION_BOX[2], SECTION_BOX[3] - mz))
    weight = smoothstep(0, EDGE_FADE, border)
    local = shade[row, column]
    clumps = 0.5 + 0.5 * fbm(mx, mz, 14, 3, SEED + 4)
    g = grass[row, column].astype(np.float32) / 255
    # 그늘에서는 풀이 듬성듬성하고 짧다. 빈터와 숲 가장자리에는 남긴다.
    density = g[..., 0] * (1 - weight * local * (1 - 0.30 * smoothstep(0.52, 0.72, clumps)))
    height = g[..., 3] * (1 - 0.35 * weight * local)
    dryness = g[..., 1] * (1 - 0.6 * weight * local)
    grass[row, column] = np.round(np.clip(np.stack([density, dryness, g[..., 2], height], -1), 0, 1) * 255).astype(np.uint8)
    c = coverage[row, column].astype(np.float32) / 255
    floor = np.maximum(c[..., 1], weight * local * (1 - c[..., 3]))
    c[..., 0] *= 1 - 0.95 * weight * local
    c[..., 1] = floor
    coverage[row, column] = np.round(np.clip(c, 0, 1) * 255).astype(np.uint8)
    write_png(os.path.join(output, "ForestValleyWorldGrassPlacement.png"), grass)
    write_png(os.path.join(output, "forest_valley_world_ground_coverage.png"), coverage)

    lines = ["<StaticMeshPlacements>"]

    def place(name, attributes, x, z, scale, sink, tilt=0.0):
        """sink는 땅에 묻는 깊이(m), tilt는 지면 기울기를 따라 눕히는 길이(m)이며 0이면 똑바로 세운다."""
        keep = inside(x, z) & (ground(x, z) > 1.0)
        x, z, scale = x[keep], z[keep], scale[keep]
        yaw = random.uniform(0, 2 * np.pi, x.size)
        y = ground(x, z) - sink * scale
        extra = [""] * x.size
        if tilt > 0:
            gx, gz = gradient(x, z, tilt)
            length = np.sqrt(gx * gx + gz * gz + 1)
            nx, ny, nz = -gx / length, 1 / length, -gz / length
            # yaw를 되돌린 좌표에서 위쪽 벡터가 지면 법선이 되는 roll, pitch다.
            lx, lz = nx * np.cos(yaw) - nz * np.sin(yaw), nx * np.sin(yaw) + nz * np.cos(yaw)
            extra = [' Pitch="%.3f" Roll="%.3f"' % row for row in zip(np.arctan2(lz, ny), -np.arcsin(lx))]
        lines.append('\t<Model Path="%s%s.glb"%s>' % (MODEL_DIRECTORY, name, attributes))
        lines.extend('\t\t<Instance X="%.2f" Y="%.2f" Z="%.2f" Yaw="%.2f" Scale="%.2f"%s />' % row for row in zip(x, y, z, yaw, scale, extra))
        lines.append("\t</Model>")
        print(name, x.size)

    def tree_attributes(name, medium, maximum, wind):
        return ' MediumDetailPath="%s%s_Medium.glb" MediumDetailViewDistance="%d" LowDetailPath="%s%s_Low.glb" MaximumViewDistance="%d" WindBendMeters="%s"' % (MODEL_DIRECTORY, name, medium, MODEL_DIRECTORY, name, maximum, wind)

    for name, points in canopy.items():
        px, pz = (np.array(a) for a in zip(*points))
        place(name, tree_attributes(name, 55, 190, 0.16), px, pz, random.uniform(0.78, 1.18, px.size), 0.12)

    x, z = jittered(random, 6.0)
    canopy_shade = sample(shade, x, z)
    young = (random.random(x.size) < 0.20 * canopy_shade + 0.10 * sample(forest_map, x, z)) & thin(x, z, tree_x, tree_z, 1.8)
    place("WoodlandYoung", tree_attributes("WoodlandYoung", 45, 150, 0.22), x[young], z[young], random.uniform(0.28, 1.0, young.sum()) ** 1.2, 0.1)

    def scatter(cell, chance, trunk_distance):
        x, z = jittered(random, cell)
        probability = chance(x, z, sample(shade, x, z)) * (1 - 0.8 * sample(rock_map, x, z))
        mask = random.random(x.size) < probability
        x, z = x[mask], z[mask]
        mask = thin(x, z, tree_x, tree_z, trunk_distance)
        return x[mask], z[mask]

    def fern_patches(x, z):
        return smoothstep(0.02, 0.38, fbm(x, z, 21, 3, SEED + 7))

    x, z = scatter(1.3, lambda x, z, s: 0.80 * s * fern_patches(x, z) + 0.03 * s, 0.55)
    place("ForestFern", ' MaximumViewDistance="75" WindBendMeters="0.3"', x, z, random.uniform(0.55, 1.35, x.size), 0.03, 0.5)
    x, z = scatter(1.1, lambda x, z, s: 0.35 * s * fern_patches(x, z) + 0.09 * s, 0.45)
    place("ForestFernSmall", ' MaximumViewDistance="45" WindBendMeters="0.3"', x, z, random.uniform(0.6, 1.4, x.size), 0.02, 0.4)
    x, z = scatter(1.5, lambda x, z, s: 0.70 * s, 0.3)
    place("LeafLitter", ' MaximumViewDistance="32"', x, z, random.uniform(0.8, 1.35, x.size), 0.0, 0.8)
    x, z = scatter(4.0, lambda x, z, s: 0.42 * s, 0.6)
    place("FallenTwigs", ' MaximumViewDistance="45"', x, z, random.uniform(0.6, 1.3, x.size), 0.0, 1.0)
    x, z = scatter(17.0, lambda x, z, s: 0.42 * s, 1.3)
    place("FallenLog", ' MaximumViewDistance="170"', x, z, random.uniform(0.6, 1.5, x.size), 0.03, 2.0)
    x, z = scatter(9.0, lambda x, z, s: 0.05 + 0.20 * smoothstep(0.1, 0.45, fbm(x, z, 48, 2, SEED + 9)), 1.2)
    place("ForestBoulder", ' MaximumViewDistance="220"', x, z, 0.16 + 0.85 * random.random(x.size) ** 2.6, 0.14, 0.8)
    lines.append("</StaticMeshPlacements>")
    for name, content in (("ForestValleyForestSection.xml", lines), ("ForestValleyWorldTrees.xml", kept)):
        with open(os.path.join(output, name), "w", encoding="utf-8", newline="\r\n") as f:
            f.write("\n".join(content) + "\n")


if __name__ == "__main__":
    main(*sys.argv[1:4])
