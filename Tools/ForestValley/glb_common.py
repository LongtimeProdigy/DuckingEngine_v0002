"""숲 모델 제작 스크립트가 함께 쓰는 Blender 도우미. Blender 안에서만 불러온다."""
import json, os, struct, tempfile
import bpy
import numpy as np


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    return bpy.context.scene


def image_array(image):
    """이미지를 (높이, 너비, 4) 배열로 반환한다. 첫 행이 아래쪽이다."""
    width, height = image.size
    pixels = np.empty(width * height * 4, np.float32)
    image.pixels.foreach_get(pixels)
    return pixels.reshape(height, width, 4)


def save_image(name, pixels, is_color):
    """배열을 PNG로 저장한 뒤 다시 읽어 반환한다. 색 배열은 sRGB 값이다."""
    height, width = pixels.shape[:2]
    image = bpy.data.images.new(name, width, height, alpha=True)
    image.alpha_mode = "CHANNEL_PACKED"
    image.pixels.foreach_set(np.ascontiguousarray(np.clip(pixels, 0, 1), np.float32).ravel())
    image.filepath_raw = os.path.join(tempfile.gettempdir(), name + ".png")
    image.file_format = "PNG"
    image.save()
    result = bpy.data.images.load(image.filepath_raw, check_existing=False)
    result.name = name
    result.alpha_mode = "CHANNEL_PACKED"
    result.colorspace_settings.name = "sRGB" if is_color else "Non-Color"
    bpy.data.images.remove(image)
    return result


def srgb_to_linear(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def linear_to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def halve(pixels):
    height, width = pixels.shape[0] // 2, pixels.shape[1] // 2
    return pixels.reshape(height, 2, width, 2, -1).mean((1, 3))


def make_material(name, albedo, normal=None, roughness=0.9, use_alpha=False, transmission=0.0):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = nodes["Principled BSDF"]
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = 0
    texture = nodes.new("ShaderNodeTexImage")
    texture.image = albedo
    links.new(texture.outputs["Color"], shader.inputs["Base Color"])
    if use_alpha:
        links.new(texture.outputs["Alpha"], shader.inputs["Alpha"])
    if normal is not None:
        source = nodes.new("ShaderNodeTexImage")
        source.image = normal
        converter = nodes.new("ShaderNodeNormalMap")
        links.new(source.outputs["Color"], converter.inputs["Color"])
        links.new(converter.outputs["Normal"], shader.inputs["Normal"])
    if transmission > 0:
        material["foliageTransmission"] = transmission
    return material


class MeshBuilder:
    """재질별 정점과 삼각형을 모아 GLB로 내보낸다."""
    def __init__(self):
        self.positions, self.normals, self.uvs, self.faces, self.materials = [], [], [], [], []
        self.count = 0

    def add(self, positions, normals, uvs, faces, material):
        positions = np.asarray(positions, np.float64).reshape(-1, 3)
        faces = np.asarray(faces, np.int64).reshape(-1, 3)
        self.positions.append(positions)
        self.normals.append(np.asarray(normals, np.float64).reshape(-1, 3))
        self.uvs.append(np.asarray(uvs, np.float64).reshape(-1, 2))
        self.faces.append(faces + self.count)
        self.materials.append(np.full(len(faces), material, np.int32))
        self.count += len(positions)

    def export(self, path, materials, cutoffs):
        name = os.path.splitext(os.path.basename(path))[0]
        positions, normals, uvs = (np.concatenate(a) for a in (self.positions, self.normals, self.uvs))
        faces, indices = np.concatenate(self.faces), np.concatenate(self.materials)
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(positions.tolist(), [], faces.tolist())
        mesh.polygons.foreach_set("material_index", indices)
        mesh.polygons.foreach_set("use_smooth", np.ones(len(faces), bool))
        layer = mesh.uv_layers.new(name="UVMap")
        layer.data.foreach_set("uv", uvs[faces.ravel()].astype(np.float32).ravel())
        mesh.normals_split_custom_set_from_vertices((normals / np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)).tolist())
        for material in materials:
            mesh.materials.append(material)
        model = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(model)
        export_object(model, path, cutoffs)
        print("MODEL", name, "triangles", len(faces), "low", positions.min(0).round(2), "high", positions.max(0).round(2))


def export_object(model, path, cutoffs):
    """선택한 물체만 GLB로 내보내고, cutoffs에 있는 재질을 알파 테스트로 바꾼다."""
    for other in bpy.context.scene.objects:
        other.select_set(other == model)
    bpy.context.view_layer.objects.active = model
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", use_selection=True, export_yup=True, export_normals=True, export_extras=True)
    data = open(path, "rb").read()
    length = struct.unpack("<I", data[12:16])[0]
    document = json.loads(data[20:20 + length])
    for material in document["materials"]:
        material.pop("doubleSided", None)
        material.pop("alphaMode", None)
        if material["name"] in cutoffs:
            material["alphaMode"], material["alphaCutoff"] = "MASK", cutoffs[material["name"]]
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    rest = data[20 + length:]
    with open(path, "wb") as f:
        f.write(b"glTF" + struct.pack("<II", 2, 20 + len(text) + len(rest)) + struct.pack("<I", len(text)) + b"JSON" + text + rest)
