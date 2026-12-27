"""새 높이맵의 고도, 경사, 물길을 따라 월드 전체의 풀, 지면 색, 나무 배치를 만든다.

손으로 배치한 계곡(AUTHORED_BOX) 안은 기존 풀 맵과 지면 맵을 옮겨 쓰고 나무를 새로 심지 않는다.

사용법: python build_world_vegetation.py <새 terrain.xml> <flow_4m.npy> <기존 풀 맵.npy> <기존 지면 맵.npy> <출력 폴더>
기존 맵은 월드 (0, 0)~(2047, 2047) m를 덮는 2048x2048 RGBA uint8 배열이다.
"""
import os, sys
import numpy as np
from terrain_common import *
from build_world_height import AUTHORED_BOX, blur

SEED = 20261224
MAP_SIZE = 4096
TREE_CELL = 10.0
FULL_DETAIL_DISTANCE = 170
SHRUB_DISTANCE = 140
MODEL_DIRECTORY = "Object/Model/ForestValley/"


def bilinear(a, x, z):
    """월드 전체를 덮는 정점 격자 a를 월드 좌표에서 보간한다."""
    n = a.shape[0] - 1
    u, v = (x - WORLD_MIN) / WORLD_SIZE * n, (z - WORLD_MIN) / WORLD_SIZE * n
    i, j = np.clip(u.astype(int), 0, n - 1), np.clip(v.astype(int), 0, n - 1)
    fu, fv = u - i, v - j
    return (a[j, i] * (1 - fu) + a[j, i + 1] * fu) * (1 - fv) + (a[j + 1, i] * (1 - fu) + a[j + 1, i + 1] * fu) * fv


def forest_density(x, z, height, slope, moisture):
    """나무가 자랄 정도(0~1). 골짜기와 산허리에 숲이 모이고, 평지는 초지로 남기고, 높은 곳과 절벽은 비운다."""
    patches = fbm(x, z, 760, 4, SEED + 11) + 0.35 * fbm(x, z, 150, 3, SEED + 12)
    preference = 0.85 * smoothstep(0.10, 0.34, slope) + 0.45 * smoothstep(0.6, 1.8, moisture) - 0.10
    forest = smoothstep(0.02, 0.30, patches + preference - 0.25)
    tree_line = 345 + 70 * fbm(x, z, 420, 3, SEED + 13)
    return forest * (1 - smoothstep(-50, 50, height - tree_line)) * (1 - smoothstep(0.68, 0.86, slope)) * smoothstep(4.5, 9, height)


