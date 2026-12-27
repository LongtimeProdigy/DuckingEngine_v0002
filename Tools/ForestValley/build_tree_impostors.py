"""원거리 나무용 저해상도 GLB를 만든다. 옆면 3방향과 윗면을 구워 교차한 판에 입힌다.

사용법: blender -b --python build_tree_impostors.py -- <출력 폴더> <나무.glb> [<나무.glb> ...]
출력: <출력 폴더>/<나무 이름>_Low.glb
"""
import math, os, sys, tempfile
import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

CELL = 512
SIDE_COUNT = 3
# 교차한 판은 실제 수관과 달리 서로를 통째로 그늘지게 해 엔진에서 어둡게 보인다.
# 170 m 교체 지점에서 원본 나무와 밝기가 이어지도록 엔진 캡처를 보고 맞춘 값이다.
LEAF_BRIGHTNESS = 2.6
BARK_BRIGHTNESS = 1.2
# Woodland 나무는 근거리 모델의 잎이 빛을 투과하므로 따로 맞춘다.
WOODLAND_LEAF_BRIGHTNESS = 2.6
WOODLAND_LEAF_TRANSMISSION = 0.45


def setup_scene(leaf_brightness):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 48
    scene.cycles.use_denoising = False
    scene.cycles.transparent_max_bounces = 32
    scene.render.film_transparent = True
    scene.render.resolution_x = scene.render.resolution_y = CELL
    scene.view_settings.view_transform = "Raw"
    scene.render.image_settings.file_format = "OPEN_EXR"
    scene.render.image_settings.color_mode = "RGBA"
    # 균일한 흰 하늘 아래에서 렌더링하면 색에 잎 사이의 가려짐만 곱해진다. 태양 방향은 굽지 않는다.
    world = bpy.data.worlds.new("White")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (1, 1, 1, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = leaf_brightness
    return scene


def remove_reversed_copies(mesh):
    """뒷면용으로 뒤집어 복제한 면을 지운다. 같은 자리에 겹친 면은 서로를 가려 잎이 검게 구워진다."""
    seen, copies = set(), []
    edit = bmesh.new()
    edit.from_mesh(mesh)
    for face in edit.faces:
        key = frozenset(tuple(round(c, 4) for c in v.co) for v in face.verts)
        if key in seen:
            copies.append(face)
        seen.add(key)
    bmesh.ops.delete(edit, geom=copies, context="FACES")
    edit.to_mesh(mesh)
    edit.free()
    return len(copies)


def render(scene, camera, location, target, up, size):
    direction = (target - location).normalized()
    right = direction.cross(up).normalized()
    true_up = right.cross(direction)
    camera.matrix_world = Matrix.Translation(location) @ Matrix((right, true_up, -direction)).transposed().to_4x4()
    camera.data.ortho_scale = size
    path = os.path.join(tempfile.gettempdir(), "dk_impostor.exr")
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    image = bpy.data.images.load(path, check_existing=False)
    image.colorspace_settings.name = "Non-Color"
    pixels = np.array(image.pixels[:], np.float32).reshape(CELL, CELL, 4)
    bpy.data.images.remove(image)
    return pixels


def fill_transparent(cell):
    """투명한 곳까지 나무 색을 번지게 해, 밉맵에서 검은 테두리가 생기지 않게 한다."""
    alpha = cell[..., 3:4]
    color = cell[..., :3].copy()    # Cycles 출력은 알파가 이미 곱해져 있다.
    weight = alpha.copy()
    levels = [(color, weight)]
    while levels[-1][0].shape[0] > 1:
        c, w = levels[-1]
        n = c.shape[0] // 2
        levels.append((c.reshape(n, 2, n, 2, 3).mean((1, 3)), w.reshape(n, 2, n, 2, 1).mean((1, 3))))
    result = levels[-1][0] / np.maximum(levels[-1][1], 1e-6)
    for c, w in reversed(levels[:-1]):
        result = result.repeat(2, 0).repeat(2, 1)
        k = np.clip(w * 4, 0, 1)
        result = result * (1 - k) + c / np.maximum(w, 1e-6) * k
    return np.concatenate([result, alpha], -1)


def build(path, output):
    is_woodland = os.path.basename(path).startswith("Woodland")
    leaf_brightness = WOODLAND_LEAF_BRIGHTNESS if is_woodland else LEAF_BRIGHTNESS
    scene = setup_scene(leaf_brightness)
    bpy.ops.import_scene.gltf(filepath=path)
    for material in bpy.data.materials:
        # 흰 하늘의 반사광이 색에 섞이면 잎이 회색으로 바랜다.
        if material.use_nodes and "Principled BSDF" in material.node_tree.nodes:
            material.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = 0
            if material.name.startswith("Bark"):
                links = material.node_tree.links
                base_color = material.node_tree.nodes["Principled BSDF"].inputs["Base Color"]
                darken = material.node_tree.nodes.new("ShaderNodeHueSaturation")
                darken.inputs["Value"].default_value = BARK_BRIGHTNESS / leaf_brightness
                source = base_color.links[0].from_socket
                links.new(source, darken.inputs["Color"])
                links.new(darken.outputs["Color"], base_color)
    meshes = [o for o in scene.objects if o.type == "MESH"]
    print("REVERSED", sum(remove_reversed_copies(o.data) for o in meshes))
    points = [o.matrix_world @ v.co for o in meshes for v in o.data.vertices]
    low = Vector([min(p[i] for p in points) for i in range(3)])
    high = Vector([max(p[i] for p in points) for i in range(3)])
    radius = max(math.hypot(p.x, p.y) for p in points)
    bottom, top = max(low.z, -0.3), high.z
    size = max(2 * radius, top - bottom) * 1.02
    middle = Vector((0, 0, (bottom + top) / 2))
    camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
    camera.data.type = "ORTHO"
    camera.data.clip_end = 1000
    scene.collection.objects.link(camera)
    scene.camera = camera

    cells, vertices, faces, uvs, normals = [], [], [], [], []
    crown = Vector((0, 0, bottom + (top - bottom) * 0.55))

    def add_quad(corners, cell_index):
        u0, v0 = (cell_index % 2) * 0.5, (cell_index // 2) * 0.5
        pad = 0.5 / CELL
        cell_uvs = [(u0 + pad, v0 + pad), (u0 + 0.5 - pad, v0 + pad), (u0 + 0.5 - pad, v0 + 0.5 - pad), (u0 + pad, v0 + 0.5 - pad)]
        first = len(vertices)
        for corner, uv in zip(corners, cell_uvs):
            vertices.append(corner)
            uvs.append(uv)
            # 판이 평평해 보이지 않게 수관 중심에서 퍼지는 법선에 위쪽 성분을 더한다.
            normals.append(((corner - crown).normalized() + Vector((0, 0, 0.9))).normalized())
        faces.append((first, first + 1, first + 2, first + 3))

    for i in range(SIDE_COUNT):
        angle = math.pi * i / SIDE_COUNT
        view = Vector((math.cos(angle), math.sin(angle), 0))
        cells.append(fill_transparent(render(scene, camera, middle + view * 100, middle, Vector((0, 0, 1)), size)))
        right = (-view).cross(Vector((0, 0, 1))).normalized() * (size / 2)
        up = Vector((0, 0, size / 2))
        quad = [middle - right - up, middle + right - up, middle + right + up, middle - right + up]
        add_quad(quad, i)
        # 엔진이 뒷면을 버리므로 반대쪽 면도 넣는다. UV 짝은 유지한다.
        # 정점을 공유하면 같은 면으로 취급되어 사라지므로 따로 복사한다.
        first = len(vertices)
        for source in range(first - 1, first - 5, -1):
            vertices.append(vertices[source].copy())
            uvs.append(uvs[source])
            normals.append(normals[source])
        faces.append((first, first + 1, first + 2, first + 3))
    cells.append(fill_transparent(render(scene, camera, Vector((0, 0, top + 100)), Vector((0, 0, 0)), Vector((0, 1, 0)), size)))
    half = size / 2
    plate = bottom + (top - bottom) * 0.62
    add_quad([Vector((-half, -half, plate)), Vector((half, -half, plate)), Vector((half, half, plate)), Vector((-half, half, plate))], SIDE_COUNT)

    atlas = np.concatenate([np.concatenate(cells[0:2], 1), np.concatenate(cells[2:4], 1)], 0)
    linear = np.clip(atlas[..., :3], 0, 1)
    atlas[..., :3] = np.where(linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055)
    name = os.path.splitext(os.path.basename(path))[0] + "_Low"
    for o in list(scene.objects):
        bpy.data.objects.remove(o)
    image = bpy.data.images.new(name, CELL * 2, CELL * 2, alpha=True)
    image.alpha_mode = "CHANNEL_PACKED"
    image.pixels = atlas.ravel().tolist()
    image.filepath_raw = os.path.join(tempfile.gettempdir(), name + ".png")
    image.file_format = "PNG"
    image.save()

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    layer = mesh.uv_layers.new(name="UVMap")
    for loop in mesh.loops:
        layer.data[loop.index].uv = uvs[loop.vertex_index]
    mesh.normals_split_custom_set_from_vertices(normals)
    material = bpy.data.materials.new("Foliage")
    material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Roughness"].default_value = 0.85
    shader.inputs["Metallic"].default_value = 0
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = image
    links.new(texture.outputs["Color"], shader.inputs["Base Color"])
    links.new(texture.outputs["Alpha"], shader.inputs["Alpha"])
    mesh.materials.append(material)
    tree = bpy.data.objects.new(name, mesh)
    scene.collection.objects.link(tree)
    target = os.path.join(output, name + ".glb")
    bpy.ops.export_scene.gltf(filepath=target, export_format="GLB", export_yup=True, export_normals=True)
    set_alpha_mask(target, WOODLAND_LEAF_TRANSMISSION if is_woodland else 0.0)
    print("IMPOSTOR", target, "size %.2f" % size, "faces", len(faces))


def set_alpha_mask(path, transmission):
    """내보낸 재질을 알파 테스트로 바꾼다. 밉맵에서 잎이 얇아지지 않도록 기준을 원본보다 낮춘다."""
    import json, struct
    data = open(path, "rb").read()
    length = struct.unpack("<I", data[12:16])[0]
    document = json.loads(data[20:20 + length])
    for material in document["materials"]:
        material["alphaMode"], material["alphaCutoff"] = "MASK", 0.3
        material.pop("doubleSided", None)
        if transmission > 0:
            material["extras"] = {"foliageTransmission": transmission}
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    rest = data[20 + length:]
    with open(path, "wb") as f:
        f.write(b"glTF" + struct.pack("<II", 2, 20 + len(text) + len(rest)) + struct.pack("<I", len(text)) + b"JSON" + text + rest)


arguments = sys.argv[sys.argv.index("--") + 1:]
for source in arguments[1:]:
    build(source, arguments[0])
