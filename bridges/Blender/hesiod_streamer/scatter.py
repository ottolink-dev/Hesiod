import bpy

from .constants import Z_SCALE
from .mesh import apply_coord_frame


def _ensure_scatter_geonodes_group(name="HesiodScatterInstances"):
    if name in bpy.data.node_groups:
        return bpy.data.node_groups[name]

    ng = bpy.data.node_groups.new(name=name, type="GeometryNodeTree")
    ng.interface.new_socket(
        name="Geometry", in_out="INPUT", socket_type="NodeSocketGeometry"
    )
    ng.interface.new_socket(
        name="Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry"
    )

    nodes = ng.nodes
    links = ng.links

    in_node = nodes.new("NodeGroupInput")
    in_node.location = (-400, 0)

    out_node = nodes.new("NodeGroupOutput")
    out_node.location = (400, 0)

    col_info = nodes.new("GeometryNodeCollectionInfo")
    col_info.name = "CollectionInfo"
    col_info.location = (-150, -150)
    if "Separate Children" in col_info.inputs:
        col_info.inputs["Separate Children"].default_value = True
    if "Reset Children" in col_info.inputs:
        col_info.inputs["Reset Children"].default_value = False

    attr_node = nodes.new("GeometryNodeInputNamedAttribute")
    attr_node.location = (-150, 150)
    attr_node.data_type = "FLOAT"
    attr_node.inputs["Name"].default_value = "hesiod_scale"

    mul_node = nodes.new("ShaderNodeMath")
    mul_node.name = "ScaleMultiply"
    mul_node.location = (50, 150)
    mul_node.operation = "MULTIPLY"
    mul_node.inputs[1].default_value = 1.0

    inst_node = nodes.new("GeometryNodeInstanceOnPoints")
    inst_node.location = (200, 0)
    inst_node.inputs["Pick Instance"].default_value = True

    links.new(in_node.outputs["Geometry"], inst_node.inputs["Points"])
    links.new(col_info.outputs["Instances"], inst_node.inputs["Instance"])
    links.new(attr_node.outputs["Attribute"], mul_node.inputs[0])
    links.new(mul_node.outputs["Value"], inst_node.inputs["Scale"])
    links.new(inst_node.outputs["Instances"], out_node.inputs["Geometry"])

    return ng


def _apply_scatter_modifier_settings(obj, col, scale):
    mod = obj.modifiers.get("HesiodScatter")
    if mod is None:
        return

    ng_name = f"HesiodScatterInstances_{obj.name}"
    ng = _ensure_scatter_geonodes_group(ng_name)
    if mod.node_group != ng:
        mod.node_group = ng

    mod.show_viewport = col is not None
    col_info = ng.nodes.get("CollectionInfo")
    if col_info is not None:
        col_info.inputs["Collection"].default_value = col

    mul_node = ng.nodes.get("ScaleMultiply")
    if mul_node is not None:
        mul_node.inputs[1].default_value = scale

    obj.update_tag()


def update_scatter_modifiers(scene, context=None):
    forest_col = getattr(scene, "hesiod_forest_collection", None)
    forest_scale = getattr(scene, "hesiod_forest_scale", 1.0)
    rocks_col = getattr(scene, "hesiod_rocks_collection", None)
    rocks_scale = getattr(scene, "hesiod_rocks_scale", 1.0)

    for obj in bpy.data.objects:
        if obj.name.startswith("HesiodForest_"):
            _apply_scatter_modifier_settings(obj, forest_col, forest_scale)
        elif obj.name.startswith("HesiodRocks_"):
            _apply_scatter_modifier_settings(obj, rocks_col, rocks_scale)


def update_scatter(positions, values, tid, coord_frame=None):
    is_rocks = tid >= 100000
    base_id = tid - 100000 if is_rocks else tid
    obj_name = f"HesiodRocks_{base_id}" if is_rocks else f"HesiodForest_{base_id}"
    mesh_name = f"{obj_name}_Mesh"

    if mesh_name in bpy.data.meshes:
        mesh = bpy.data.meshes[mesh_name]
        mesh.clear_geometry()
    else:
        mesh = bpy.data.meshes.new(mesh_name)

    pts = positions.copy()
    pts[:, 0] -= 0.5
    pts[:, 1] -= 0.5
    pts[:, 2] *= Z_SCALE

    mesh.from_pydata(pts.tolist(), [], [])
    mesh.update()

    if "hesiod_scale" in mesh.attributes:
        attr = mesh.attributes["hesiod_scale"]
    else:
        attr = mesh.attributes.new(name="hesiod_scale", type="FLOAT", domain="POINT")
    attr.data.foreach_set("value", values.tolist())

    if obj_name in bpy.data.objects:
        obj = bpy.data.objects[obj_name]
        obj.data = mesh
    else:
        obj = bpy.data.objects.new(obj_name, mesh)
        bpy.context.collection.objects.link(obj)

    apply_coord_frame(obj, coord_frame)

    mod_name = "HesiodScatter"
    if mod_name not in obj.modifiers:
        mod = obj.modifiers.new(name=mod_name, type="NODES")
        mod.node_group = _ensure_scatter_geonodes_group()
    else:
        mod = obj.modifiers[mod_name]

    scene = bpy.context.scene
    if is_rocks:
        col = getattr(scene, "hesiod_rocks_collection", None)
        scale = getattr(scene, "hesiod_rocks_scale", 1.0)
    else:
        col = getattr(scene, "hesiod_forest_collection", None)
        scale = getattr(scene, "hesiod_forest_scale", 1.0)

    _apply_scatter_modifier_settings(obj, col, scale)
