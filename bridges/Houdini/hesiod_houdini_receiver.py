"""Hesiod Houdini Bridge receiver.

Connects to Hesiod's HoudiniBridge TCP streamer (default port 9002), decodes
zlib-compressed terrain packets (heightmap, optional RGBA texture, optional
normal map, mesh, and scatter point clouds), and can be used both inside
Houdini (via ``hou``) and headlessly for protocol testing.
"""

from __future__ import annotations

from dataclasses import dataclass
import socket
import struct
import threading
import time
from typing import Callable, Dict, Optional
import zlib

# Must match Hesiod/src/bridges/tcp_streamer.cpp
FLAG_HAS_TEXTURE = 1 << 0
FLAG_HAS_NORMAL_MAP = 1 << 1
FLAG_IS_MESH = 1 << 2
FLAG_HAS_COORDFRAME = 1 << 3
FLAG_IS_CLOUD = 1 << 4

HEADER_FORMAT = "<IIIII"
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)

COORDFRAME_FORMAT = "<fffff"
COORDFRAME_SIZE = struct.calcsize(COORDFRAME_FORMAT)

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 9002


@dataclass
class CoordFrame:
    origin_x: float = 0.0
    origin_y: float = 0.0
    size_x: float = 1.0
    size_y: float = 1.0
    rotation_angle: float = 0.0


@dataclass
class HesiodPacket:
    packet_id: int
    width: int
    height: int
    flags: int
    heightmap: Optional[bytes] = None
    texture_rgba: Optional[bytes] = None
    normal_map_rgba: Optional[bytes] = None
    n_vertices: int = 0
    n_triangles: int = 0
    vertices: Optional[bytes] = None
    uvs: Optional[bytes] = None
    indices: Optional[bytes] = None
    positions: Optional[bytes] = None
    values: Optional[bytes] = None
    coord_frame: Optional[CoordFrame] = None


def _recv_exact(sock: socket.socket, n_bytes: int) -> bytes:
    """Read exactly ``n_bytes`` from ``sock`` or raise ConnectionError."""
    chunks = bytearray()
    while len(chunks) < n_bytes:
        chunk = sock.recv(n_bytes - len(chunks))
        if not chunk:
            raise ConnectionError("Connection closed by Hesiod")
        chunks.extend(chunk)
    return bytes(chunks)


def _recv_u32(sock: socket.socket) -> int:
    return struct.unpack("<I", _recv_exact(sock, 4))[0]


def _recv_zlib_block(sock: socket.socket, size: int) -> bytes:
    compressed = _recv_exact(sock, size)
    return zlib.decompress(compressed)


def recv_packet(sock: socket.socket) -> HesiodPacket:
    """Receive and decode one Hesiod TcpStreamer packet from ``sock``."""
    packet_id, width, height, hm_size, flags = struct.unpack(
        HEADER_FORMAT, _recv_exact(sock, HEADER_SIZE)
    )

    packet = HesiodPacket(
        packet_id=packet_id,
        width=width,
        height=height,
        flags=flags,
    )

    if flags & FLAG_IS_CLOUD:
        packet.positions = _recv_zlib_block(sock, hm_size)
        val_size = _recv_u32(sock)
        packet.values = _recv_zlib_block(sock, val_size)
    elif flags & FLAG_IS_MESH:
        packet.n_vertices = _recv_u32(sock)
        packet.n_triangles = _recv_u32(sock)

        verts_size = _recv_u32(sock)
        packet.vertices = _recv_zlib_block(sock, verts_size)

        uvs_size = _recv_u32(sock)
        packet.uvs = _recv_zlib_block(sock, uvs_size)

        tris_size = _recv_u32(sock)
        packet.indices = _recv_zlib_block(sock, tris_size)

        if flags & FLAG_HAS_TEXTURE:
            rgba_size = _recv_u32(sock)
            packet.texture_rgba = _recv_zlib_block(sock, rgba_size)

        if flags & FLAG_HAS_NORMAL_MAP:
            nmap_size = _recv_u32(sock)
            packet.normal_map_rgba = _recv_zlib_block(sock, nmap_size)
    else:
        packet.heightmap = _recv_zlib_block(sock, hm_size)

        if flags & FLAG_HAS_TEXTURE:
            rgba_size = _recv_u32(sock)
            packet.texture_rgba = _recv_zlib_block(sock, rgba_size)

        if flags & FLAG_HAS_NORMAL_MAP:
            nmap_size = _recv_u32(sock)
            packet.normal_map_rgba = _recv_zlib_block(sock, nmap_size)

    if flags & FLAG_HAS_COORDFRAME:
        origin_x, origin_y, size_x, size_y, rotation_angle = struct.unpack(
            COORDFRAME_FORMAT, _recv_exact(sock, COORDFRAME_SIZE)
        )
        packet.coord_frame = CoordFrame(
            origin_x=origin_x,
            origin_y=origin_y,
            size_x=size_x,
            size_y=size_y,
            rotation_angle=rotation_angle,
        )

    return packet


