/* Copyright (c) 2023 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QGraphicsRectItem>
#include <QLineF>
#include <QList>
#include <QMenu>
#include <QMouseEvent>

#include "hesiod/gui/widgets/graph/coord_frame_widget.hpp"
#include "hesiod/logger.hpp"
#include "hesiod/model/graph/graph_node.hpp"
#include "hesiod/model/graph_manager/graph_manager.hpp"

#define MAX_SIZE 40000

namespace hesiod
{

CoordFrameWidget::CoordFrameWidget(std::weak_ptr<GraphManager> p_graph_manager,
                                   QWidget                    *parent)
    : QGraphicsView(parent), p_graph_manager(p_graph_manager)
{
  Logger::log()->trace("CoordFrameWidget::CoordFrameWidget");

  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  // build layout
  this->setRenderHint(QPainter::Antialiasing);
  this->setRenderHint(QPainter::SmoothPixmapTransform);
  this->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  this->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  this->setDragMode(QGraphicsView::NoDrag);
  this->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  this->setObjectName("hsdCoordFrame");

  // flip Y-axis
  QTransform transform;
  transform.scale(1.f, -1.f);
  this->setTransform(transform);

  this->setScene(new QGraphicsScene(this));
  this->scene()->setSceneRect(-MAX_SIZE, -MAX_SIZE, (MAX_SIZE * 2), (MAX_SIZE * 2));

  // populate scene
  this->reset();
}

void CoordFrameWidget::add_frame(const std::string &id, int z_depth)
{
  auto gm = this->p_graph_manager.lock();
  if (!gm || !this->scene())
    return;

  GraphNode *graph = gm->get_graph_ref_by_id(id);
  if (!graph)
  {
    Logger::log()->error("CoordFrameWidget::add_frame: Graph ID not found: {}", id);
    return;
  }

  // avoid leaking a stale item if re-added under the same ID
  if (this->frames.contains(id))
    this->remove_frame(id);

  const glm::vec2 origin = graph->get_origin();
  const glm::vec2 size = graph->get_size();
  const float     angle = graph->get_rotation_angle();

  auto *new_frame = new FrameItem(id,
                                  QPointF(origin.x, origin.y),
                                  QPointF(size.x, size.y),
                                  angle);
  this->scene()->addItem(new_frame);
  new_frame->set_z_depth(z_depth >= 0 ? z_depth : gm->get_graph_order_index(id));
  new_frame->set_snap_enabled(this->snap_enabled);
  new_frame->set_view_scale(std::abs(this->transform().m11()));

  // keep track of frame item ptr
  this->frames[id] = new_frame;

  // connections
  this->connect(new_frame,
                &FrameItem::has_changed,
                this,
                [this](const std::string & /* id */) { Q_EMIT this->has_changed(); });

  this->connect(new_frame,
                &FrameItem::selection_changed,
                this,
                [this](const std::string &fid, bool selected)
                {
                  if (selected && !this->is_syncing_selection)
                    Q_EMIT this->frame_selected(fid);
                });
}

void CoordFrameWidget::clear()
{
  for (auto &[_, item] : this->frames)
  {
    if (!item)
      continue;

    if (this->scene())
      this->scene()->removeItem(item);
    delete item;
  }

  this->frames.clear();
  this->update();
}

FrameItem *CoordFrameWidget::get_frame_ref(const std::string &id) const
{
  auto it = this->frames.find(id);
  return it != this->frames.end() ? it->second : nullptr;
}

std::vector<std::string> CoordFrameWidget::get_selected_frame_ids() const
{
  std::vector<std::string> selected;
  for (const auto &[id, frame] : this->frames)
    if (frame && frame->isSelected())
      selected.push_back(id);
  return selected;
}

