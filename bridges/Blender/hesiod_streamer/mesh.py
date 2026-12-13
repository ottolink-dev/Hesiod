import math
import time
import numpy as np
import bpy
from mathutils import Vector

from .constants import AUTOARRANGE_DEBOUNCE, Z_SCALE
from .materials import ensure_material, ensure_normal_map, update_texture
from . import state
from .utils import (
    TILE_NAME_PATTERN,
    get_accumulate,
    get_autoarrange,
    get_normalize_scale,
    lowest_free_number,
    plane_name,
)


# --- Mesh scaling and auto-arrange


def normalize_domain_scale(obj):
    # unhide temporarily to evaluate dimensions cleanly
    was_hidden = obj.hide_viewport
    obj.hide_viewport = False

    bbox = [Vector(corner) for corner in obj.bound_box]
    orig_dim_x = max(pt.x for pt in bbox) - min(pt.x for pt in bbox)
    orig_dim_y = max(pt.y for pt in bbox) - min(pt.y for pt in bbox)

    if orig_dim_x > 0:
        obj.scale.x *= (1.0 / orig_dim_x)
    if orig_dim_y > 0:
        obj.scale.y *= (1.0 / orig_dim_y)

    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.hide_viewport = was_hidden


def _run_autoarrange():
    state.autoarrange_pending = False

    tiles = [o for o in bpy.data.objects if "TerrainTile" in o.name]
    if not tiles:
        return None

    for o in bpy.context.selected_objects:
        o.select_set(False)
    for o in tiles:
        o.select_set(True)
    bpy.context.view_layer.objects.active = tiles[0]

    bpy.ops.hesiod.arrange_selection()
    return None


def schedule_autoarrange():
    if state.autoarrange_pending:
        return
    state.autoarrange_pending = True
    bpy.app.timers.register(_run_autoarrange,
                            first_interval=AUTOARRANGE_DEBOUNCE)


# --- Grid and mesh management


def create_grid(tid: int, width: int, height: int):
    prefix = plane_name(tid)
    accumulate = get_accumulate()

    prev_state = state.terrain_state.get(tid)
    prev_name = prev_state.get("live_name") if prev_state else None
    prev_obj = bpy.data.objects.get(prev_name) if prev_name else None

    freed_numbers = set()
    if prev_obj is not None and not accumulate:
        prev_match = TILE_NAME_PATTERN.match(prev_obj.name.split(".")[0])
        if prev_match:
            freed_numbers.add(int(prev_match.group(2)))
        state.terrain_state.setdefault(tid, {})["last_replaced_at"] = time.time()
        prev_mesh = prev_obj.data
        bpy.data.objects.remove(prev_obj, do_unlink=True)
        if prev_mesh and prev_mesh.users == 0:
            bpy.data.meshes.remove(prev_mesh)
    elif prev_obj is not None and accumulate:
        if not get_autoarrange():
            prev_obj.hide_set(True)

    order = lowest_free_number(tid, exclude=freed_numbers)
    name = f"{prefix}_{order}"

    aspect = width / height
    scale_x = 1.0 if get_normalize_scale() else aspect

    xs = np.linspace(-0.5 * scale_x, 0.5 * scale_x, width, dtype=np.float32)
    ys = np.linspace(-0.5, 0.5, height, dtype=np.float32)
    xv, yv = np.meshgrid(xs, ys)
    zv = np.zeros_like(xv)

    coords = np.stack((xv, yv, zv), axis=-1).reshape(-1, 3)

    # build quad indices (row-major, y outer, x inner)
    iy, ix = np.mgrid[0:height - 1, 0:width - 1]
    v0 = (iy * width + ix).ravel()
    v1 = v0 + 1
    v2 = v0 + width + 1
    v3 = v0 + width
    faces = np.stack((v0, v1, v2, v3), axis=-1).tolist()

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(coords.tolist(), [], faces)

    # create UV map
    uv_layer = mesh.uv_layers.new(name="UVMap")
    u = np.linspace(0.0, 1.0, width, dtype=np.float32)
    v = np.linspace(0.0, 1.0, height, dtype=np.float32)
    uv_x, uv_y = np.meshgrid(u, v)
    uv_coords = np.stack((uv_x, uv_y), axis=-1).reshape(-1, 2)
    loop_verts = np.empty(len(mesh.loops), dtype=np.int32)
    mesh.loops.foreach_get("vertex_index", loop_verts)
    uv_layer.data.foreach_set("uv", uv_coords[loop_verts].ravel())
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj["hesiod_width"] = width
    obj["hesiod_height"] = height
    obj["hesiod_tid"] = tid

    vertex_buffer = coords.ravel()

    st = state.terrain_state.setdefault(tid, {})
    st.update({
        "vertex_buffer": vertex_buffer,
        "mesh_width": width,
        "mesh_height": height,
        "live_name": obj.name,
    })

    print(f"[Hesiod] Created grid for terrain {tid}: "
          f"{width}x{height} ({len(mesh.vertices)} vertices)")

    apply_coord_frame(obj, coord_frame, width, height)

    if get_autoarrange():
        schedule_autoarrange()

    return obj


