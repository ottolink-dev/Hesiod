/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#include <QByteArray>
#include <QTcpServer>
#include <QTcpSocket>
#include <cstdint>
#include <zlib.h>

#include "hesiod/bridges/tcp_streamer.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

namespace
{

constexpr uint32_t FLAG_HAS_TEXTURE    = 1u << 0;
constexpr uint32_t FLAG_HAS_NORMAL_MAP = 1u << 1;
constexpr uint32_t FLAG_IS_MESH        = 1u << 2;
constexpr uint32_t FLAG_HAS_COORDFRAME = 1u << 3;
constexpr uint32_t FLAG_IS_CLOUD       = 1u << 4;

struct PacketHeader
{
  uint32_t id;
  uint32_t width;
  uint32_t height;
  uint32_t hm_size;
  uint32_t flags;
};

struct CoordFramePayload
{
  float origin_x;
  float origin_y;
  float size_x;
  float size_y;
  float rotation_angle;
};

void append_coord_frame(QByteArray &packet, const hmap::CoordFrame &coord_frame)
{
  CoordFramePayload payload{};
  payload.origin_x       = coord_frame.get_origin().x;
  payload.origin_y       = coord_frame.get_origin().y;
  payload.size_x         = coord_frame.get_size().x;
  payload.size_y         = coord_frame.get_size().y;
  payload.rotation_angle = coord_frame.get_rotation_angle();

  packet.append(reinterpret_cast<const char *>(&payload), sizeof(CoordFramePayload));
}

bool compress_buffer(const void *data, size_t raw_size, QByteArray &out)
{
  uLongf max_size = compressBound(raw_size);
  out.resize(max_size);

  if (compress(reinterpret_cast<Bytef *>(out.data()),
               &max_size,
               reinterpret_cast<const Bytef *>(data),
               raw_size) != Z_OK)
    return false;

  out.resize(max_size);
  return true;
}

} // namespace

TcpStreamer::TcpStreamer(std::uint16_t      default_port,
                         const std::string &name,
                         QObject           *parent)
    : QObject(parent), current_port(default_port), name(name)
{
}

std::uint16_t TcpStreamer::get_port() const { return this->current_port; }

void TcpStreamer::start(std::uint16_t port)
{
  const std::uint16_t target_port = (port == 0) ? this->current_port : port;

  Logger::log()->trace("{}::start: port {}", this->name, target_port);

  if (this->started && target_port == this->current_port && this->server.isListening())
    return;

  if (!this->started)
  {
    connect(&this->server,
            &QTcpServer::newConnection,
            this,
            [this]()
            {
              if (this->client_socket)
                this->client_socket->deleteLater();

              this->client_socket = this->server.nextPendingConnection();

              Logger::log()->info("{}: client connected", this->name);

              connect(this->client_socket,
                      &QTcpSocket::disconnected,
                      this,
                      [this]()
                      {
                        Logger::log()->info("{}: client disconnected", this->name);
                        if (this->client_socket)
                        {
                          this->client_socket->deleteLater();
                          this->client_socket = nullptr;
                        }
                      });
            });
  }

  if (this->server.isListening())
    this->server.close();

  if (!this->server.listen(QHostAddress::Any, target_port))
  {
    Logger::log()->error("{}::start: failed to listen on port {}: {}",
                         this->name,
                         target_port,
                         this->server.errorString().toStdString());
    return;
  }

  this->started      = true;
  this->current_port = target_port;
}

void TcpStreamer::send_heightmap(const float            *data,
                                 int                     width,
                                 int                     height,
                                 int                     id,
                                 const hmap::CoordFrame &coord_frame)
{
  this->send_heightmap_and_texture(data,
                                   nullptr,
                                   width,
                                   height,
                                   id,
                                   nullptr,
                                   coord_frame);
}

void TcpStreamer::send_heightmap_and_texture(const float            *h_data,
                                             const float            *rgba_data,
                                             int                     width,
                                             int                     height,
                                             int                     id,
                                             const float            *nmap_data,
                                             const hmap::CoordFrame &coord_frame)
{
  if (!this->started)
    this->start();

  if (!this->client_socket ||
      this->client_socket->state() != QAbstractSocket::ConnectedState)
    return;

  // --- Compress heightmap

  QByteArray hm_compressed;
  if (!compress_buffer(h_data, width * height * sizeof(float), hm_compressed))
    return;

  // --- Compress texture & normal map

  const size_t tex_raw_size = width * height * 4 * sizeof(float);

  QByteArray rgba_compressed;
  bool       has_texture = (rgba_data != nullptr);
  if (has_texture && !compress_buffer(rgba_data, tex_raw_size, rgba_compressed))
    return;

  QByteArray nmap_compressed;
  bool       has_nmap = (nmap_data != nullptr);
  if (has_nmap && !compress_buffer(nmap_data, tex_raw_size, nmap_compressed))
    return;

  // --- Header

  PacketHeader header{};
  header.id      = static_cast<uint32_t>(id);
  header.width   = static_cast<uint32_t>(width);
  header.height  = static_cast<uint32_t>(height);
  header.hm_size = static_cast<uint32_t>(hm_compressed.size());
  header.flags   = (has_texture ? FLAG_HAS_TEXTURE : 0u) |
                 (has_nmap ? FLAG_HAS_NORMAL_MAP : 0u) | FLAG_HAS_COORDFRAME;

  // --- Packet

  QByteArray packet;
  packet.append(reinterpret_cast<const char *>(&header), sizeof(PacketHeader));
  packet.append(hm_compressed);

  if (has_texture)
  {
    uint32_t rgba_size = static_cast<uint32_t>(rgba_compressed.size());
    packet.append(reinterpret_cast<const char *>(&rgba_size), sizeof(uint32_t));
    packet.append(rgba_compressed);
  }

  if (has_nmap)
  {
    uint32_t nmap_size = static_cast<uint32_t>(nmap_compressed.size());
    packet.append(reinterpret_cast<const char *>(&nmap_size), sizeof(uint32_t));
    packet.append(nmap_compressed);
  }

  append_coord_frame(packet, coord_frame);

  this->client_socket->write(packet);
}