void CoordFrameWidget::drawBackground(QPainter *painter, const QRectF &rect)
{
  QGraphicsView::drawBackground(painter, rect);

  const qreal view_scale = std::max(1e-4, std::abs(painter->worldTransform().m11()));

  qreal minor_step = 0.25 * COORD_SCALE;
  qreal major_step = 1.0 * COORD_SCALE;

  // adapt major grid spacing when zoomed far out so line count stays bounded
  while (major_step * view_scale < 12.0)
    major_step *= 2.0;

  const bool draw_minor = (minor_step * view_scale >= 6.0);

  if (draw_minor)
  {
    const qreal left = std::floor(rect.left() / minor_step) * minor_step;
    const qreal right = std::ceil(rect.right() / minor_step) * minor_step;
    const qreal top = std::floor(rect.top() / minor_step) * minor_step;
    const qreal bottom = std::ceil(rect.bottom() / minor_step) * minor_step;

    QList<QLineF> minor_lines;
    for (qreal x = left; x <= right; x += minor_step)
      minor_lines.emplace_back(x, top, x, bottom);
    for (qreal y = top; y <= bottom; y += minor_step)
      minor_lines.emplace_back(left, y, right, y);

    painter->setPen(QPen(QColor(255, 255, 255, 18), 0.0));
    painter->drawLines(minor_lines);
  }

  const qreal mleft = std::floor(rect.left() / major_step) * major_step;
  const qreal mright = std::ceil(rect.right() / major_step) * major_step;
  const qreal mtop = std::floor(rect.top() / major_step) * major_step;
  const qreal mbottom = std::ceil(rect.bottom() / major_step) * major_step;

  QList<QLineF> major_lines;
  for (qreal x = mleft; x <= mright; x += major_step)
    major_lines.emplace_back(x, mtop, x, mbottom);
  for (qreal y = mtop; y <= mbottom; y += major_step)
    major_lines.emplace_back(mleft, y, mright, y);

  painter->setPen(QPen(QColor(255, 255, 255, 42), 0.0));
  painter->drawLines(major_lines);
}

void CoordFrameWidget::select_frame(const std::string &id)
{
  if (!this->scene())
    return;

  this->is_syncing_selection = true;
  this->scene()->clearSelection();
  if (auto *frame = this->get_frame_ref(id))
  {
    if (!frame->is_locked())
      frame->setSelected(true);
  }
  this->is_syncing_selection = false;
}

void CoordFrameWidget::set_hovered_frame(const std::string &id, bool hovered)
{
  if (auto it = this->frames.find(id); it != this->frames.end() && it->second)
    it->second->set_is_hovered(hovered);
}

void CoordFrameWidget::contextMenuEvent(QContextMenuEvent *event)
{
  if (!this->scene())
    return;

  const QPointF            scene_pos = this->mapToScene(event->pos());
  std::vector<FrameItem *> hits;
  for (auto *item : this->scene()->items(scene_pos))
    if (auto *frame = dynamic_cast<FrameItem *>(item))
      hits.push_back(frame);

  if (hits.empty())
    return;

  QMenu menu(this);
  for (auto *frame : hits)
  {
    const std::string fid = frame->get_id();
    QAction          *act = menu.addAction(
        QString("Select: %1%2")
            .arg(QString::fromStdString(fid), frame->is_locked() ? " (Locked)" : ""));
    act->setEnabled(!frame->is_locked());
    this->connect(act,
                  &QAction::triggered,
                  this,
                  [this, fid]() { this->select_frame(fid); });
  }

  menu.addSeparator();

  for (auto *frame : hits)
  {
    const std::string fid = frame->get_id();
    const bool        locked = frame->is_locked();
    QAction          *act = menu.addAction(
        QString("%1: %2").arg(locked ? "Unlock" : "Lock", QString::fromStdString(fid)));
    this->connect(act,
                  &QAction::triggered,
                  this,
                  [this, fid, locked]()
                  {
                    if (auto *f = this->get_frame_ref(fid))
                      f->set_locked(!locked);
                  });
  }

  menu.exec(event->globalPos());
}