def main(manifest, flow_path, grass_path, coverage_path, output):
    world = CookedWorld(manifest)
    coarse = world.overview()
    gz, gx = np.gradient(coarse, 4.0)
    slope_grid = np.sqrt(gx * gx + gz * gz)
    moisture_grid = blur(np.load(flow_path), 14) - 2.6
    axis = WORLD_MIN + (np.arange(MAP_SIZE) + 0.5) * (WORLD_SIZE / MAP_SIZE)
    x, z = axis[None, :], axis[:, None]
    xx, zz = np.broadcast_to(x, (MAP_SIZE, MAP_SIZE)), np.broadcast_to(z, (MAP_SIZE, MAP_SIZE))
    height, slope, moisture = (bilinear(a, xx, zz).astype(np.float32) for a in (coarse, slope_grid, moisture_grid))
    forest = forest_density(x, z, height, slope, moisture)

    # 풀: R 밀도, G 마른 정도, B 싱싱한 정도, A 키
    rock = smoothstep(0.52, 0.80, slope + 0.10 * fbm(x, z, 24, 3, SEED + 21))
    alpine = smoothstep(260, 520, height + 60 * fbm(x, z, 300, 3, SEED + 22))
    wet = smoothstep(1.0, 2.4, moisture)
    clumps = 0.5 + 0.5 * fbm(x, z, 38, 4, SEED + 23)
    broad = 0.5 + 0.5 * fbm(x, z, 330, 4, SEED + 24)
    density = (0.58 + 0.55 * clumps) * (1 - rock) * (1 - 0.72 * alpine) * (1 - 0.62 * forest)
    dryness = np.clip(0.30 + 0.75 * (broad - 0.35) + 0.45 * alpine - 0.35 * wet, 0, 1)
    lush = np.clip(0.5 + 0.9 * (clumps - 0.5) + 0.4 * wet - 0.4 * alpine, 0, 1)
    tall = np.clip((0.50 + 0.75 * (1 - broad) * clumps + 0.25 * wet) * (1 - 0.5 * alpine) * (1 - 0.25 * forest), 0.2, 1)
    grass = np.stack([density, dryness, lush, tall], -1)
    # 지면 색: R 초지, G 숲 바닥, B 마른 정도, A 바위 노출
    coverage = np.stack([np.clip(1.15 * (1 - rock) * (1 - 0.75 * alpine) * (1 - 0.9 * forest), 0, 1), forest * (1 - rock), dryness, np.maximum(rock, 0.75 * alpine * smoothstep(0.35, 0.65, clumps))], -1)

    keep = box_mask(x, z, AUTHORED_BOX, 90.0)[..., None]
    first = MAP_SIZE // 2
    for target, path, fallback in ((grass, grass_path, None), (coverage, coverage_path, (2, 3))):
        old = np.load(path).astype(np.float32).reshape(1024, 2, 1024, 2, 4).mean((1, 3)) / 255
        if fallback:
            # 기존 지면 맵에는 마름과 바위 채널이 없다.
            old[..., fallback] = target[first:first + 1024, first:first + 1024][..., fallback]
        weight = keep[first:first + 1024, first:first + 1024]
        region = target[first:first + 1024, first:first + 1024]
        region += (old - region) * weight
    write_png(os.path.join(output, "ForestValleyWorldGrassPlacement.png"), np.round(np.clip(grass, 0, 1) * 255).astype(np.uint8))
    write_png(os.path.join(output, "forest_valley_world_ground_coverage.png"), np.round(np.clip(coverage, 0, 1) * 255).astype(np.uint8))

    # 나무: 흔든 격자 위치마다 숲 밀도를 확률로 써서 고른다.
    random = np.random.default_rng(SEED)
    count = int(WORLD_SIZE / TREE_CELL)
    cells = np.arange(count) * TREE_CELL + WORLD_MIN + 0.5 * TREE_CELL
    tx = (cells[None, :] + random.uniform(-0.46, 0.46, (count, count)) * TREE_CELL).ravel()
    tz = (cells[:, None] + random.uniform(-0.46, 0.46, (count, count)) * TREE_CELL).ravel()
    th, ts, tm = (bilinear(a, tx, tz) for a in (coarse, slope_grid, moisture_grid))
    density = forest_density(tx, tz, th, ts, tm)
    meadow = (1 - density) * smoothstep(5, 10, th) * (1 - smoothstep(300, 380, th)) * (1 - smoothstep(0.5, 0.7, ts))
    copse = smoothstep(0.42, 0.62, fbm(tx, tz, 110, 2, SEED + 31))
    outside = box_mask(tx, tz, AUTHORED_BOX, 12.0) <= 0
    chance = random.random(tx.size)
    tree = outside & (chance < 0.72 * density + meadow * (0.006 + 0.35 * copse))
    shrub = outside & ~tree & (random.random(tx.size) < 0.55 * density * (1 - density) * 4 * 0.35 + 0.05 * density + 0.10 * meadow * copse)
    fine = world.region_raw(0, 16384, 0, 16384)

    def ground(px, pz):
        return HEIGHT_OFFSET + HEIGHT_SCALE / 65535 * bilinear(fine, px, pz)

    kinds = random.random(tx.size)
    # 습한 골짜기에는 키 큰 나무, 트인 곳에는 퍼진 나무가 많다.
    tall_share = np.clip(0.25 + 0.30 * density + 0.10 * np.clip(tm, 0, 2), 0, 0.7)
    spread_share = np.clip(0.38 - 0.28 * density, 0.08, 0.4)
    models = (("BroadleafTall", tree & (kinds < tall_share), (0.80, 1.35)),
              ("BroadleafSpreading", tree & (kinds >= tall_share) & (kinds < tall_share + spread_share), (0.85, 1.40)),
              ("BroadleafRound", tree & (kinds >= tall_share + spread_share), (0.75, 1.30)),
              ("WoodlandShrub", shrub, (0.8, 1.9)))
    altitude_scale = 1 - 0.35 * smoothstep(200, 400, th)
    lines = ["<StaticMeshPlacements>"]
    for name, mask, (low, high) in models:
        index = np.flatnonzero(mask)
        is_tree = name != "WoodlandShrub"
        lines.append('\t<Model Path="%s%s.glb"%s MaximumViewDistance="%d">' % (MODEL_DIRECTORY, name, ' LowDetailPath="%s%s_Low.glb"' % (MODEL_DIRECTORY, name) if is_tree else "", FULL_DETAIL_DISTANCE if is_tree else SHRUB_DISTANCE))
        scale = random.uniform(low, high, index.size) * altitude_scale[index]
        # 경사면에서 줄기 아래쪽이 뜨지 않게 줄기 반지름만큼 내린다.
        y = ground(tx[index], tz[index]) - 0.05 - (0.45 if is_tree else 0.15) * ts[index] * scale
        yaw = random.uniform(0, 2 * np.pi, index.size)
        lines += ['\t\t<Instance X="%.2f" Y="%.2f" Z="%.2f" Yaw="%.2f" Scale="%.2f" />' % row for row in zip(tx[index], y, tz[index], yaw, scale)]
        lines.append("\t</Model>")
        print(name, index.size)
    lines.append("</StaticMeshPlacements>")
    with open(os.path.join(output, "ForestValleyWorldTrees.xml"), "w", newline="\r\n") as f:
        f.write("\n".join(lines) + "\n")
    print("forest %.1f%% grass mean %.2f rock %.1f%%" % (100 * forest.mean(), grass[..., 0].mean(), 100 * rock.mean()))


if __name__ == "__main__":
    main(*sys.argv[1:6])
