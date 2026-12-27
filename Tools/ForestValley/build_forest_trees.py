"""TreeSmall02의 스캔 재질로 숲용 활엽수의 근거리·중거리 GLB를 만든다.

잎이 달린 가지 끝을 오려 카드 텍스처로 굽고, 새로 만든 줄기와 가지에 단다.

사용법: blender -b --python build_forest_trees.py -- <TreeSmall02.glb> <출력 폴더>
출력: Woodland<종류>.glb, Woodland<종류>_Medium.glb
"""
import math, os, sys, tempfile
import bpy, bmesh
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from glb_common import *

SPRAY_CELL = 1024
SPRAY_RADIUS = 0.46             # 원본에서 오려 내는 잎 뭉치의 반지름(m)
LEAF_ALPHA_CUTOFF = 0.4
LEAF_TRANSMISSION = 0.45
LEAF_TINT = np.array((1.12, 1.05, 0.62))    # 원본 잎은 푸른 기가 강해 햇빛을 받은 숲의 황록색으로 옮긴다.
BARK_METERS_PER_TILE = 0.9
GOLDEN_ANGLE = math.pi * (3 - math.sqrt(5))

# height 전체 높이, radius 가슴 높이 줄기 반지름, crown 수관이 시작되는 높이 비율, spread 가장 긴 가지 길이,
# rise 가지가 위로 향하는 정도, peak 가지가 가장 긴 수관 내 위치, limbs 굵은 가지 수
SPECIES = {
    "WoodlandTall": dict(seed=11, height=19.0, radius=0.27, crown=0.42, spread=4.2, rise=0.75, peak=0.30, limbs=34, lean=0.5),
    "WoodlandSpreading": dict(seed=23, height=13.5, radius=0.31, crown=0.27, spread=6.0, rise=0.50, peak=0.25, limbs=30, lean=0.8),
    "WoodlandRound": dict(seed=37, height=16.0, radius=0.25, crown=0.33, spread=4.7, rise=0.62, peak=0.38, limbs=32, lean=0.7),
    "WoodlandYoung": dict(seed=53, height=8.0, radius=0.085, crown=0.28, spread=2.1, rise=0.85, peak=0.30, limbs=22, lean=0.5),
}


