"""산악 지대용 바위 지면 텍스처(DDS)를 만든다. 원본은 CapitalCenter 공용 텍스처의 mossy_rock 4K 세트다.

사용법: python build_ground_textures.py <mossy_rock 원본 폴더> <출력 폴더>   (ffmpeg 필요)
출력: mountain_rock_albedo.dds (sRGB), mountain_rock_surface.dds (RGB 노멀, A 거칠기)
"""
import glob, os, struct, subprocess, sys
import numpy as np

SIZE = 2048


def read(path, channels):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-vf", "scale=%d:%d:flags=area" % (SIZE, SIZE), "-pix_fmt", "rgb24", "-f", "rawvideo", "-"], capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.uint8).reshape(SIZE, SIZE, 3)[..., :channels].astype(np.float32) / 255


def to_linear(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def to_srgb(c):
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * np.maximum(c, 1e-8) ** (1 / 2.4) - 0.055)


def write_dds(path, image, encode, dxgi_format):
    mips = []
    while True:
        mips.append(np.round(np.clip(encode(image), 0, 1) * 255).astype(np.uint8).tobytes())
        if image.shape[0] == 1:
            break
        n = image.shape[0] // 2
        image = image.reshape(n, 2, n, 2, 4).mean((1, 3))
    header = struct.pack("<7I44x8I5I", 124, 0x2100F, SIZE, SIZE, SIZE * 4, 0, len(mips), 32, 4, 0x30315844, 0, 0, 0, 0, 0, 0x401008, 0, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"DDS " + header + struct.pack("<5I", dxgi_format, 3, 0, 1, 0) + b"".join(mips))


def main(source, output):
    find = lambda name: glob.glob(os.path.join(source, "*mossy_rock_%s_*.png" % name))[0]
    color = to_linear(read(find("diff_png"), 3))
    luminance = (color @ np.array([0.2126, 0.7152, 0.0722], np.float32))[..., None]
    # 이끼의 형광빛 노랑을 눌러 회갈색 바위로 만든다. 평균 반사율은 마른 화강암 수준인 0.17에 맞춘다.
    color = luminance + (color - luminance) * 0.30
    color *= np.array([1.05, 1.0, 0.93], np.float32) * 0.17 / luminance.mean()
    write_dds(os.path.join(output, "mountain_rock_albedo.dds"), np.concatenate([color, np.ones_like(luminance)], -1), lambda c: np.concatenate([to_srgb(c[..., :3]), c[..., 3:]], -1), 29)
    surface = np.concatenate([read(find("nor_gl_png"), 3), read(find("rough_png"), 1)], -1)
    write_dds(os.path.join(output, "mountain_rock_surface.dds"), surface, lambda c: c, 28)
    print("mean", color.mean((0, 1)), "roughness", surface[..., 3].mean())


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
