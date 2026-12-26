"""숲 바닥용 고사리, 바위, 쓰러진 통나무, 잔가지, 낙엽 GLB를 만든다.

사용법: blender -b --python build_forest_floor.py -- <Resource/meshai/used> <TreeSmall02.glb> <출력 폴더>
출력: ForestFern.glb, ForestFernSmall.glb, ForestBoulder.glb, FallenLog.glb, FallenTwigs.glb, LeafLitter.glb
"""
import math, os, sys
import bpy, bmesh
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from glb_common import *
from build_forest_trees import add_tube, grow_path, unit


def texture_of(material, socket):
    node = next(n for n in material.node_tree.nodes if n.type == "BSDF_PRINCIPLED").inputs[socket].links[0].from_node
    while node.type != "TEX_IMAGE":
        node = next(s for s in node.inputs if s.links and s.type == "RGBA").links[0].from_node
    return node.image


def resized(image, size):
    pixels = image_array(image)
    while pixels.shape[0] > size:
        pixels = halve(pixels)
    return pixels


def extract(path, material_name, output, scale, ratio, texture_size, transmission, cutoff, tint):
    """blend 파일의 한 재질에 속한 면만 떼어 원점에 놓고 GLB로 내보낸다."""
    bpy.ops.wm.open_mainfile(filepath=path)
    source = next(o for o in bpy.data.objects if o.type == "MESH")
    slot = next(i for i, m in enumerate(source.data.materials) if m.name.startswith(material_name))
    material = source.data.materials[slot]
    color, normal = resized(texture_of(material, "Base Color"), texture_size), resized(texture_of(material, "Normal"), texture_size)
    print("TEXTURE", output, "alpha", color[..., 3].min(), color[..., 3].mean(), "mean", color[..., :3].mean((0, 1)))
    color[..., :3] = linear_to_srgb(srgb_to_linear(color[..., :3]) * np.array(tint))
    editable = bmesh.new()
    editable.from_mesh(source.data)
    bmesh.ops.delete(editable, geom=[f for f in editable.faces if f.material_index != slot], context="FACES")
    for face in editable.faces:
        face.material_index = 0
    points = np.array([v.co for v in editable.verts])
    center = np.array((*np.median(points[points[:, 2] < np.percentile(points[:, 2], 25)], 0)[:2], points[:, 2].min()))
    for vertex in editable.verts:
        vertex.co = (vertex.co - type(vertex.co)(center)) * scale
    if cutoff is not None:
        # 엔진이 뒷면을 버리므로 잎은 뒤집은 면을 함께 넣는다.
        copy = bmesh.ops.duplicate(editable, geom=editable.verts[:] + editable.edges[:] + editable.faces[:])
        bmesh.ops.reverse_faces(editable, faces=[g for g in copy["geom"] if isinstance(g, bmesh.types.BMFace)])
    mesh = bpy.data.meshes.new(output)
    if cutoff is None:
        # 이음매에서 갈라지지 않게 겹친 정점을 합친 뒤 줄인다.
        bmesh.ops.remove_doubles(editable, verts=editable.verts[:], dist=1e-5)
    editable.to_mesh(mesh)
    editable.free()
    mesh.polygons.foreach_set("use_smooth", np.ones(len(mesh.polygons), bool))
    model = bpy.data.objects.new(output, mesh)
    bpy.context.scene.collection.objects.link(model)
    name = "Foliage" if cutoff is not None else "Surface"
    if ratio < 1:
        bpy.context.view_layer.objects.active = model
        modifier = model.modifiers.new("Decimate", "DECIMATE")
        modifier.ratio = ratio
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    material.name = "Source"
    mesh.materials.clear()
    mesh.materials.append(make_material(name, save_image(output + "_color", color, True), save_image(output + "_normal", normal, False), 0.7 if cutoff is not None else 0.9, cutoff is not None, transmission))
    target = os.path.join(OUTPUT, output + ".glb")
    export_object(model, target, {name: cutoff} if cutoff is not None else {})
    print("MODEL", output, "triangles", sum(len(p.vertices) - 2 for p in mesh.polygons), "size", [round(d, 2) for d in model.dimensions])


