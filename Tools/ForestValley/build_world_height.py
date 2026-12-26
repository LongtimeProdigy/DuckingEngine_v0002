"""ForestValley 전체 8192 m 월드의 높이맵을 만든다.

식생을 직접 배치해 둔 계곡(AUTHORED_BOX)은 기존 쿠킹 데이터의 정수 높이를 그대로 유지하고,
나머지는 침식된 사면을 흉내 내는 미분 감쇠 노이즈와 물의 흐름을 따라 깎은 골짜기로 산줄기, 골짜기, 완만한 초지를 채운다.

사용법: python build_world_height.py <기존 terrain.xml> <출력 폴더> [--preview]
출력: height_16k.png (16385x16385 Gray16, TerrainCooker 입력), height_4m.npy, flow_4m.npy
"""
import heapq, os, sys
import numpy as np
from terrain_common import *

SEED = 20261224
AUTHORED_BOX = (750.0, 1425.0, 1070.0, 1650.0)
# 동쪽 원본에는 바로 옆에 절벽이 있어 좁게 섞는다.
AUTHORED_FADE = (400.0, 170.0, 400.0, 380.0)
EDGE_HEIGHT = 7.0
NEIGHBORS = [(-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (-1, 1), (0, 1), (1, 1)]


def fill_depressions(h):
    """Priority-Flood. 모든 셀이 월드 가장자리로 흘러 나가도록 웅덩이를 아주 완만한 경사로 채운다."""
    # 바깥에 닫힌 셀을 한 겹 둘러 이웃 접근의 범위 검사를 없앤다.
    n = h.shape[0] + 2
    flat = np.pad(h, 1).ravel().tolist()
    closed = np.ones((n, n), np.uint8)
    closed[2:-2, 2:-2] = 0
    border = closed.copy()
    border[0] = border[-1] = border[:, 0] = border[:, -1] = 0
    heap = [(flat[index], index) for index in np.flatnonzero(border).tolist()]
    closed = bytearray(closed.tobytes())
    heapq.heapify(heap)
    offsets = [dz * n + dx for dx, dz in NEIGHBORS]
    pop, push = heapq.heappop, heapq.heappush
    while heap:
        level, index = pop(heap)
        level += 0.002
        for offset in offsets:
            k = index + offset
            if closed[k]:
                continue
            closed[k] = 1
            if flat[k] < level:
                flat[k] = level
            push(heap, (flat[k], k))
    return np.array(flat, np.float64).reshape(n, n)[1:-1, 1:-1]


def flow_area(h, cell):
    """셀마다 상류 유역 면적(m2)을 구한다. 이웃 하류 셀들에 경사 비율로 나눠 보내 격자 방향이 드러나지 않게 한다."""
    n = h.shape[0]
    index = np.arange(n * n).reshape(n, n)[1:-1, 1:-1]
    weights, targets = [], []
    for dx, dz in NEIGHBORS:
        length = 2 ** 0.5 if dx and dz else 1.0
        weights.append(np.maximum((h[1:-1, 1:-1] - h[1 + dz:n - 1 + dz, 1 + dx:n - 1 + dx]) / length, 0) ** 1.5)
        targets.append(dz * n + dx)
    weights = np.stack(weights, -1).reshape(-1, 8)
    weights /= np.maximum(weights.sum(1, keepdims=True), 1e-12)
    table = dict(zip(index.ravel().tolist(), weights.tolist()))
    area = [cell * cell] * (n * n)
    for k in np.argsort(-h.ravel(), kind="stable").tolist():
        row = table.get(k)
        if row is None:
            continue
        amount = area[k]
        for weight, offset in zip(row, targets):
            if weight > 0:
                area[k + offset] += amount * weight
    return np.array(area).reshape(n, n)


def blur(a, iterations):
    for _ in range(iterations):
        for axis in (0, 1):
            p = np.concatenate([a.take([0], axis), a, a.take([-1], axis)], axis)
            a = 0.25 * p.take(range(0, a.shape[axis]), axis) + 0.5 * a + 0.25 * p.take(range(2, a.shape[axis] + 2), axis)
    return a


def noise_with_gradient(x, z, seed):
    """-1~1 격자 노이즈와 그 x, z 미분."""
    table = np.random.default_rng(seed).random((256, 256)) * 2 - 1
    ix, iz = np.floor(x).astype(np.int32), np.floor(z).astype(np.int32)
    fx, fz = x - ix, z - iz
    ux, uz = fx ** 3 * (fx * (fx * 6 - 15) + 10), fz ** 3 * (fz * (fz * 6 - 15) + 10)
    dux, duz = 30 * fx ** 2 * (fx - 1) ** 2, 30 * fz ** 2 * (fz - 1) ** 2
    a, b = table[iz & 255, ix & 255], table[iz & 255, (ix + 1) & 255]
    c, d = table[(iz + 1) & 255, ix & 255], table[(iz + 1) & 255, (ix + 1) & 255]
    k = a - b - c + d
    return a + (b - a) * ux + (c - a) * uz + k * ux * uz, dux * (b - a + k * uz), duz * (c - a + k * ux)


def eroded_fbm(x, z, wavelength, octaves, seed):
    """이미 가파른 곳에서 다음 옥타브를 줄여, 능선은 거칠고 골짜기는 매끈하게 만드는 노이즈(-1~1 부근)."""
    c, s = 0.8, 0.6
    px, pz = x / wavelength, z / wavelength
    total, dx, dz, amplitude = 0.0, 0.0, 0.0, 0.5
    # 누적 회전과 확대를 되돌려 미분을 원래 축에 맞춘다.
    m = np.eye(2)
    for octave in range(octaves):
        n, nx, nz = noise_with_gradient(px + 31.7 * octave, pz + 11.9 * octave, seed + octave)
        gx, gz = nx * m[0, 0] + nz * m[1, 0], nx * m[0, 1] + nz * m[1, 1]
        dx, dz = dx + amplitude * gx, dz + amplitude * gz
        total = total + amplitude * n / (1 + 0.9 * (dx * dx + dz * dz))
        amplitude *= 0.5
        px, pz = (px * c - pz * s) * 2, (px * s + pz * c) * 2
        m = np.array([[c, -s], [s, c]]) @ m
    return total


def main(manifest, output):
    os.makedirs(output, exist_ok=True)
    world = CookedWorld(manifest)
    original = world.overview().astype(np.float64)

    x, z = grid(2049)
    warp_x = x + 380 * fbm(x, z, 2100, 4, SEED + 100)
    warp_z = z + 380 * fbm(x, z, 2100, 4, SEED + 200)
    mountain = smoothstep(-0.20, 0.50, fbm(warp_x, warp_z, 2900, 3, SEED))
    # 축마다 따로 낮춘 값을 곱해 모서리에 대각선 주름이 생기지 않게 한다.
    coast = 170 * fbm(x, z, 900, 4, SEED + 900) + 60
    inland = 1.0
    for axis in (x, z):
        inland = inland * smoothstep(0, 800, axis - WORLD_MIN + coast) * smoothstep(0, 800, WORLD_MIN + WORLD_SIZE - axis + coast)

    rolling = 40 + 62 * fbm(warp_x, warp_z, 1050, 4, SEED + 300) + 8 * fbm(x, z, 260, 3, SEED + 350)
    ridges = eroded_fbm(warp_x, warp_z, 1500, 10, SEED + 400)
    # 0을 지나는 선이 능선이 되도록 절댓값을 뒤집는다. 큰 산줄기와 곁가지 능선을 겹친다.
    crest = 1 - 2.4 * np.abs(eroded_fbm(warp_x + 700, warp_z - 300, 1900, 9, SEED + 450))
    spur = 1 - 2.2 * np.abs(fbm(warp_x + 40 * ridges, warp_z, 620, 4, SEED + 470))
    relief = np.maximum(0.26 + 0.50 * ridges + 0.46 * crest + 0.20 * spur, 0.05)
    h = EDGE_HEIGHT + inland * (np.maximum(rolling, 4) + 620 * mountain ** 1.2 * relief)

    weight = np.broadcast_to(box_mask(x, z, AUTHORED_BOX, AUTHORED_FADE), h.shape)
    h = h + (original - h) * weight

    # 8 m 격자에서 물길을 찾아 유역 면적에 비례하는 깊이로 골짜기를 판다.
    for depth in (1.0, 0.6):
        coarse = fill_depressions(h[::2, ::2])
        area = flow_area(coarse, 8.0)
        # 채워진 웅덩이 위의 물길은 격자 방향 직선이 되므로 파지 않는다.
        filled = blur(smoothstep(0.1, 1.5, coarse - h[::2, ::2]), 6)
        channel = blur(np.clip(np.log10(area) - 3.7, 0, 2.6) * (1 - filled), 2)
        carve = 3.0 * channel ** 1.4 + 9.0 * blur(channel, 12) + 10.0 * blur(channel, 60)
        carve = upsample(carve.astype(np.float32), 2) * depth * (0.35 + 0.9 * mountain) * inland
        h = np.maximum(h - carve * (1 - weight), 3.5)
        print("carved", carve.max(), flush=True)
    h = blur(h, 1) * (1 - weight) + h * weight

    area = upsample(np.log10(flow_area(fill_depressions(h[::2, ::2]), 8.0)).astype(np.float32), 2)
    np.save(os.path.join(output, "height_4m.npy"), h.astype(np.float32))
    np.save(os.path.join(output, "flow_4m.npy"), area)
    print("height range %.1f ~ %.1f" % (h.min(), h.max()), flush=True)
    if "--preview" not in sys.argv:
        write_full_resolution(world, h.astype(np.float32), output)


def write_full_resolution(world, h, output):
    """4 m 높이를 0.5 m로 확대하며 경사에 비례하는 미세 요철을 더하고, 계곡 원본 정수값을 되돌려 넣는다."""
    count = 16385
    gz, gx = np.gradient(h, 4.0)
    slope = np.sqrt(gx * gx + gz * gz)
    roughness = 0.10 + 1.0 * smoothstep(0.35, 0.95, slope)
    axis = np.linspace(WORLD_MIN, WORLD_MIN + WORLD_SIZE, count)
    x0, x1 = [int(round((v - WORLD_MIN) * 2)) for v in (AUTHORED_BOX[0] - AUTHORED_FADE[0], AUTHORED_BOX[1] + AUTHORED_FADE[1])]
    z0, z1 = [int(round((v - WORLD_MIN) * 2)) for v in (AUTHORED_BOX[2] - AUTHORED_FADE[2], AUTHORED_BOX[3] + AUTHORED_FADE[3])]
    authored = world.region_raw(x0, x1, z0, z1)
    result = np.empty((count, count), np.uint16)
    rows = 256
    for start in range(0, 2048, rows):
        # 행 방향 보간이 이웃 행을 참조하므로 양옆 2행을 더 읽는다.
        a, b = max(start - 2, 0), min(start + rows + 2, 2048)
        block = upsample(h[a:b + 1], 8)[(start - a) * 8:(start - a + rows) * 8 + 1]
        rough = upsample(roughness[a:b + 1], 8)[(start - a) * 8:(start - a + rows) * 8 + 1]
        r0 = start * 8
        zz = axis[r0:r0 + rows * 8 + 1][:, None]
        xx = axis[None, :]
        detail = 1.6 * fbm(xx, zz, 27, 4, SEED + 700)
        ridged = 1.5 * (0.5 - np.abs(fbm(xx + 0.35 * detail, zz, 11, 3, SEED + 800)))
        block = block + rough * detail + np.clip(rough - 0.4, 0, 1) * ridged
        block = np.maximum(block, 3.0)
        encoded = np.clip((block - HEIGHT_OFFSET) / HEIGHT_SCALE * 65535, 0, 65535)
        lo, hi = max(r0, z0), min(r0 + rows * 8, z1)
        if lo <= hi:
            weight = box_mask(axis[x0:x1 + 1][None, :], axis[lo:hi + 1][:, None], AUTHORED_BOX, AUTHORED_FADE)
            part = encoded[lo - r0:hi - r0 + 1, x0:x1 + 1]
            encoded[lo - r0:hi - r0 + 1, x0:x1 + 1] = part * (1 - weight) + authored[lo - z0:hi - z0 + 1] * weight
        result[r0:r0 + rows * 8 + 1] = np.round(encoded)
        print("full resolution rows", r0, flush=True)
    write_png(os.path.join(output, "height_16k.png"), result)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