void TcpStreamer::send_mesh(const float            *vertices,
                            const float            *uvs,
                            const uint32_t         *indices,
                            uint32_t                n_vertices,
                            uint32_t                n_triangles,
                            const float            *rgba_data,
                            const float            *nmap_data,
                            int                     tex_width,
                            int                     tex_height,
                            int                     id,
                            const hmap::CoordFrame &coord_frame)
{
  if (!this->started)
    this->start();

  if (!this->client_socket ||
      this->client_socket->state() != QAbstractSocket::ConnectedState)
    return;

  // --- Compress mesh buffers

  QByteArray verts_compressed;
  QByteArray uvs_compressed;
  QByteArray tris_compressed;

  if (!compress_buffer(vertices, n_vertices * 3 * sizeof(float), verts_compressed))
    return;
  if (!compress_buffer(uvs, n_vertices * 2 * sizeof(float), uvs_compressed))
    return;
  if (!compress_buffer(indices, n_triangles * 3 * sizeof(uint32_t), tris_compressed))
    return;

  // --- Compress texture & normal map

  const size_t tex_raw_size = tex_width * tex_height * 4 * sizeof(float);

  QByteArray rgba_compressed;
  bool       has_texture = (rgba_data != nullptr);
  if (has_texture && !compress_buffer(rgba_data, tex_raw_size, rgba_compressed))
    return;

  QByteArray nmap_compressed;
  bool       has_nmap = (nmap_data != nullptr);
  if (has_nmap && !compress_buffer(nmap_data, tex_raw_size, nmap_compressed))
    return;

  // --- Header

  PacketHeader header{};
  header.id      = static_cast<uint32_t>(id);
  header.width   = static_cast<uint32_t>(tex_width);
  header.height  = static_cast<uint32_t>(tex_height);
  header.hm_size = 0;
  header.flags   = FLAG_IS_MESH | (has_texture ? FLAG_HAS_TEXTURE : 0u) |
                 (has_nmap ? FLAG_HAS_NORMAL_MAP : 0u) | FLAG_HAS_COORDFRAME;

  // --- Packet

  QByteArray packet;
  packet.append(reinterpret_cast<const char *>(&header), sizeof(PacketHeader));

  uint32_t verts_size = static_cast<uint32_t>(verts_compressed.size());
  uint32_t uvs_size   = static_cast<uint32_t>(uvs_compressed.size());
  uint32_t tris_size  = static_cast<uint32_t>(tris_compressed.size());

  packet.append(reinterpret_cast<const char *>(&n_vertices), sizeof(uint32_t));
  packet.append(reinterpret_cast<const char *>(&n_triangles), sizeof(uint32_t));
  packet.append(reinterpret_cast<const char *>(&verts_size), sizeof(uint32_t));
  packet.append(verts_compressed);
  packet.append(reinterpret_cast<const char *>(&uvs_size), sizeof(uint32_t));
  packet.append(uvs_compressed);
  packet.append(reinterpret_cast<const char *>(&tris_size), sizeof(uint32_t));
  packet.append(tris_compressed);

  if (has_texture)
  {
    uint32_t rgba_size = static_cast<uint32_t>(rgba_compressed.size());
    packet.append(reinterpret_cast<const char *>(&rgba_size), sizeof(uint32_t));
    packet.append(rgba_compressed);
  }

  if (has_nmap)
  {
    uint32_t nmap_size = static_cast<uint32_t>(nmap_compressed.size());
    packet.append(reinterpret_cast<const char *>(&nmap_size), sizeof(uint32_t));
    packet.append(nmap_compressed);
  }

  append_coord_frame(packet, coord_frame);

  this->client_socket->write(packet);
}

void TcpStreamer::send_cloud(const float            *positions,
                             const float            *values,
                             uint32_t                n_points,
                             int                     id,
                             const hmap::CoordFrame &coord_frame)
{
  if (!this->client_socket ||
      this->client_socket->state() != QAbstractSocket::ConnectedState)
    return;

  if (!positions || !values || n_points == 0)
    return;

  QByteArray pos_compressed;
  QByteArray val_compressed;

  if (!compress_buffer(positions, size_t(n_points) * 3 * sizeof(float), pos_compressed))
  {
    Logger::log()->error("send_cloud: zlib compression failed (positions)");
    return;
  }

  if (!compress_buffer(values, size_t(n_points) * sizeof(float), val_compressed))
  {
    Logger::log()->error("send_cloud: zlib compression failed (values)");
    return;
  }

  PacketHeader header{};
  header.id      = static_cast<uint32_t>(id);
  header.width   = n_points;
  header.height  = 0;
  header.hm_size = static_cast<uint32_t>(pos_compressed.size());
  header.flags   = FLAG_IS_CLOUD | FLAG_HAS_COORDFRAME;

  QByteArray packet;
  packet.append(reinterpret_cast<const char *>(&header), sizeof(PacketHeader));

  uint32_t val_size = static_cast<uint32_t>(val_compressed.size());
  packet.append(pos_compressed);
  packet.append(reinterpret_cast<const char *>(&val_size), sizeof(uint32_t));
  packet.append(val_compressed);

  append_coord_frame(packet, coord_frame);

  this->client_socket->write(packet);
}

} // namespace hesiod
