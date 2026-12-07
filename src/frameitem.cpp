#include "frameitem.h"

#include "core/orientation.h"

#include <QQuickWindow>
#include <QSGImageNode>

namespace omacam {

FrameItem::FrameItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void FrameItem::setImage(const QImage &image)
{
    m_image = image;
    m_dirty = true;
    update();
}

QSGNode *FrameItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_image.isNull() || !window()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    if (m_dirty) {
        node->setTexture(window()->createTextureFromImage(m_image));
        m_dirty = false;
    }
    node->setRect(boundingRect());
    node->setSourceRect(cropToFill(m_image.size(), size()));
    return node;
}

} // namespace omacam