def bake_sprays(source):
    """잎이 많은 가지 끝 네 곳을 위에서 내려다본 색, 알파, 접선 공간 법선으로 굽는다."""
    scene = reset_scene()
    bpy.ops.import_scene.gltf(filepath=source)
    tree = next(o for o in scene.objects if o.type == "MESH")
    tree.data.transform(tree.matrix_world)
    tree.matrix_world = Matrix.Identity(4)
    textures = {}
    for material in tree.data.materials:
        shader = next(n for n in material.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
        color = shader.inputs["Base Color"].links[0].from_node
        bump = shader.inputs["Normal"].links[0].from_node.inputs["Color"].links[0].from_node
        textures[material.name.split("_")[-1]] = (image_array(color.image), image_array(bump.image))

    scene.render.engine = "CYCLES"
    scene.cycles.samples = 32
    scene.cycles.use_denoising = False
    scene.cycles.transparent_max_bounces = 64
    scene.render.film_transparent = True
    scene.render.resolution_x = scene.render.resolution_y = SPRAY_CELL
    scene.view_settings.view_transform = "Raw"
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_mode = "RGBA"

    leaf_slot = next(i for i, m in enumerate(tree.data.materials) if "leaves" in m.name)
    slots = np.empty(len(tree.data.polygons), np.int32)
    tree.data.polygons.foreach_get("material_index", slots)
    centers = np.empty(len(tree.data.polygons) * 3, np.float32)
    tree.data.polygons.foreach_get("center", centers)
    centers = centers.reshape(-1, 3)
    leaves = centers[slots == leaf_slot]
    axis = np.median(leaves, 0)
    # 수관 바깥쪽에서 잎이 많고 서로 떨어진 곳을 고른다.
    random = np.random.default_rng(5)
    candidates = leaves[random.choice(len(leaves), 700, replace=False)]
    outward = np.linalg.norm(candidates[:, :2] - axis[:2], axis=1)
    counts = np.array([(np.linalg.norm(leaves - c, axis=1) < SPRAY_RADIUS).sum() for c in candidates])
    score = counts * np.clip(outward / 1.1, 0.2, 1)
    chosen = []
    for index in np.argsort(-score):
        if all(np.linalg.norm(candidates[index] - candidates[k]) > SPRAY_RADIUS * 1.7 for k in chosen):
            chosen.append(index)
        if len(chosen) == 4:
            break

    camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = SPRAY_RADIUS * 2.06
    scene.collection.objects.link(camera)
    scene.camera = camera

    def set_output(mode):
        for material in tree.data.materials:
            nodes, links = material.node_tree.nodes, material.node_tree.links
            output = next(n for n in nodes if n.type == "OUTPUT_MATERIAL")
            shader = next(n for n in nodes if n.type == "BSDF_PRINCIPLED")
            emission = nodes.new("ShaderNodeEmission")
            if mode == "color":
                links.new(shader.inputs["Base Color"].links[0].from_socket, emission.inputs["Color"])
            else:
                transform = nodes.new("ShaderNodeVectorTransform")
                transform.vector_type, transform.convert_from, transform.convert_to = "NORMAL", "WORLD", "CAMERA"
                geometry = nodes.new("ShaderNodeNewGeometry")
                links.new(geometry.outputs["Normal"], transform.inputs[0])
                scale = nodes.new("ShaderNodeVectorMath")
                scale.operation = "MULTIPLY_ADD"
                # Blender 카메라 공간은 렌더 노드에서 +Z가 시선 앞쪽이므로 접선 공간에 맞게 뒤집는다.
                scale.inputs[1].default_value, scale.inputs[2].default_value = (0.5, 0.5, -0.5), (0.5, 0.5, 0.5)
                links.new(transform.outputs[0], scale.inputs[0])
                links.new(scale.outputs[0], emission.inputs["Color"])
            alpha = shader.inputs["Alpha"]
            if alpha.links:
                mix, clear = nodes.new("ShaderNodeMixShader"), nodes.new("ShaderNodeBsdfTransparent")
                links.new(alpha.links[0].from_socket, mix.inputs[0])
                links.new(clear.outputs[0], mix.inputs[1])
                links.new(emission.outputs[0], mix.inputs[2])
                links.new(mix.outputs[0], output.inputs["Surface"])
            else:
                links.new(emission.outputs[0], output.inputs["Surface"])

    full = tree.data
    pieces = []
    for index in chosen:
        center = candidates[index]
        # 둥글게 자르면 네모난 카드 경계가 드러나지 않는다. 굵은 가지는 카드에 넣지 않는다.
        keep = (np.linalg.norm(centers - center, axis=1) < SPRAY_RADIUS) & ((slots == leaf_slot) | (np.linalg.norm(centers - center, axis=1) < SPRAY_RADIUS * 0.8))
        mesh = full.copy()
        editable = bmesh.new()
        editable.from_mesh(mesh)
        editable.faces.ensure_lookup_table()
        bmesh.ops.delete(editable, geom=[f for f in editable.faces if not keep[f.index]], context="FACES")
        editable.to_mesh(mesh)
        editable.free()
        pieces.append((mesh, Vector(center)))

    cells = []
    for mode in ("color", "normal"):
        set_output(mode)
        for mesh, center in pieces:
            tree.data = mesh
            camera.matrix_world = Matrix.Translation(center + Vector((0, 0, 10)))
            path = os.path.join(tempfile.gettempdir(), "dk_spray.exr")
            scene.render.filepath = path
            bpy.ops.render.render(write_still=True)
            image = bpy.data.images.load(path, check_existing=False)
            image.colorspace_settings.name = "Non-Color"
            cells.append(image_array(image).copy())
            bpy.data.images.remove(image)
    colors, normals = cells[:4], cells[4:]
    print("SPRAYS coverage", [round(float((c[..., 3] > LEAF_ALPHA_CUTOFF).mean()), 2) for c in colors])

    def atlas(parts):
        return np.concatenate([np.concatenate(parts[0:2], 1), np.concatenate(parts[2:4], 1)], 0)

    color, normal = atlas(colors), atlas(normals)
    alpha = color[..., 3:4]
    filled = spread_color(color[..., :3], alpha)
    vectors = normal[..., :3] / np.maximum(normal[..., 3:4], 1e-4) * 2 - 1
    vectors[vectors[..., 2] < 0] *= -1
    vectors = np.where(alpha > 0.05, vectors, (0, 0, 1))
    vectors[..., :2] *= 0.8
    vectors /= np.maximum(np.linalg.norm(vectors, axis=-1, keepdims=True), 1e-5)
    leaf_color = np.concatenate([linear_to_srgb(filled * LEAF_TINT), alpha], -1)
    leaf_normal = np.concatenate([vectors * 0.5 + 0.5, np.ones_like(alpha)], -1)
    return leaf_color, leaf_normal, textures["branches"], textures["trunk"]


def spread_color(color, alpha):
    """투명한 곳까지 잎 색을 번지게 해 밉맵에서 검은 테두리가 생기지 않게 한다. color는 알파가 곱해진 값이다."""
    levels = [(color, alpha)]
    while levels[-1][0].shape[0] > 1:
        levels.append((halve(levels[-1][0]), halve(levels[-1][1])))
    result = levels[-1][0] / np.maximum(levels[-1][1], 1e-6)
    for c, a in reversed(levels[:-1]):
        result = result.repeat(2, 0).repeat(2, 1)
        k = np.clip(a * 4, 0, 1)
        result = result * (1 - k) + c / np.maximum(a, 1e-6) * k
    return result


def unit(v):
    return v / max(np.linalg.norm(v), 1e-9)


def grow_path(random, start, direction, length, segments, wander, lift):
    """시작점에서 방향을 조금씩 바꾸며 자라는 가지의 중심선을 만든다. lift는 끝으로 갈수록 위로 휘는 정도다."""
    points, heading = [np.array(start, float)], unit(np.array(direction, float))
    for _ in range(segments):
        heading = unit(heading + random.normal(0, wander, 3) + np.array((0, 0, lift / segments)))
        points.append(points[-1] + heading * (length / segments))
    return np.array(points)


def add_tube(builder, path, radii, sides, material, uv_offset, flare=None):
    """중심선을 따라 끝이 가늘어지는 관을 만든다. 껍질 무늬의 크기는 굵기와 관계없이 일정하다."""
    tangents = np.gradient(path, axis=0)
    tangents /= np.maximum(np.linalg.norm(tangents, axis=1, keepdims=True), 1e-9)
    side = unit(np.cross(tangents[0], (0.0, 1.0, 0.0) if abs(tangents[0][1]) < 0.9 else (1.0, 0.0, 0.0)))
    repeat = max(1, round(2 * math.pi * radii[0] / BARK_METERS_PER_TILE))
    angles = np.linspace(0, 2 * math.pi, sides + 1)
    travelled = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    rings, normals, uvs = [], [], []
    for i, point in enumerate(path):
        side = unit(side - tangents[i] * np.dot(side, tangents[i]))
        up = np.cross(tangents[i], side)
        outward = np.cos(angles)[:, None] * side + np.sin(angles)[:, None] * up
        shape = np.ones(sides + 1) if flare is None else flare(angles, point[2])
        rings.append(point + outward * (radii[i] * shape)[:, None])
        normals.append(outward)
        # 작은 가지는 껍질 텍스처의 일부만 감아 무늬가 눌리지 않게 한다.
        around = repeat if radii[0] > 0.1 else max(0.12, 2 * math.pi * radii[0] / BARK_METERS_PER_TILE)
        uvs.append(np.stack([angles / (2 * math.pi) * around + uv_offset, np.full(sides + 1, travelled[i] / BARK_METERS_PER_TILE)], -1))
    rings, normals = np.array(rings), np.array(normals)
    if flare is not None:
        # 뿌리 쪽 굴곡이 명암에 드러나도록 실제 면에서 법선을 다시 구한다.
        around = np.roll(rings[:, :-1], -1, 1) - np.roll(rings[:, :-1], 1, 1)
        along = np.gradient(rings[:, :-1], axis=0)
        normals = np.cross(around, along)
        normals *= np.sign((normals * (rings[:, :-1] - path[:, None])).sum(-1, keepdims=True))
        normals = np.concatenate([normals, normals[:, :1]], 1)
    faces = []
    columns = sides + 1
    for i in range(len(path) - 1):
        for j in range(sides):
            a, b, c, d = i * columns + j, i * columns + j + 1, (i + 1) * columns + j + 1, (i + 1) * columns + j
            faces += [(a, b, c), (a, c, d)]
    builder.add(rings, normals, uvs, faces, material)


def add_spray(builder, random, center, outward, size, crown_center, material):
    """잎 뭉치 카드를 단다. 가운데가 솟은 판이라 옆에서도 납작해 보이지 않는다."""
    heading = unit(outward + random.normal(0, 0.35, 3))
    normal = unit(np.array((0, 0, 1.0)) + random.normal(0, 0.85, 3) + 0.55 * outward)
    side = unit(np.cross(normal, heading))
    heading = np.cross(side, normal)
    cell = random.integers(4)
    base = np.array((cell % 2, cell // 2)) * 0.5
    turn = random.integers(4)
    half = size / 2
    droop = size * random.uniform(0.10, 0.24)
    corners, uvs = [], []
    for v in (-1, 0, 1):
        for u in (-1, 0, 1):
            corners.append(center + side * (u * half) + heading * (v * half) - normal * (droop * (u * u + v * v) * 0.5))
            tu, tv = u, v
            for _ in range(turn):
                tu, tv = -tv, tu
            uvs.append(base + 0.25 + np.array((tu, tv)) * 0.246)
    corners = np.array(corners)
    # 수관 중심에서 퍼지는 법선을 섞어, 카드마다 명암이 튀지 않고 수관 전체가 둥글게 보이게 한다.
    puffed = corners - crown_center
    puffed /= np.maximum(np.linalg.norm(puffed, axis=1, keepdims=True), 1e-6)
    front = puffed * 0.75 + normal * 0.6 + np.array((0, 0, 0.25))
    faces = []
    for y in range(2):
        for x in range(2):
            a = y * 3 + x
            faces += [(a, a + 1, a + 4), (a, a + 4, a + 3)]
    faces = np.array(faces)
    edge = np.cross(corners[1] - corners[0], corners[3] - corners[0])
    if np.dot(edge, normal) < 0:
        faces = faces[:, ::-1]
    builder.add(corners, front, uvs, faces, material)
    # 엔진이 뒷면을 버리므로 반대쪽 면도 넣는다.
    builder.add(corners, front, uvs, faces[:, ::-1], material)


def build_tree(name, medium):
    """같은 시드로 뼈대를 만들므로 근거리와 중거리 모델의 윤곽이 같다."""
    s = SPECIES[name]
    random = np.random.default_rng(s["seed"])
    detail = np.random.default_rng(s["seed"] + 1000)
    builder = MeshBuilder()
    height, radius = s["height"], s["radius"]
    lean = random.uniform(-1, 1, 2) * s["lean"]
    count = 30
    levels = np.concatenate([[-0.45, -0.1, 0.08, 0.2, 0.36, 0.58, 0.9, 1.35], np.linspace(2.0, height, count - 8)])
    wave = random.uniform(0, 2 * math.pi, 4)
    t = np.clip(levels / height, 0, 1)
    trunk = np.stack([lean[0] * t ** 1.5 + 0.018 * height * np.sin(5.1 * t + wave[0]) * t ** 0.6 + 0.006 * height * np.sin(13 * t + wave[1]) * t,
                      lean[1] * t ** 1.5 + 0.018 * height * np.sin(4.3 * t + wave[2]) * t ** 0.6 + 0.006 * height * np.sin(11 * t + wave[3]) * t, levels], -1)
    trunk_radii = radius * np.maximum((1 - t) ** 0.85, 0.02) * 1.06
    lobes = random.integers(4, 7)
    phases = random.uniform(0, 2 * math.pi, 3)

    def flare(angles, z):
        """밑동이 뿌리 방향으로 갈라져 퍼지고, 위로는 둥근 줄기가 되는 반지름 배율이다."""
        root = math.exp(-max(z + 0.1, 0) / 0.42)
        lobe = 0.5 + 0.5 * np.cos(lobes * angles + phases[0] + 0.7 * np.sin(angles + phases[1]))
        ridges = 0.035 * np.sin(3 * angles + phases[2] + z * 0.9) + 0.02 * np.sin(7 * angles - z * 1.7)
        return 1 + root * (0.10 + 0.95 * lobe ** 3) + ridges

    add_tube(builder, trunk, trunk_radii, 12 if medium else 26, 0, 0.0, flare)

    def at_height(z):
        return np.array([np.interp(z, levels, trunk[:, k]) for k in range(3)]), np.interp(z, levels, trunk_radii)

    crown_low = s["crown"] * height
    crown_center = np.array((*at_height(crown_low + (height - crown_low) * 0.45)[0][:2], crown_low + (height - crown_low) * 0.4))
    sprays = []
    size = 1.30 if height > 10 else 0.85
    azimuth = random.uniform(0, 2 * math.pi)
    for i in range(s["limbs"]):
        position = (i + random.uniform(0.1, 0.9)) / s["limbs"]
        z = crown_low + (height - crown_low) * 0.96 * position
        start, trunk_radius = at_height(z)
        azimuth += GOLDEN_ANGLE + random.normal(0, 0.35)
        envelope = position / s["peak"] if position < s["peak"] else (1 - position) / (1 - s["peak"])
        length = s["spread"] * (0.34 + 0.66 * max(envelope, 0) ** 0.7) * random.uniform(0.75, 1.15)
        rise = s["rise"] * (0.35 + 1.2 * position) * random.uniform(0.7, 1.3)
        direction = np.array((math.cos(azimuth), math.sin(azimuth), rise))
        limb = grow_path(random, start, direction, length, 7, 0.13, 0.25)
        limb_radius = min(trunk_radius * 0.62, 0.021 * length + 0.012)
        add_tube(builder, limb, np.linspace(limb_radius, 0.008, 8), 5 if medium else 8, 1, detail.random())
        branches = max(4, int(length * 2.3))
        for k in range(branches):
            along = 0.22 + 0.78 * (k + random.random()) / branches
            base = np.array([np.interp(along * 7, np.arange(8), limb[:, a]) for a in range(3)])
            heading = unit(limb[min(int(along * 7) + 1, 7)] - limb[int(min(along * 7, 6.99))])
            turn = (1 if k % 2 else -1) * random.uniform(0.5, 1.15)
            flat = np.array((heading[0] * math.cos(turn) - heading[1] * math.sin(turn), heading[0] * math.sin(turn) + heading[1] * math.cos(turn), heading[2] + random.uniform(-0.25, 0.45)))
            twig_length = length * 0.34 * (1.25 - 0.7 * along) * random.uniform(0.7, 1.3) + 0.25
            twig = grow_path(random, base, flat, twig_length, 4, 0.18, 0.1)
            if not medium or k % 2 == 0:
                add_tube(builder, twig, np.linspace(max(0.007, limb_radius * 0.38 * (1.15 - along)), 0.003, 5), 3 if medium else 4, 1, detail.random())
            leaf_count = max(2, int(round(twig_length / (0.42 * size))))
            for m in range(leaf_count):
                point = np.array([np.interp(4 * (0.3 + 0.7 * (m + 1) / leaf_count), np.arange(5), twig[:, a]) for a in range(3)])
                sprays.append((point + random.normal(0, 0.11 * size, 3), unit(twig[-1] - twig[0]), size * random.uniform(0.8, 1.2)))
    # 수관 아래 줄기에는 햇빛을 잃고 말라 부러진 짧은 가지를 남긴다.
    for i in range(5):
        z = random.uniform(0.18 * height, crown_low * 1.05)
        start, trunk_radius = at_height(z)
        angle = random.uniform(0, 2 * math.pi)
        length = random.uniform(0.25, 1.1)
        stub = grow_path(random, start, (math.cos(angle), math.sin(angle), random.uniform(-0.1, 0.5)), length, 3, 0.2, 0)
        add_tube(builder, stub, np.linspace(min(0.035, trunk_radius * 0.3), 0.009, 4), 4, 1, detail.random())
    for index, (point, outward, spray_size) in enumerate(sprays):
        # 중거리에서는 카드를 솎고 남은 카드를 키워 수관의 빽빽함을 유지한다.
        if medium and index % 5 >= 2:
            continue
        add_spray(builder, detail, point, outward, spray_size * (1.42 if medium else 1.0), crown_center, 2)
    return builder


def main(source, output):
    leaf_color, leaf_normal, branch, trunk = bake_sprays(source)
    reset_scene()
    for quality in ("near", "medium"):
        medium = quality == "medium"
        if medium:
            alpha = leaf_color[..., 3:4]
            leaf_color = np.concatenate([halve(leaf_color[..., :3]), halve(alpha)], -1)
            leaf_normal = halve(leaf_normal)
            branch = tuple(halve(a) for a in branch)
        # TreeSmall02의 가지 껍질은 타일로 이어지므로 줄기에도 쓴다.
        bark_color, bark_normal = save_image("bark_" + quality, branch[0], True), save_image("bark_normal_" + quality, branch[1], False)
        materials = [make_material("BarkTrunk", bark_color, bark_normal, 0.92), make_material("BarkBranch", bark_color, None, 0.92),
                     make_material("Foliage", save_image("leaf_" + quality, leaf_color, True), save_image("leaf_normal_" + quality, leaf_normal, False), 0.88, True, LEAF_TRANSMISSION)]
        for i, name in enumerate(("BarkTrunk", "BarkBranch", "Foliage")):
            materials[i].name = name
        for name in SPECIES:
            build_tree(name, medium).export(os.path.join(output, name + ("_Medium" if medium else "") + ".glb"), materials, {"Foliage": LEAF_ALPHA_CUTOFF * (0.8 if medium else 1)})
        for material in materials:
            bpy.data.materials.remove(material)


if __name__ == "__main__":
    main(*sys.argv[sys.argv.index("--") + 1:][:2])
