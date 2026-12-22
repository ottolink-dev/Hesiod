bl_info = {
    "name": "Hesiod Heightmap Streamer",
    "author": "Hesiod",
    "version": (1, 9),
    "blender": (4, 2, 0),
    "category": "Object",
}

import bpy

from .mesh import restore_terrain_state
from .network import disconnect_stream
from .scatter import update_scatter_modifiers
from .operators import (
    HESIOD_OT_arrange_selection,
    HESIOD_OT_disconnect_stream,
    HESIOD_OT_reset_transform,
    HESIOD_OT_set_scale,
    HESIOD_OT_start_stream,
)
from .ui import HESIOD_PT_panel, refresh_ui


# --- Registration

classes = (
    HESIOD_OT_start_stream,
    HESIOD_OT_disconnect_stream,
    HESIOD_OT_arrange_selection,
    HESIOD_OT_set_scale,
    HESIOD_OT_reset_transform,
    HESIOD_PT_panel,
)


def register():
    for cls in classes:
        bpy.utils.register_class(cls)

    bpy.types.Scene.hesiod_port = bpy.props.IntProperty(
        name="Port",
        description="TCP port used to connect to Hesiod's BlenderBridge node (must match the port configured in Hesiod)",
        default=9001,
        min=1024,
        max=65535,
    )
    bpy.types.Scene.hesiod_accumulate = bpy.props.BoolProperty(
        name="Accumulate Meshes",
        description=(
            "Keep previous terrain meshes in the scene (hidden, unless Auto-arrange is enabled) "
            "instead of deleting them when Hesiod sends an update"
        ),
        default=False,
    )
    bpy.types.Scene.hesiod_normalize_scale = bpy.props.BoolProperty(
        name="Normalize Scale",
        description=(
            "Scale every newly created terrain tile to 1x1 m on X/Y regardless of its aspect ratio "
            "(disable to preserve the heightmap's original aspect ratio)"
        ),
        default=True,
    )
    bpy.types.Scene.hesiod_arrange_spacing = bpy.props.FloatProperty(
        name="Arrange Spacing",
        description="Gap in meters left between tiles when arranging (both between history steps in a row and between terrain rows)",
        default=0.0,
        min=0.0,
    )
    bpy.types.Scene.hesiod_target_height = bpy.props.FloatProperty(
        name="Target Height",
        description="Desired Z-axis height in meters used by Set Scale",
        default=1.0,
        min=0.0,
    )
    bpy.types.Scene.hesiod_autoarrange = bpy.props.BoolProperty(
        name="Auto-arrange",
        description=(
            "Automatically lay out all TerrainTile objects in a grid whenever a new tile is created, "
            "keeping accumulated tiles visible"
        ),
        default=False,
    )
    bpy.types.Scene.hesiod_forest_collection = bpy.props.PointerProperty(
        name="Forest Collection",
        description="Collection of objects (trees, flora) to instance on streamed forest points",
        type=bpy.types.Collection,
        update=update_scatter_modifiers,
    )
    bpy.types.Scene.hesiod_forest_scale = bpy.props.FloatProperty(
        name="Forest Scale",
        description="Global scale multiplier for forest instances",
        default=1.0,
        min=0.0,
        update=update_scatter_modifiers,
    )
    bpy.types.Scene.hesiod_rocks_collection = bpy.props.PointerProperty(
        name="Rocks Collection",
        description="Collection of objects (rocks, boulders) to instance on streamed rock field points",
        type=bpy.types.Collection,
        update=update_scatter_modifiers,
    )
    bpy.types.Scene.hesiod_rocks_scale = bpy.props.FloatProperty(
        name="Rocks Scale",
        description="Global scale multiplier for rock instances",
        default=1.0,
        min=0.0,
        update=update_scatter_modifiers,
    )

    if not bpy.app.timers.is_registered(refresh_ui):
        bpy.app.timers.register(refresh_ui,
                                first_interval=1.0,
                                persistent=True)

    # defer until bpy.data is fully accessible
    bpy.app.timers.register(restore_terrain_state, first_interval=0.1)


def unregister():
    disconnect_stream()

    if bpy.app.timers.is_registered(refresh_ui):
        bpy.app.timers.unregister(refresh_ui)

    del bpy.types.Scene.hesiod_port
    del bpy.types.Scene.hesiod_accumulate
    del bpy.types.Scene.hesiod_normalize_scale
    del bpy.types.Scene.hesiod_arrange_spacing
    del bpy.types.Scene.hesiod_target_height
    del bpy.types.Scene.hesiod_autoarrange

    for cls in reversed(classes):
        bpy.utils.unregister_class(cls)


if __name__ == "__main__":
    register()