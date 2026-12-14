/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General Public
   License. The full license is in the file LICENSE, distributed with this software. */
#pragma once
#include <cstdint>

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>

#include "highmap/coord_frame.hpp"

namespace hesiod
{

class BlenderStreamer : public QObject
{
  Q_OBJECT

public:
  void start(std::uint16_t port = 9001);

  std::uint16_t get_port() const;

  void send_heightmap(const float            *data,
                      int                     width,
                      int                     height,
                      int                     id,
                      const hmap::CoordFrame &coord_frame = hmap::CoordFrame{});
  void send_heightmap_and_texture(
      const float            *h_data,
      const float            *rgba_data,
      int                     width,
      int                     height,
      int                     id,
      const float            *nmap_data = nullptr,
      const hmap::CoordFrame &coord_frame = hmap::CoordFrame{});
  void send_mesh(const float            *vertices,
                 const float            *uvs,
                 const uint32_t         *indices,
                 uint32_t                n_vertices,
                 uint32_t                n_triangles,
                 const float            *rgba_data,
                 const float            *nmap_data,
                 int                     tex_width,
                 int                     tex_height,
                 int                     id,
                 const hmap::CoordFrame &coord_frame = hmap::CoordFrame{});
  void send_cloud(const float            *positions,
                  const float            *values,
                  uint32_t                n_points,
                  int                     id,
                  const hmap::CoordFrame &coord_frame = hmap::CoordFrame{});

private:
  bool          started = false;
  std::uint16_t current_port = 9001;
  QTcpServer    server;
  QTcpSocket   *client_socket = nullptr;
};

} // namespace hesiod