def fetch_once(
    host: str = DEFAULT_HOST, port: int = DEFAULT_PORT, timeout: float = 5.0
) -> HesiodPacket:
    """Connect to Hesiod, receive a single packet, and close the socket."""
    with socket.create_connection((host, port), timeout=timeout) as sock:
        sock.settimeout(timeout)
        return recv_packet(sock)


def unpack_floats(data: bytes) -> tuple[float, ...]:
    """Unpack little-endian 32-bit floats from a raw byte buffer."""
    count = len(data) // 4
    return struct.unpack(f"<{count}f", data)


def unpack_indices(data: bytes) -> tuple[int, ...]:
    """Unpack little-endian 32-bit unsigned ints from a raw byte buffer."""
    count = len(data) // 4
    return struct.unpack(f"<{count}I", data)


def apply_cloud_to_hou_geo(geo, packet: HesiodPacket) -> None:
    """Populate a Houdini SOP geometry object from a cloud packet.

    Maps Hesiod Z-up ``(x, y, z)`` positions to Houdini Y-up ``(x, z, -y)``
    and stores per-point radius in ``pscale``.
    """
    if not (packet.flags & FLAG_IS_CLOUD):
        raise ValueError("Packet is not a cloud payload")

    positions = unpack_floats(packet.positions or b"")
    values = unpack_floats(packet.values or b"")
    n_points = packet.width

    geo.clear()
    pscale_attrib = geo.addAttrib(
        __import__("hou").attribType.Point, "pscale", 1.0
    )

    for i in range(n_points):
        hx = positions[i * 3 + 0]
        hy = positions[i * 3 + 2]
        hz = -positions[i * 3 + 1]
        pt = geo.createPoint()
        pt.setPosition((hx, hy, hz))
        pt.setAttribValue(pscale_attrib, values[i])


def _apply_mesh_texture_cd(geo, points, uvs, packet: HesiodPacket) -> None:
    """Sample RGBA texture into point ``Cd`` attribute using vertex UVs."""
    if not packet.texture_rgba or not uvs:
        return

    import hou

    tex = unpack_floats(packet.texture_rgba)
    tw = packet.width
    th = packet.height
    cd_attrib = geo.addAttrib(hou.attribType.Point, "Cd", (1.0, 1.0, 1.0))

    for i, pt in enumerate(points):
        u = min(max(uvs[i * 2 + 0], 0.0), 1.0)
        v = min(max(uvs[i * 2 + 1], 0.0), 1.0)
        tx = min(int(u * (tw - 1)), tw - 1)
        ty = min(int(v * (th - 1)), th - 1)
        base = (ty * tw + tx) * 4
        pt.setAttribValue(cd_attrib, (tex[base], tex[base + 1], tex[base + 2]))


def apply_mesh_to_hou_geo(geo, packet: HesiodPacket) -> None:
    """Populate a Houdini SOP geometry object from a tessellated mesh packet.

    Maps Hesiod Z-up ``(x, y, z)`` vertices to Houdini Y-up ``(x, z, -y)``
    and attaches vertex ``uv`` attributes when present.
    """
    if not (packet.flags & FLAG_IS_MESH):
        raise ValueError("Packet is not a mesh payload")

    vertices = unpack_floats(packet.vertices or b"")
    uvs = unpack_floats(packet.uvs or b"") if packet.uvs else ()
    indices = unpack_indices(packet.indices or b"")

    geo.clear()

    uv_attrib = None
    if uvs:
        import hou

        uv_attrib = geo.addAttrib(hou.attribType.Point, "uv", (0.0, 0.0, 0.0))

    points = []
    for i in range(packet.n_vertices):
        hx = vertices[i * 3 + 0] + 0.5
        hy = vertices[i * 3 + 2]
        hz = -(vertices[i * 3 + 1] + 0.5)
        pt = geo.createPoint()
        pt.setPosition((hx, hy, hz))
        if uv_attrib is not None:
            pt.setAttribValue(uv_attrib, (uvs[i * 2 + 0], uvs[i * 2 + 1], 0.0))
        points.append(pt)

    for i in range(packet.n_triangles):
        i0 = indices[i * 3 + 0]
        i1 = indices[i * 3 + 1]
        i2 = indices[i * 3 + 2]
        poly = geo.createPolygon()
        poly.addVertex(points[i0])
        poly.addVertex(points[i1])
        poly.addVertex(points[i2])

    _apply_mesh_texture_cd(geo, points, uvs, packet)