def tree_textures(path):
    """TreeSmall02의 가지 껍질과 낱장 잎의 텍스처, 낱장 잎의 UV 사각형을 반환한다."""
    reset_scene()
    bpy.ops.import_scene.gltf(filepath=path)
    tree = next(o for o in bpy.context.scene.objects if o.type == "MESH")
    bark = next(m for m in tree.data.materials if "branches" in m.name)
    leaf_slot = next(i for i, m in enumerate(tree.data.materials) if "leaves" in m.name)
    leaves = tree.data.materials[leaf_slot]
    result = [image_array(texture_of(m, s)).copy() for m in (bark, leaves) for s in ("Base Color", "Normal")]
    return result


# 잎 텍스처 왼쪽 두 열에 있는 낱장 잎의 UV 사각형(u0, v0, u1, v1). 텍스처 그림에서 직접 읽은 위치라 고정값이다.
LEAF_CELLS = [(0.035, 0.70, 0.185, 0.80), (0.035, 0.58, 0.195, 0.69), (0.035, 0.46, 0.185, 0.55), (0.035, 0.30, 0.20, 0.41), (0.035, 0.18, 0.21, 0.28), (0.035, 0.05, 0.19, 0.14), (0.24, 0.49, 0.42, 0.60), (0.24, 0.36, 0.42, 0.47), (0.24, 0.145, 0.42, 0.25), (0.24, 0.02, 0.44, 0.13)]


def build_litter(leaf_color, leaf_normal, output):
    """바닥에 흩어진 마른 잎 한 무더기를 만든다. 잎 색은 갈색으로 바꾼다."""
    random = np.random.default_rng(71)
    linear = srgb_to_linear(leaf_color[..., :3])
    luminance = (linear * (0.2126, 0.7152, 0.0722)).sum(-1, keepdims=True)
    height, width = luminance.shape[:2]
    tint = np.ones((height, width, 3)) * (0.13, 0.08, 0.04)
    tones = ((0.150, 0.088, 0.044), (0.100, 0.060, 0.033), (0.185, 0.125, 0.064), (0.080, 0.052, 0.032), (0.125, 0.068, 0.034))
    for i, (u0, v0, u1, v1) in enumerate(LEAF_CELLS):
        tint[int(v0 * height):int(v1 * height), int(u0 * width):int(u1 * width)] = tones[i % len(tones)]
    inside = leaf_color[..., 3] > 0.5
    shade = luminance / luminance[inside].mean()
    color = np.concatenate([linear_to_srgb(tint * np.clip(shade, 0.3, 2) ** 0.7), leaf_color[..., 3:4]], -1)
    material = make_material("Foliage", save_image("litter_color", color, True), save_image("litter_normal", leaf_normal, False), 0.8, True, 0.15)
    builder = MeshBuilder()
    for _ in range(280):
        distance, angle = 0.95 * math.sqrt(random.random()), random.uniform(0, 2 * math.pi)
        center = np.array((distance * math.cos(angle), distance * math.sin(angle), random.uniform(0.012, 0.035)))
        normal = unit(np.array((*random.normal(0, 0.24, 2), 1.0)))
        heading = random.uniform(0, 2 * math.pi)
        side = unit(np.cross((math.cos(heading), math.sin(heading), 0), normal))
        forward = np.cross(normal, side)
        u0, v0, u1, v1 = LEAF_CELLS[random.integers(len(LEAF_CELLS))]
        half_width = random.uniform(0.035, 0.055)
        half_height = half_width * (v1 - v0) / (u1 - u0)
        curl = half_width * random.uniform(0.0, 0.5)
        corners, uvs = [], []
        for u in (-1, 0, 1):
            for v in (-1, 1):
                corners.append(center + side * (u * half_width) + forward * (v * half_height) + normal * (curl * u * u))
                uvs.append((u0 + (u1 - u0) * (u + 1) / 2, v0 + (v1 - v0) * (v + 1) / 2))
        faces = np.array([(0, 2, 3), (0, 3, 1), (2, 4, 5), (2, 5, 3)])
        if np.dot(np.cross(corners[2] - corners[0], corners[3] - corners[0]), normal) < 0:
            faces = faces[:, ::-1]
        builder.add(corners, np.tile(normal, (6, 1)), uvs, faces, 0)
    builder.export(os.path.join(output, "LeafLitter.glb"), [material], {"Foliage": 0.4})


