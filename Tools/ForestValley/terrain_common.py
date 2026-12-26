"""ForestValley 월드 생성 도구의 공용 함수: PNG 입출력, 노이즈, 기존 Section 높이 읽기, 배열 확대."""
import os, struct, zlib
import xml.etree.ElementTree as ET
import numpy as np

WORLD_MIN = -4096.0
WORLD_SIZE = 8192.0
HEIGHT_OFFSET = -16.0
HEIGHT_SCALE = 768.0


def write_png(path, image):
    """uint8(회색/RGB/RGBA) 또는 uint16(회색) 배열을 PNG로 저장한다."""
    image = np.ascontiguousarray(image)
    height, width = image.shape[:2]
    channels = 1 if image.ndim == 2 else image.shape[2]
    depth = 16 if image.dtype == np.uint16 else 8
    rows = image.astype(">u2") if depth == 16 else image
    compressor = zlib.compressobj(4)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    data = []
    for y in range(height):
        data.append(compressor.compress(b"\0" + rows[y].tobytes()))
    data.append(compressor.flush())
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, depth, {1: 0, 3: 2, 4: 6}[channels], 0, 0, 0)))
        f.write(chunk(b"IDAT", b"".join(data)) + chunk(b"IEND", b""))


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def value_noise(x, z, seed):
    """0~1 범위의 부드러운 격자 노이즈. x, z는 격자 단위 좌표다."""
    table = np.random.default_rng(seed).random((256, 256), np.float32)
    ix, iz = np.floor(x).astype(np.int32), np.floor(z).astype(np.int32)
    fx, fz = (x - ix).astype(np.float32), (z - iz).astype(np.float32)
    fx = fx * fx * fx * (fx * (fx * 6 - 15) + 10)
    fz = fz * fz * fz * (fz * (fz * 6 - 15) + 10)
    a, b = table[iz & 255, ix & 255], table[iz & 255, (ix + 1) & 255]
    c, d = table[(iz + 1) & 255, ix & 255], table[(iz + 1) & 255, (ix + 1) & 255]
    return (a + (b - a) * fx) * (1 - fz) + (c + (d - c) * fx) * fz


def fbm(x, z, wavelength, octaves, seed, gain=0.5):
    """x, z(m)에서 평가한 -1~1 부근의 프랙털 노이즈. 옥타브마다 회전해 격자 방향이 드러나지 않게 한다."""
    total = np.zeros(np.broadcast(x, z).shape, np.float32)
    amplitude, weight = 1.0, 0.0
    c, s = 0.8, 0.6
    px, pz = x / wavelength, z / wavelength
    for octave in range(octaves):
        total += amplitude * (value_noise(px + 17.3 * octave, pz - 9.1 * octave, seed + octave) * 2 - 1)
        weight += amplitude
        amplitude *= gain
        px, pz = (px * c - pz * s) * 2.03, (px * s + pz * c) * 2.03
    return total / weight


def grid(count):
    """월드 전체를 count x count 샘플로 나눈 X, Z 좌표(m)."""
    axis = np.linspace(WORLD_MIN, WORLD_MIN + WORLD_SIZE, count, dtype=np.float64)
    return axis[None, :], axis[:, None]


def box_mask(x, z, box, fade):
    """box(x0, x1, z0, z1) 안은 1, 바깥으로 fade m 떨어지면 0인 가중치. fade는 변마다 (x0, x1, z0, z1) 순서로 다르게 줄 수 있다."""
    fade = np.broadcast_to(fade, 4)
    dx = np.maximum(np.maximum((box[0] - x) / fade[0], (x - box[1]) / fade[1]), 0)
    dz = np.maximum(np.maximum((box[2] - z) / fade[2], (z - box[3]) / fade[3]), 0)
    return 1 - smoothstep(0, 1, np.sqrt(dx * dx + dz * dz))


def upsample_axis(a, factor):
    """마지막 축을 Catmull-Rom으로 factor배 촘촘하게 만든다. n개 샘플이 (n-1)*factor+1개가 된다."""
    n = a.shape[-1]
    p = np.concatenate([2 * a[..., :1] - a[..., 1:2], a, 2 * a[..., -1:] - a[..., -2:-1]], -1)
    out = np.empty(a.shape[:-1] + ((n - 1) * factor + 1,), np.float32)
    p0, p1, p2, p3 = p[..., :-3], p[..., 1:-2], p[..., 2:-1], p[..., 3:]
    for i in range(factor):
        t = i / factor
        out[..., i:-1:factor] = p1 + 0.5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)))
    out[..., -1] = a[..., -1]
    return out


def upsample(a, factor):
    return upsample_axis(upsample_axis(a, factor).T, factor).T


class CookedWorld:
    """쿠킹된 terrain.xml에서 높이(m)를 읽는다."""

    def __init__(self, manifest):
        self.directory = os.path.dirname(manifest)
        self.root = ET.parse(manifest).getroot()
        self.offset, self.scale = float(self.root.get("HeightOffset")), float(self.root.get("HeightScale"))
        self.sections = {(int(e.get("X")), int(e.get("Z"))): e.get("Archive") for e in self.root}

    def _blocks(self, section, lods):
        with open(os.path.join(self.directory, self.sections[section]), "rb") as f:
            count = struct.unpack("<8s6I3fI2Q", f.read(64))[6]
            directory = [struct.unpack("<6I2Q", f.read(40)) for _ in range(count)]
            for index, block in enumerate(directory):
                if (index == 0) == lods:
                    if index and block[2] != 0:
                        break
                    f.seek(block[6])
                    yield block, np.frombuffer(f.read(block[3] * block[4] * 2), "<u2").reshape(block[4], block[3])

    def overview(self):
        """전체 월드의 4 m 간격 높이."""
        out = np.zeros((2049, 2049), np.float32)
        for (sx, sz) in self.sections:
            for _, data in self._blocks((sx, sz), True):
                out[sz * 256:sz * 256 + 257, sx * 256:sx * 256 + 257] = self.offset + self.scale / 65535 * data
        return out

    def region_raw(self, x0, x1, z0, z1):
        """LOD0 샘플 인덱스 범위 [x0, x1], [z0, z1]의 저장 정수값."""
        out = np.zeros((z1 - z0 + 1, x1 - x0 + 1), np.uint16)
        for sz in range(z0 // 2048, min(z1 // 2048, 7) + 1):
            for sx in range(x0 // 2048, min(x1 // 2048, 7) + 1):
                for block, data in self._blocks((sx, sz), False):
                    ox, oz = sx * 2048 + block[0] * 128, sz * 2048 + block[1] * 128
                    a, b, c, d = max(ox, x0), min(ox + 128, x1), max(oz, z0), min(oz + 128, z1)
                    if a <= b and c <= d:
                        out[c - z0:d - z0 + 1, a - x0:b - x0 + 1] = data[c - oz:d - oz + 1, a - ox:b - ox + 1]
        return out