def apply_coord_frame(obj, coord_frame, width: int = 0, height: int = 0):
    if coord_frame is None or get_autoarrange():
        return

    origin_x, origin_y, size_x, size_y, rotation_angle = coord_frame
    angle_rad = math.radians(rotation_angle)
    cos_a = math.cos(angle_rad)
    sin_a = math.sin(angle_rad)

    # CoordFrame origin is the bottom-left corner, while Blender mesh local (0, 0) is the center
    cx = origin_x + 0.5 * size_x * cos_a - 0.5 * size_y * sin_a
    cy = origin_y + 0.5 * size_x * sin_a + 0.5 * size_y * cos_a

    grid_scale_x = 1.0
    if width > 0 and height > 0 and not get_normalize_scale():
        grid_scale_x = width / height

    obj.location = (cx, cy, 0.0)
    obj.scale = (size_x / grid_scale_x, size_y, 1.0)
    obj.rotation_euler = (0.0, 0.0, angle_rad)


def update_mesh(tid: int, heightmap, rgba=None, nmap=None, coord_frame=None):
    height, width = heightmap.shape

    st = state.terrain_state.get(tid)
    live_name = st.get("live_name") if st else None
    obj = bpy.data.objects.get(live_name) if live_name else None

    needs_new_grid = (obj is None or st is None
                      or st["mesh_width"] != width
                      or st["mesh_height"] != height
                      or get_accumulate())

    if needs_new_grid:
        obj = create_grid(tid, width, height)
        st = state.terrain_state[tid]

    mesh = obj.data
    heights = heightmap.flatten().astype(np.float32) * Z_SCALE

    expected_vertices = len(mesh.vertices)
    if len(heights) != expected_vertices:
        print(f"[Hesiod] Terrain {tid} vertex mismatch: "
              f"{len(heights)} vs {expected_vertices}")
        return None

    st["vertex_buffer"][2::3] = heights
    mesh.vertices.foreach_set("co", st["vertex_buffer"])
    mesh.update()

    if rgba is not None:
        img = ensure_material(tid, obj, width, height)
        update_texture(img, rgba)

    if nmap is not None:
        n_img = ensure_normal_map(tid, obj, width, height)
        if n_img is not None:
            update_texture(n_img, nmap)

    apply_coord_frame(obj, coord_frame, width, height)

    return None


def update_tessellated_mesh(tid: int,
                            vertices,
                            uvs,
                            indices,
                            rgba=None,
                            nmap=None,
                            tex_width: int = 0,
                            tex_height: int = 0,
                            coord_frame=None):
    prefix = plane_name(tid)
    accumulate = get_accumulate()

    prev_state = state.terrain_state.get(tid)
    prev_name = prev_state.get("live_name") if prev_state else None
    prev_obj = bpy.data.objects.get(prev_name) if prev_name else None

    freed_numbers = set()
    if prev_obj is not None and not accumulate:
        prev_match = TILE_NAME_PATTERN.match(prev_obj.name.split(".")[0])
        if prev_match:
            freed_numbers.add(int(prev_match.group(2)))
        prev_mesh = prev_obj.data
        bpy.data.objects.remove(prev_obj, do_unlink=True)
        if prev_mesh and prev_mesh.users == 0:
            bpy.data.meshes.remove(prev_mesh)
    elif prev_obj is not None and accumulate:
        if not get_autoarrange():
            prev_obj.hide_set(True)

    order = lowest_free_number(tid, exclude=freed_numbers)
    name = f"{prefix}_{order}"

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices.tolist(), [], indices.tolist())

    uv_layer = mesh.uv_layers.new(name="UVMap")
    loop_verts = np.empty(len(mesh.loops), dtype=np.int32)
    mesh.loops.foreach_get("vertex_index", loop_verts)
    uv_layer.data.foreach_set("uv", uvs[loop_verts].ravel())
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj["hesiod_tid"] = tid

    st = state.terrain_state.setdefault(tid, {})
    st.update({
        "mesh_width": 0,
        "mesh_height": 0,
        "live_name": obj.name,
    })

    if rgba is not None and tex_width > 0 and tex_height > 0:
        img = ensure_material(tid, obj, tex_width, tex_height)
        update_texture(img, rgba)

    if nmap is not None and tex_width > 0 and tex_height > 0:
        n_img = ensure_normal_map(tid, obj, tex_width, tex_height)
        if n_img is not None:
            update_texture(n_img, nmap)

    apply_coord_frame(obj, coord_frame, width, height)

    if get_autoarrange():
        schedule_autoarrange()

    return None


# --- Session restore


def restore_terrain_state():
    # rebuild terrain_state from objects already in the scene
    by_tid: dict[int, list] = {}
    for obj in bpy.data.objects:
        m = TILE_NAME_PATTERN.match(obj.name.split(".")[0])
        if m is None:
            continue
        by_tid.setdefault(int(m.group(1)), []).append(obj)

    for tid, objs in by_tid.items():
        visible = [o for o in objs if not o.hide_get()]
        obj = visible[0] if visible else None
        if obj is None:
            continue

        width = obj.get("hesiod_width")
        height = obj.get("hesiod_height")

        if width is None or height is None:
            print(
                f"[Hesiod] Terrain {tid} missing custom properties, skipping")
            continue

        mesh = obj.data
        vertex_buffer = np.empty(len(mesh.vertices) * 3, dtype=np.float32)
        mesh.vertices.foreach_get("co", vertex_buffer)

        state.terrain_state[tid] = {
            "vertex_buffer": vertex_buffer,
            "mesh_width": int(width),
            "mesh_height": int(height),
            "live_name": obj.name,
        }

        print(f"[Hesiod] Restored terrain {tid}: {width}x{height}")

    return None

