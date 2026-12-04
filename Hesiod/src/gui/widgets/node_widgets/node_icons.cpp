/* Copyright (c) 2026 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <QPainter>
#include <QPainterPath>

#include "hesiod/gui/widgets/node_widgets/node_icons.hpp"
#include "hesiod/logger.hpp"

namespace hesiod
{

namespace
{

constexpr double pi = 3.14159265358979323846;
constexpr double arrow_spread = 40.0; // an arrow head's arms, off its axis, in degrees

enum class Ink
{
  Stroke,   // !  plain strokes
  Soft,     // ~  strokes held back
  Shape,    // #  filled and outlined
  SoftShape // %  filled faintly, no outline
};

struct Layer
{
  Ink          ink = Ink::Stroke;
  QPainterPath lines;
  QPainterPath dots;
};

struct Glyph
{
  std::vector<Layer> layers;
};

struct Token
{
  char   command = 0; // 0: a number
  double number = 0.0;
};

using Table = std::map<std::string, const char *>;

Table make_table(const NodeIconDef *defs, std::size_t count)
{
  Table table;
  for (std::size_t i = 0; i < count; ++i)
    table[defs[i].name] = defs[i].drawing;
  return table;
}

const Table &parts()
{
  static const Table table = make_table(node_icon_parts, node_icon_part_count);
  return table;
}

const Table &drawings()
{
  static const Table table = make_table(node_icon_drawings, node_icon_drawing_count);
  return table;
}

bool is_command(char ch)
{
  return ch == '~' || ch == '!' || ch == '#' || ch == '%' || (ch >= 'A' && ch <= 'Z') ||
         (ch >= 'a' && ch <= 'z');
}

/// Splits a drawing into commands and numbers, shared parts written out.
bool tokenize(const char *text, std::vector<Token> &out, int depth = 0)
{
  if (!text || depth > node_icon::max_part_depth)
    return false;

  const char *c = text;
  while (*c)
  {
    const char ch = *c;
    if (ch == ' ' || ch == ',' || ch == '\t' || ch == '\n')
    {
      ++c;
    }
    else if (ch == '@')
    {
      const char *end = c + 1;
      while (*end && *end != ' ')
        ++end;
      const auto it = parts().find(std::string(c + 1, end));
      if (it == parts().end() || !tokenize(it->second, out, depth + 1))
        return false;
      c = end;
    }
    else if (is_command(ch))
    {
      out.push_back({ch, 0.0});
      ++c;
    }
    else
    {
      // read by hand: strtod follows the C locale, and under one that writes
      // its decimals with a comma every ".5" in the table would be lost
      const char *end = c;
      double      sign = 1.0, value = 0.0, place = 0.1;
      bool        digits = false;
      if (*end == '-')
      {
        sign = -1.0;
        ++end;
      }
      for (; *end >= '0' && *end <= '9'; ++end, digits = true)
        value = value * 10.0 + (*end - '0');
      if (*end == '.')
        for (++end; *end >= '0' && *end <= '9'; ++end, digits = true, place *= 0.1)
          value += (*end - '0') * place;
      if (!digits)
        return false;
      out.push_back({0, sign * value});
      c = end;
    }
  }
  return true;
}

/// Reads a drawing into painter paths, one layer per run of an ink.
bool read(const char *text, Glyph &glyph)
{
  std::vector<Token> tokens;
  if (!tokenize(text, tokens))
    return false;

  const double mid = node_icon::grid * 0.5;
  Layer        layer;
  double       tx = mid, ty = mid, ts = 1.0; // "T": where and how large
  std::size_t  at = 0;
  bool         ok = true;

  auto to_x = [&](double v) { return tx + ts * (v - mid); };
  auto to_y = [&](double v) { return ty + ts * (v - mid); };
  auto more = [&]() { return at < tokens.size() && tokens[at].command == 0; };
  auto num = [&]()
  {
    if (!more())
    {
      ok = false;
      return 0.0;
    }
    return tokens[at++].number;
  };
  auto flush = [&](Ink next)
  {
    if (!layer.lines.isEmpty() || !layer.dots.isEmpty())
      glyph.layers.push_back(layer);
    layer = Layer{next, QPainterPath(), QPainterPath()};
  };
  // Qt measures angles anticlockwise, the drawings clockwise from three
  // o'clock, the way the screen's y axis runs
  auto arc = [&](double cx, double cy, double r, double a0, double a1, bool fresh)
  {
    const QRectF  box(cx - r, cy - r, 2.0 * r, 2.0 * r);
    const QPointF first(cx + r * std::cos(a0 * pi / 180.0),
                        cy + r * std::sin(a0 * pi / 180.0));
    if (fresh || layer.lines.elementCount() == 0)
      layer.lines.moveTo(first);
    else
      layer.lines.lineTo(first);
    layer.lines.arcTo(box, -a0, -(a1 - a0));
  };

  while (at < tokens.size() && ok)
  {
    const char command = tokens[at++].command;
    switch (command)
    {
    case '!':
      flush(Ink::Stroke);
      break;
    case '~':
      flush(Ink::Soft);
      break;
    case '#':
      flush(Ink::Shape);
      break;
    case '%':
      flush(Ink::SoftShape);
      break;
    case 'T':
      tx = num();
      ty = num();
      ts = num();
      break;
    case 'M':
    {
      const double x = to_x(num()), y = to_y(num());
      layer.lines.moveTo(x, y);
      break;
    }
    case 'L':
      while (more() && ok)
      {
        const double x = to_x(num()), y = to_y(num());
        layer.lines.lineTo(x, y);
      }
      break;
    case 'H':
      layer.lines.lineTo(to_x(num()), layer.lines.currentPosition().y());
      break;
    case 'V':
      layer.lines.lineTo(layer.lines.currentPosition().x(), to_y(num()));
      break;
    case 'C':
      while (more() && ok)
      {
        const double x1 = to_x(num()), y1 = to_y(num());
        const double x2 = to_x(num()), y2 = to_y(num());
        const double x = to_x(num()), y = to_y(num());
        layer.lines.cubicTo(x1, y1, x2, y2, x, y);
      }
      break;
    case 'Q':
    {
      const double x1 = to_x(num()), y1 = to_y(num());
      const double x = to_x(num()), y = to_y(num());
      layer.lines.quadTo(x1, y1, x, y);
      break;
    }
    case 'Z':
      layer.lines.closeSubpath();
      break;
    case 'O':
    {
      const double cx = to_x(num()), cy = to_y(num()), r = num() * ts;
      layer.lines.addEllipse(QPointF(cx, cy), r, r);
      break;
    }
    case 'E':
    {
      const double cx = to_x(num()), cy = to_y(num());
      const double rx = num() * ts, ry = num() * ts;
      layer.lines.addEllipse(QPointF(cx, cy), rx, ry);
      break;
    }
    case 'R':
    {
      const double x = to_x(num()), y = to_y(num());
      const double w = num() * ts, h = num() * ts, r = num() * ts;
      if (r <= 0.0)
        layer.lines.addRect(QRectF(x, y, w, h));
      else
        layer.lines.addRoundedRect(QRectF(x, y, w, h), r, r);
      break;
    }
    case 'U':
    case 'A':
    {
      const double cx = to_x(num()), cy = to_y(num()), r = num() * ts;
      const double a0 = num(), a1 = num();
      arc(cx, cy, r, a0, a1, command == 'U');
      break;
    }
    case 'D':
    {
      const double cx = to_x(num()), cy = to_y(num()), r = num() * ts;
      layer.dots.addEllipse(QPointF(cx, cy), r, r);
      break;
    }
    case 'K':
    {
      const double x = to_x(num()), y = to_y(num());
      const double a = num(), n = num() * ts;
      const double left = (a + 180.0 - arrow_spread) * pi / 180.0;
      const double right = (a + 180.0 + arrow_spread) * pi / 180.0;
      layer.lines.moveTo(x + n * std::cos(left), y + n * std::sin(left));
      layer.lines.lineTo(x, y);
      layer.lines.lineTo(x + n * std::cos(right), y + n * std::sin(right));
      break;
    }
    default:
      ok = false;
      break;
    }
  }

  flush(Ink::Stroke);
  return ok;
}

/// The glyph under a name, read on first use; nullptr if there is none.
const Glyph *glyph_for(const QString &name)
{
  // node-based, so a glyph handed out stays where it is as others are added
  static std::unordered_map<std::string, std::optional<Glyph>> cache;

  const std::string key = name.toStdString();
  if (const auto it = cache.find(key); it != cache.end())
    return it->second ? &*it->second : nullptr;

  // "=Other" stands for the drawing of another entry
  std::string entry = key;
  const char *text = nullptr;
  for (int hop = 0; hop < node_icon::max_alias_hops; ++hop)
  {
    const auto it = drawings().find(entry);
    if (it == drawings().end() || !it->second)
      break;
    if (it->second[0] != '=')
    {
      text = it->second;
      break;
    }
    entry = it->second + 1;
  }

  std::optional<Glyph> glyph;
  if (text)
  {
    Glyph read_glyph;
    if (read(text, read_glyph))
      glyph = std::move(read_glyph);
    else
      Logger::log()->warn("node icon '{}' could not be read", key);
  }

  auto &slot = cache[key] = std::move(glyph);
  return slot ? &*slot : nullptr;
}

} // namespace

bool has_node_icon(const QString &name) { return glyph_for(name) != nullptr; }

bool paint_node_icon(QPainter      &painter,
                     const QRectF  &box,
                     const QColor  &color,
                     const QString &name)
{
  const Glyph *glyph = glyph_for(name);
  if (!glyph || box.isEmpty())
    return glyph != nullptr;

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.translate(box.topLeft());
  painter.scale(box.width() / node_icon::grid, box.height() / node_icon::grid);

  for (const Layer &layer : glyph->layers)
  {
    QColor ink = color;
    if (layer.ink == Ink::Soft)
      ink.setAlphaF(float(color.alphaF() * node_icon::soft_alpha));
    else if (layer.ink == Ink::SoftShape)
      ink.setAlphaF(float(color.alphaF() * node_icon::soft_fill_alpha));

    const bool filled = layer.ink == Ink::Shape || layer.ink == Ink::SoftShape;
    const bool outlined = layer.ink != Ink::SoftShape;

    if (!layer.lines.isEmpty())
    {
      painter.setPen(
          outlined
              ? QPen(ink, node_icon::stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
              : QPen(Qt::NoPen));
      painter.setBrush(filled ? QBrush(ink) : QBrush(Qt::NoBrush));
      painter.drawPath(layer.lines); // odd-even: a shape inside a shape is a hole
    }

    if (!layer.dots.isEmpty())
    {
      painter.setPen(Qt::NoPen);
      painter.setBrush(ink);
      painter.drawPath(layer.dots);
    }
  }

  painter.restore();
  return true;
}

} // namespace hesiod
