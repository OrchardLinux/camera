// The live picture where Qt Quick draws on the CPU (its software renderer,
// on boards without a GPU driver), where a VideoOutput draws nothing: the
// newest picture the worker made, filling the item, cropped.
#pragma once

#include <QImage>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

namespace omacam {

class FrameItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit FrameItem(QQuickItem *parent = nullptr);
    void setImage(const QImage &image);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QImage m_image;
    bool m_dirty = false;
};

} // namespace omacam
