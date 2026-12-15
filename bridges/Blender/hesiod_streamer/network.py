import socket
import struct
import threading
import zlib
import numpy as np
import bpy

from .constants import HOST
from .mesh import update_mesh, update_tessellated_mesh
from .scatter import update_scatter
from . import state

FLAG_HAS_TEXTURE = 1 << 0
FLAG_HAS_NORMAL_MAP = 1 << 1
FLAG_IS_MESH = 1 << 2
FLAG_HAS_COORDFRAME = 1 << 3
FLAG_IS_CLOUD = 1 << 4


# --- Network streaming


def recv_all(sock, size):
    data = b""
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            return None
        data += chunk
    return data


def stream_loop(port):
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    state.sock = sock

    try:
        sock.connect((HOST, port))
        state.connected = True
        print(f"[Hesiod] Connected on port {port}")

        while True:
            # --- Header

            header = recv_all(sock, 20)
            if not header:
                break

            tid, width, height, hm_size, flags = struct.unpack("<5I", header)

            has_texture = bool(flags & FLAG_HAS_TEXTURE)
            has_nmap = bool(flags & FLAG_HAS_NORMAL_MAP)
            is_mesh = bool(flags & FLAG_IS_MESH)
            has_coordframe = bool(flags & FLAG_HAS_COORDFRAME)
            is_cloud = bool(flags & FLAG_IS_CLOUD)

            if is_cloud:
                n_points = width
                comp_pos = recv_all(sock, hm_size)
                if comp_pos is None:
                    break

                val_size_bytes = recv_all(sock, 4)
                if val_size_bytes is None:
                    break
                val_size = struct.unpack("<I", val_size_bytes)[0]
                comp_val = recv_all(sock, val_size)
                if comp_val is None:
                    break

                coord_frame = None
                if has_coordframe:
                    cf_bytes = recv_all(sock, 20)
                    if cf_bytes is None:
                        break
                    coord_frame = struct.unpack("<5f", cf_bytes)

                positions = np.frombuffer(
                    zlib.decompress(comp_pos), dtype=np.float32
                ).reshape((n_points, 3))
                values = np.frombuffer(
                    zlib.decompress(comp_val), dtype=np.float32
                )

                bpy.app.timers.register(
                    lambda p=positions, v=values, t=tid, cf=coord_frame: update_scatter(
                        p, v, t, cf
                    ),
                    first_interval=0.0,
                )
                continue

            if is_mesh:
                meta_bytes = recv_all(sock, 12)
                if meta_bytes is None:
                    break
                n_vertices, n_triangles, verts_size = struct.unpack("<3I", meta_bytes)

                comp_verts = recv_all(sock, verts_size)
                if comp_verts is None:
                    break

                uvs_size_bytes = recv_all(sock, 4)
                if uvs_size_bytes is None:
                    break
                uvs_size = struct.unpack("<I", uvs_size_bytes)[0]
                comp_uvs = recv_all(sock, uvs_size)
                if comp_uvs is None:
                    break

                tris_size_bytes = recv_all(sock, 4)
                if tris_size_bytes is None:
                    break
                tris_size = struct.unpack("<I", tris_size_bytes)[0]
                comp_tris = recv_all(sock, tris_size)
                if comp_tris is None:
                    break

                vertices = np.frombuffer(zlib.decompress(comp_verts), dtype=np.float32).reshape((n_vertices, 3))
                uvs = np.frombuffer(zlib.decompress(comp_uvs), dtype=np.float32).reshape((n_vertices, 2))
                indices = np.frombuffer(zlib.decompress(comp_tris), dtype=np.uint32).reshape((n_triangles, 3))

                print(f"[Hesiod] Received mesh id={tid} ({n_vertices} verts, {n_triangles} tris)")
            else:
                print(f"[Hesiod] Received terrain id={tid} ({width}x{height})")

                compressed_hm = recv_all(sock, hm_size)
                if compressed_hm is None:
                    break

                raw_hm = zlib.decompress(compressed_hm)
                heightmap = np.frombuffer(raw_hm, dtype=np.float32).reshape(
                    (height, width))

            rgba = None
            nmap = None

            # --- Texture

            if has_texture:
                tex_size_bytes = recv_all(sock, 4)
                if tex_size_bytes is None:
                    break

                tex_size = struct.unpack("<I", tex_size_bytes)[0]

                compressed_rgba = recv_all(sock, tex_size)
                if compressed_rgba is None:
                    break

                raw_rgba = zlib.decompress(compressed_rgba)
                rgba = np.frombuffer(raw_rgba, dtype=np.float32).reshape(
                    (height, width, 4))

            # --- Normal map

            if has_nmap:
                nmap_size_bytes = recv_all(sock, 4)
                if nmap_size_bytes is None:
                    break

                nmap_size = struct.unpack("<I", nmap_size_bytes)[0]

                compressed_nmap = recv_all(sock, nmap_size)
                if compressed_nmap is None:
                    break

                raw_nmap = zlib.decompress(compressed_nmap)
                nmap = np.frombuffer(raw_nmap, dtype=np.float32).reshape(
                    (height, width, 4))

            # --- CoordFrame

            coord_frame = None
            if has_coordframe:
                cf_bytes = recv_all(sock, 20)
                if cf_bytes is None:
                    break
                coord_frame = struct.unpack("<5f", cf_bytes)

            if is_mesh:
                bpy.app.timers.register(
                    lambda v=vertices, u=uvs, idx=indices, c=rgba, n=nmap, t=tid, w=width, h=height, cf=coord_frame:
                        update_tessellated_mesh(t, v, u, idx, c, n, w, h, cf))
            else:
                bpy.app.timers.register(
                    lambda hm=heightmap, c=rgba, n=nmap, t=tid, cf=coord_frame:
                        update_mesh(t, hm, c, n, cf))

    except Exception as e:
        print("[Hesiod] Socket error:", e)

    finally:
        state.connected = False
        try:
            sock.close()
        except OSError:
            pass
        if state.sock is sock:
            state.sock = None
        print("[Hesiod] Disconnected")


def start_stream(port):
    if state.thread and state.thread.is_alive():
        disconnect_stream()
        state.thread.join(timeout=1.0)

    state.thread = threading.Thread(target=stream_loop, args=(port, ), daemon=True)
    state.thread.start()
    print(f"[Hesiod] Stream started on port {port}")


def disconnect_stream():
    if state.sock is not None:
        try:
            state.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            state.sock.close()
        except OSError:
            pass
        state.sock = None
        print("[Hesiod] Disconnect requested")
    else:
        print("[Hesiod] Not connected")