void CoordFrameWidget::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier) &&
      this->scene())
  {
    const QPointF            scene_pos = this->mapToScene(event->pos());
    std::vector<FrameItem *> hits;
    for (auto *item : this->scene()->items(scene_pos))
      if (auto *frame = dynamic_cast<FrameItem *>(item); frame && !frame->is_locked())
        hits.push_back(frame);

    if (hits.size() > 1)
    {
      size_t next_idx = 0;
      for (size_t i = 0; i < hits.size(); ++i)
      {
        if (hits[i]->isSelected())
        {
          next_idx = (i + 1) % hits.size();
          break;
        }
      }
      this->scene()->clearSelection();
      hits[next_idx]->setSelected(true);
      event->accept();
      return;
    }
  }

  if (event->button() == Qt::LeftButton)
    this->setDragMode(QGraphicsView::ScrollHandDrag);

  QGraphicsView::mousePressEvent(event);
}

void CoordFrameWidget::mouseReleaseEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
    this->setDragMode(QGraphicsView::NoDrag);

  QGraphicsView::mouseReleaseEvent(event);
}

void CoordFrameWidget::on_zoom_to_content()
{
  if (!this->scene())
    return;

  QRectF bbox = this->scene()->itemsBoundingRect();
  if (bbox.isEmpty())
    return;

  // add a margin
  const qreal margin_x = 0.1 * bbox.width();
  const qreal margin_y = 0.1 * bbox.height();
  bbox.adjust(-margin_x, -margin_y, margin_x, margin_y);

  this->fitInView(bbox, Qt::KeepAspectRatio);
  this->sync_frames_view_scale();
}

void CoordFrameWidget::remove_frame(const std::string &id)
{
  auto it = this->frames.find(id);
  if (it == this->frames.end())
    return;

  FrameItem *item = it->second;
  this->frames.erase(it);

  if (item)
  {
    if (this->scene())
      this->scene()->removeItem(item);
    delete item;
  }

  this->update();
}

void CoordFrameWidget::reset()
{
  Logger::log()->trace("CoordFrameWidget::reset");

  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  this->clear();

  // re-populate scene in topological order (single pass)
  const auto order = gm->get_graph_order();
  for (size_t k = 0; k < order.size(); ++k)
  {
    Logger::log()->trace("CoordFrameWidget::reset: adding graph: {}", order[k]);
    this->add_frame(order[k], static_cast<int>(k));
  }
}

void CoordFrameWidget::set_snap_enabled(bool enabled)
{
  this->snap_enabled = enabled;
  for (auto &[_, frame] : this->frames)
    if (frame)
      frame->set_snap_enabled(enabled);
}

void CoordFrameWidget::sync_frames_view_scale()
{
  const qreal scale = std::abs(this->transform().m11());
  for (auto &[_, frame] : this->frames)
    if (frame)
      frame->set_view_scale(scale);
}

void CoordFrameWidget::update_frames_z_depth()
{
  auto gm = this->p_graph_manager.lock();
  if (!gm)
    return;

  const auto order = gm->get_graph_order();
  for (size_t k = 0; k < order.size(); ++k)
  {
    if (auto *frame = this->get_frame_ref(order[k]))
      frame->set_z_depth(static_cast<int>(k));
  }
}

void CoordFrameWidget::wheelEvent(QWheelEvent *event)
{
  const int delta_y = event->angleDelta().y();
  if (delta_y == 0)
  {
    event->accept();
    return;
  }

  constexpr qreal factor = 1.2;
  constexpr qreal min_scale = 0.02;
  constexpr qreal max_scale = 50.0;

  const qreal current = std::abs(this->transform().m11());
  const qreal step = delta_y > 0 ? factor : (1.0 / factor);
  const qreal target = std::clamp(current * step, min_scale, max_scale);
  const qreal applied = (current > 0.0) ? (target / current) : 1.0;

  const QPointF mouse_scene_pos = this->mapToScene(event->position().toPoint());

  this->scale(applied, applied);

  // adjust the view to maintain the zoom centered on the mouse position
  const QPointF new_mouse_scene_pos = this->mapToScene(event->position().toPoint());
  const QPointF delta = new_mouse_scene_pos - mouse_scene_pos;
  this->translate(delta.x(), delta.y());

  this->sync_frames_view_scale();

  event->accept();
}

} // namespace hesiod