def apply_heightmap_to_hou_geo(geo, packet: HesiodPacket) -> None:
    """Populate a Houdini SOP geometry object with a grid mesh from a heightmap.

    Maps Hesiod Z-up height values onto Houdini Y-up ``(x, y, z)`` coordinates.
    """
    if packet.flags & (FLAG_IS_CLOUD | FLAG_IS_MESH):
        raise ValueError("Packet is not a heightmap payload")

    w = packet.width
    h = packet.height
    heights = unpack_floats(packet.heightmap or b"")

    geo.clear()
    points = []
    for iy in range(h):
        vz = -(iy / max(h - 1, 1))
        for ix in range(w):
            vx = ix / max(w - 1, 1)
            vy = heights[iy * w + ix]
            pt = geo.createPoint()
            pt.setPosition((vx, vy, vz))
            points.append(pt)

    for iy in range(h - 1):
        for ix in range(w - 1):
            p0 = points[iy * w + ix]
            p1 = points[iy * w + ix + 1]
            p2 = points[(iy + 1) * w + ix + 1]
            p3 = points[(iy + 1) * w + ix]
            poly = geo.createPolygon()
            poly.addVertex(p0)
            poly.addVertex(p1)
            poly.addVertex(p2)
            poly.addVertex(p3)

    if packet.texture_rgba:
        import hou

        tex = unpack_floats(packet.texture_rgba)
        cd_attrib = geo.addAttrib(hou.attribType.Point, "Cd", (1.0, 1.0, 1.0))
        for i, pt in enumerate(points):
            base = i * 4
            pt.setAttribValue(cd_attrib, (tex[base], tex[base + 1], tex[base + 2]))


class HesiodListener:
    """Background TCP listener that caches incoming Hesiod packets.

    Mirrors the persistent connection model of the Blender Bridge add-on.
    """

    def __init__(
        self,
        host: str = DEFAULT_HOST,
        port: int = DEFAULT_PORT,
        reconnect_delay: float = 2.0,
    ) -> None:
        self.host = host
        self.port = port
        self.reconnect_delay = reconnect_delay

        self._lock = threading.Lock()
        self._stop_event = threading.Event()
        self._thread: Optional[threading.Thread] = None
        self._packets: Dict[int, HesiodPacket] = {}
        self._last_packet: Optional[HesiodPacket] = None
        self._last_by_kind: Dict[str, HesiodPacket] = {}
        self._on_packet: Optional[Callable[[HesiodPacket], None]] = None

    @property
    def is_running(self) -> bool:
        return self._thread is not None and self._thread.is_alive()

    def set_callback(self, callback: Optional[Callable[[HesiodPacket], None]]) -> None:
        """Register a callback invoked whenever a new packet arrives."""
        self._on_packet = callback

    def get_latest(
        self,
        packet_id: Optional[int] = None,
        kind: Optional[str] = None,
    ) -> Optional[HesiodPacket]:
        """Return the most recently received packet.

        ``kind`` may be ``"terrain"``, ``"forest"``, ``"rocks"``, or ``None``.
        """
        with self._lock:
            if packet_id is not None:
                return self._packets.get(packet_id)
            if kind is not None:
                return self._last_by_kind.get(kind)
            return self._last_packet

    def start(self) -> None:
        """Start the background listener thread if it is not already running."""
        if self.is_running:
            return
        self._stop_event.clear()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def stop(self) -> None:
        """Stop the background listener thread."""
        self._stop_event.set()
        if self._thread is not None:
            self._thread.join(timeout=2.0)
            self._thread = None

    def _run(self) -> None:
        while not self._stop_event.is_set():
            sock: Optional[socket.socket] = None
            try:
                sock = socket.create_connection((self.host, self.port), timeout=2.0)
                sock.settimeout(1.0)
                print(f"[Hesiod] Connected to {self.host}:{self.port}")

                while not self._stop_event.is_set():
                    try:
                        packet = recv_packet(sock)
                    except socket.timeout:
                        continue

                    with self._lock:
                        self._packets[packet.packet_id] = packet
                        self._last_packet = packet
                        if packet.flags & FLAG_IS_CLOUD:
                            kind = "rocks" if packet.packet_id >= 100000 else "forest"
                        else:
                            kind = "terrain"
                        self._last_by_kind[kind] = packet

                    if self._on_packet is not None:
                        self._on_packet(packet)
            except (ConnectionError, OSError):
                if not self._stop_event.is_set():
                    time.sleep(self.reconnect_delay)
            finally:
                if sock is not None:
                    try:
                        sock.close()
                    except OSError:
                        pass


