import bpy

from .utils import image_name, material_name, tex_node_name


# --- Material and texture management


def ensure_material(tid: int, obj, width: int, height: int):
    mat_name = material_name(tid)
    mat = bpy.data.materials.get(mat_name)

    if mat is None:
        mat = bpy.data.materials.new(name=mat_name)
        mat.use_nodes = True

        nodes = mat.node_tree.nodes
        links = mat.node_tree.links
        nodes.clear()

        output = nodes.new("ShaderNodeOutputMaterial")
        bsdf = nodes.new("ShaderNodeBsdfPrincipled")
        tex = nodes.new("ShaderNodeTexImage")
        tex.name = tex_node_name(tid)

        links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
        links.new(bsdf.outputs["BSDF"], output.inputs["Surface"])

    if obj.data.materials:
        obj.data.materials[0] = mat
    else:
        obj.data.materials.append(mat)

    img_name = image_name(tid)
    img = bpy.data.images.get(img_name)
    if img is None or img.size[0] != width or img.size[1] != height:
        if img is not None:
            bpy.data.images.remove(img)
        img = bpy.data.images.new(img_name,
                                  width=width,
                                  height=height,
                                  alpha=True)
        img.colorspace_settings.name = 'sRGB'

    img.alpha_mode = 'NONE'

    tex_node = mat.node_tree.nodes.get(tex_node_name(tid))
    if tex_node is None:
        tex_node = next(
            (n for n in mat.node_tree.nodes if n.type == 'TEX_IMAGE'),
            None,
        )
    if tex_node is None:
        tex_node = mat.node_tree.nodes.new("ShaderNodeTexImage")
        tex_node.name = tex_node_name(tid)

    tex_node.image = img

    return img


def ensure_normal_map(tid: int, obj, width: int, height: int):
    mat_name = material_name(tid)
    mat = bpy.data.materials.get(mat_name)
    if mat is None:
        ensure_material(tid, obj, width, height)
        mat = bpy.data.materials.get(mat_name)

    nodes = mat.node_tree.nodes
    links = mat.node_tree.links

    bsdf = next((n for n in nodes if n.type == 'BSDF_PRINCIPLED'), None)
    if bsdf is None:
        return None

    nmap_tex_name = f"HesiodNormalTexNode_{tid}"
    nmap_node_name = f"HesiodNormalMap_{tid}"

    tex_node = nodes.get(nmap_tex_name)
    if tex_node is None:
        tex_node = nodes.new("ShaderNodeTexImage")
        tex_node.name = nmap_tex_name

    nmap_node = nodes.get(nmap_node_name)
    if nmap_node is None:
        nmap_node = nodes.new("ShaderNodeNormalMap")
        nmap_node.name = nmap_node_name

    links.new(tex_node.outputs["Color"], nmap_node.inputs["Color"])
    links.new(nmap_node.outputs["Normal"], bsdf.inputs["Normal"])

    img_name = f"HesiodNormal_{tid}"
    img = bpy.data.images.get(img_name)
    if img is None or img.size[0] != width or img.size[1] != height:
        if img is not None:
            bpy.data.images.remove(img)
        img = bpy.data.images.new(img_name,
                                  width=width,
                                  height=height,
                                  alpha=True)
        img.colorspace_settings.name = 'Non-Color'

    img.alpha_mode = 'NONE'
    tex_node.image = img
    return img


def update_texture(img, rgba):
    flat = rgba.reshape(-1)
    img.pixels.foreach_set(flat)
    img.update()
