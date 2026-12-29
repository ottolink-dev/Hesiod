# Houdini Bridge

![img](images/hesiod_icon_64.png) ![img](images/houdini_logo_64.png)

The Houdini Bridge allows Hesiod to stream terrain data directly into Houdini over TCP (default port **9002**), reusing the same binary packet protocol as the Blender Bridge.

## What Gets Transferred

- **Heightmap** (`elevation`) — streamed as a quad grid mesh (or an adaptive tessellated triangle mesh when **Enable Tessellation** is checked in Hesiod). Both use the same `0.12` visualization height ratio and preserve Hesiod's elevation range.
- **Texture** (`texture`, optional) — applied to Houdini's point color attribute (`Cd`), so it shows up directly in the viewport with no extra material setup.
- **Scatter point clouds** (`forest` / `rock_field`, optional) — transferred as point geometry with the same `0.12` elevation scaling and a per-point `pscale` attribute for direct use with **Copy to Points**.
- **Coordinate frame** — all exports use a unit square with bottom-left corner at `(0, 0)` mapped from Hesiod Z-up to Houdini Y-up (`x ∈ [0, 1]`, `z ∈ [-1, 0]`).

## Files in This Folder

| File | Purpose |
| --- | --- |
| `hesiod.json` | Houdini package file that registers this folder on `PYTHONPATH`. |
| `hesiod_houdini_receiver.py` | Stdlib-only Python receiver (`socket`, `struct`, `zlib`) with a persistent background listener. |
| `CMakeLists.txt` | Optional `houdini_bridge_zip` packaging target. |

---

## Step 1 — One-Time Setup in Houdini

Register `bridges/Houdini` with Houdini so you never have to hardcode `sys.path`:

1. Locate your Houdini user preferences folder:
   - **Linux**: `~/houdini<version>/packages/` (e.g. `~/houdini20.5/packages/`)
   - **Windows**: `Documents\houdini<version>\packages\`
   - **macOS**: `~/Library/Preferences/houdini/<version>/packages/`
   *(Create the `packages` folder if it doesn't exist yet.)*
2. Copy `hesiod.json` from this folder into that `packages/` folder.
3. Open your copied `hesiod.json` and replace `/path/to/Hesiod/bridges/Houdini` with the actual absolute path to this directory on your machine:
   ```json
   {
     "env": [
       {
         "HESIOD_BRIDGE": "/absolute/path/to/Hesiod/bridges/Houdini"
       },
       {
         "PYTHONPATH": {
           "value": "$HESIOD_BRIDGE",
           "method": "append"
         }
       }
     ]
   }
   ```
4. **Restart Houdini** so it loads the new package.

---

## Step 2 — Set Up Hesiod

1. Open Hesiod and add a **HoudiniBridge** node to your graph.
2. Connect at least `elevation`. Optionally connect:
   - `texture` (RGBA surface texture)
   - `forest` (tree/flora scatter points)
   - `rock_field` (rock scatter points)
3. Leave **Communication Port** at its default `9002` (kept separate from Blender Bridge's `9001` so both can run at the same time).
4. Optional settings on **HoudiniBridge**:
   - **Enable Tessellation**: switch between a regular heightmap grid and an adaptive triangle mesh.
   - **Max Error**: controls tessellation fidelity when tessellation is enabled.
   - **Enable Normal Map**: includes normal map data in the stream.

---

## Step 3 — Set Up Houdini

1. In `/obj`, create a **Geometry (`geo`)** node (e.g. `geo1`) and double-click to enter it.
2. Inside the `geo` node, press **Tab** and create a **Python** SOP.
   > **Note:** Make sure to choose **Python** (SOP context), *not* **Python Script** (which is a TOP/PDG node).
3. In the **Python Code** parameter of the `Python` SOP, paste:
   ```python
   import hesiod_houdini_receiver as hhr
   hhr.sync_hou_node(hou.pwd())
   ```
4. The first time the node cooks, it automatically starts a background listener connected to `127.0.0.1:9002` and binds it to that `Python` SOP.
5. In Hesiod, trigger a graph update (e.g. tweak any upstream parameter or toggle a setting on **HoudiniBridge**). The terrain will appear in Houdini automatically, and every subsequent update in Hesiod will recook the node without overwriting your downstream Houdini nodes or transforms.

---

## Managing the Listener

- **Stop the listener** (run in Houdini's Python Shell):
  ```python
  import hesiod_houdini_receiver as hhr
  hhr.stop_listener()
  ```
- **Use a custom host or port**:
  ```python
  import hesiod_houdini_receiver as hhr
  hhr.sync_hou_node(hou.pwd(), host="127.0.0.1", port=9003)
  ```
- **Using scatter point clouds (`forest` / `rock_field`)**:
  Create a separate **Python** SOP for each stream and pass `kind`:

  **Rock field:**
  ```python
  import hesiod_houdini_receiver as hhr
  hhr.sync_hou_node(hou.pwd(), kind="rocks")
  ```

  **Forest:**
  ```python
  import hesiod_houdini_receiver as hhr
  hhr.sync_hou_node(hou.pwd(), kind="forest")
  ```

  Each point lies in the same `[0, 1]` unit square with matching `0.12` elevation scaling and stores its radius in `pscale`, so you can wire the output straight into the second input of a **Copy to Points** SOP.

---

## Troubleshooting

- **`ModuleNotFoundError: No module named 'hesiod_houdini_receiver'`**
  Check that `hesiod.json` is inside `~/houdini<version>/packages/`, that `HESIOD_BRIDGE` points to the exact `bridges/Houdini` directory, and that you restarted Houdini.
- **`AttributeError` after updating `hesiod_houdini_receiver.py`**
  Houdini caches imported Python modules. Either restart Houdini or reload it once in the Python Shell:
  ```python
  import importlib, hesiod_houdini_receiver as hhr
  importlib.reload(hhr)
  ```
- **Nothing appears after pasting the snippet**
  The listener waits for Hesiod to push a packet. Make sure Hesiod is running with a **HoudiniBridge** node connected to `elevation`, then trigger a recompute in Hesiod.
- **Connection refused / port conflict**
  Confirm the port in **HoudiniBridge** matches the port passed to `sync_hou_node()` (default `9002`).
