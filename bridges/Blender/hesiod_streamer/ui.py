import bpy

from . import state


# --- UI refresh timer


def refresh_ui() -> float:
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == 'VIEW_3D':
                area.tag_redraw()
    return 1.0


# --- UI Panel


class HESIOD_PT_panel(bpy.types.Panel):
    bl_label = "Hesiod Stream"
    bl_idname = "HESIOD_PT_panel"
    bl_space_type = 'VIEW_3D'
    bl_region_type = 'UI'
    bl_category = "Hesiod Heightmap Streamer"

    def draw(self, context):
        layout = self.layout
        scene = context.scene

        # --- Connection
        header, body = layout.panel("hesiod_connection", default_closed=False)
        header.label(text="Connection")
        if body:
            row = body.row()
            if state.connected:
                row.label(text="● Connected", icon='CHECKMARK')
            else:
                row.label(text="○ Disconnected", icon='X')

            body.prop(scene, "hesiod_port")

            row = body.row(align=True)
            row.operator("hesiod.start_stream",
                         text="Reconnect" if state.connected else "Connect")
            row.operator("hesiod.disconnect_stream")

        # --- Mesh Handling
        header, body = layout.panel("hesiod_mesh", default_closed=False)
        header.label(text="Mesh Handling")
        if body:
            body.prop(scene, "hesiod_normalize_scale")
            body.prop(scene, "hesiod_accumulate")

        # --- Layout & Transform
        header, body = layout.panel("hesiod_tools", default_closed=True)
        header.label(text="Layout & Transform")
        if body:
            body.operator("hesiod.reset_transform", icon='LOOP_BACK')

            body.separator()
            body.prop(scene, "hesiod_target_height")
            body.operator("hesiod.set_scale", icon='FULLSCREEN_ENTER')

            body.separator()
            body.prop(scene, "hesiod_autoarrange")
            body.prop(scene, "hesiod_arrange_spacing")
            body.operator("hesiod.arrange_selection", icon='ALIGN_CENTER')