def _classify_packet_kind(packet: HesiodPacket) -> str:
    if packet.flags & FLAG_IS_CLOUD:
        return "rocks" if packet.packet_id >= 100000 else "forest"
    return "terrain"


_LISTENER: Optional[HesiodListener] = None
_SUBSCRIBERS: Dict[str, str] = {}
_SUBSCRIBERS_LOCK = threading.Lock()


def _notify_subscribers(packet: HesiodPacket) -> None:
    kind = _classify_packet_kind(packet)
    with _SUBSCRIBERS_LOCK:
        targets = [
            node_path
            for node_path, sub_kind in _SUBSCRIBERS.items()
            if sub_kind in ("any", kind)
        ]

    if not targets:
        return

    try:
        import hdefereval
        import hou
    except Exception as exc:
        print(f"[Hesiod] Failed to import Houdini modules for recook: {exc}")
        return

    for node_path in targets:
        def _recook(path: str = node_path) -> None:
            try:
                node = hou.node(path)
                if node is not None:
                    node.cook(force=True)
            except Exception as exc:
                print(f"[Hesiod] Failed to recook {path}: {exc}")

        hdefereval.executeDeferred(_recook)


def start_listener(
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_PORT,
    node_path: Optional[str] = None,
    kind: str = "any",
) -> HesiodListener:
    """Start (or reuse) a global listener and optionally recook ``node_path``.

    When ``node_path`` is given inside Houdini, each matching incoming packet
    schedules a main-thread recook of that SOP via ``hdefereval.executeDeferred``.
    """
    global _LISTENER
    if node_path is not None:
        with _SUBSCRIBERS_LOCK:
            _SUBSCRIBERS[node_path] = kind

    if (
        _LISTENER is not None
        and _LISTENER.is_running
        and _LISTENER.host == host
        and _LISTENER.port == port
    ):
        return _LISTENER

    if _LISTENER is not None:
        _LISTENER.stop()

    listener = HesiodListener(host=host, port=port)
    listener.set_callback(_notify_subscribers)
    listener.start()
    _LISTENER = listener
    return listener


def stop_listener() -> None:
    """Stop the global listener if running."""
    global _LISTENER
    with _SUBSCRIBERS_LOCK:
        _SUBSCRIBERS.clear()
    if _LISTENER is not None:
        _LISTENER.stop()
        _LISTENER = None


def get_listener() -> Optional[HesiodListener]:
    """Return the global listener instance, if started."""
    return _LISTENER


def sync_hou_node(
    node,
    host: str = DEFAULT_HOST,
    port: int = DEFAULT_PORT,
    kind: str = "terrain",
) -> bool:
    """Auto-start/register the listener for ``node`` and apply the latest cached packet.

    ``kind`` selects which stream to display: ``"terrain"`` (default),
    ``"forest"``, ``"rocks"``, or ``"any"``.

    Returns ``True`` if geometry was updated, ``False`` if no packet has arrived yet.
    """
    listener = start_listener(host=host, port=port, node_path=node.path(), kind=kind)

    packet = listener.get_latest() if kind == "any" else listener.get_latest(kind=kind)
    if packet is None:
        return False

    geo = node.geometry()
    if packet.flags & FLAG_IS_CLOUD:
        apply_cloud_to_hou_geo(geo, packet)
    elif packet.flags & FLAG_IS_MESH:
        apply_mesh_to_hou_geo(geo, packet)
    else:
        apply_heightmap_to_hou_geo(geo, packet)
    return True