def build_wood(bark_color, bark_normal, output):
    linear = srgb_to_linear(bark_color[..., :3])
    # 젖고 썩어 가는 나무이므로 산 나무보다 어둡게 하고, 이끼 색을 얼룩으로 섞는다.
    luminance = linear.mean(-1, keepdims=True)
    blotch = np.clip((halve(halve(halve(halve(luminance)))).repeat(16, 0).repeat(16, 1) / luminance.mean() - 0.95) * 4, 0, 1)
    color = np.concatenate([linear_to_srgb(linear * 0.55 * (1 - 0.55 * blotch) + np.array((0.045, 0.062, 0.018)) * (luminance / luminance.mean()) * 0.55 * blotch), np.ones_like(luminance)], -1)
    material = make_material("Surface", save_image("log_color", color, True), save_image("log_normal", bark_normal, False), 0.93)
    random = np.random.default_rng(83)
    log = MeshBuilder()
    path = grow_path(random, (-2.6, 0, 0.13), (1, 0.05, 0), 5.2, 12, 0.035, 0)
    path[:, 2] = 0.13 + np.linspace(0, -0.03, 13)
    phase = random.uniform(0, 6, 2)
    add_tube(log, path, np.linspace(0.21, 0.13, 13), 16, 0, 0.0, lambda a, z: 1 + 0.07 * np.sin(3 * a + phase[0]) + 0.04 * np.sin(5 * a + phase[1]))
    for index, facing in ((0, -1), (12, 1)):
        # 부러진 끝은 가운데가 들어간 마개로 막는다.
        ring = log.positions[0].reshape(13, 17, 3)[index][:-1]
        center = path[index] - np.array((facing * 0.06, 0, 0))
        points = np.concatenate([ring, center[None]])
        faces = np.array([(i, (i + 1) % 16, 16) for i in range(16)])
        if np.cross(points[1] - points[0], points[16] - points[0])[0] * facing < 0:
            faces = faces[:, ::-1]
        log.add(points, np.tile((facing, 0, 0), (17, 1)), points[:, 1:] * 0.6, faces, 0)
    for _ in range(4):
        k = random.integers(3, 11)
        angle = random.uniform(-0.3, 2.4)
        add_tube(log, grow_path(random, path[k], (0.5, math.cos(angle), math.sin(angle)), random.uniform(0.35, 1.1), 4, 0.2, 0), np.linspace(0.035, 0.01, 5), 6, 0, random.random())
    log.export(os.path.join(output, "FallenLog.glb"), [material], {})
    twigs = MeshBuilder()
    for _ in range(15):
        angle = random.uniform(0, 2 * math.pi)
        length = random.uniform(0.35, 1.5)
        start = np.array((*random.uniform(-0.8, 0.8, 2), 0.02))
        stick = grow_path(random, start, (math.cos(angle), math.sin(angle), 0), length, 5, 0.16, 0)
        stick[:, 2] = 0.018 + np.abs(stick[:, 2] - 0.02) * 0.3
        radius = 0.006 + 0.009 * length
        add_tube(twigs, stick, np.linspace(radius, 0.004, 6), 5, 0, random.random())
        if length > 0.8:
            side = angle + random.choice((-0.8, 0.8))
            fork = grow_path(random, stick[2], (math.cos(side), math.sin(side), 0.1), length * 0.4, 3, 0.2, 0)
            add_tube(twigs, fork, np.linspace(radius * 0.6, 0.003, 4), 4, 0, random.random())
    twigs.export(os.path.join(output, "FallenTwigs.glb"), [material], {})


if __name__ == "__main__":
    used, tree, OUTPUT = sys.argv[sys.argv.index("--") + 1:][:3]
    # 화분 크기로 만든 고사리를 숲에서 자란 크기로 키운다.
    extract(used + "/wall_foot_growth/wall_foot_growth.blend", "fern_broad", "ForestFern", 2.1, 0.55, 1024, 0.35, 0.4, (0.80, 0.95, 0.80))
    extract(used + "/growth_pocket_c/growth_pocket_c.blend", "fern_small", "ForestFernSmall", 2.3, 0.7, 1024, 0.35, 0.4, (0.85, 0.95, 0.80))
    extract(used + "/boulder_angular_a/boulder_angular_a.blend", "boulder_angular_a", "ForestBoulder", 1.0, 0.5, 2048, 0.0, None, (0.75, 0.80, 0.68))
    bark_color, bark_normal, leaf_color, leaf_normal = tree_textures(tree)
    reset_scene()
    build_wood(bark_color, bark_normal, OUTPUT)
    build_litter(leaf_color, leaf_normal, OUTPUT)
