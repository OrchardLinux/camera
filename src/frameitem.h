// The live camera preview item: on GPU boards, uploads NV12 Y + UV planes
// directly to R8 / RG8 RHI textures and converts YUV->RGB with rotation and
// aspect-fill crop in a fragment shader (zero CPU color conversion). On
// software-rendered boards (or non-NV12 formats such as YUYV), displays the
// upright QImage produced by the worker.
#pragma once

#include <QByteArray>
#include <QImage>
#include <QMetaType>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

namespace omacam {

struct Nv12Frame {
    int width = 0;
    int height = 0;
    int rotation = 0; // clockwise degrees: 0, 90, 180, 270
    QByteArray yData;  // tightly packed width * height
    QByteArray uvData; // tightly packed width * (height / 2)

    bool isValid() const
    {
        return width > 0 && height > 0 && (width % 2) == 0 && (height % 2) == 0
            && yData.size() >= qsizetype(width) * qsizetype(height)
            && uvData.size() >= qsizetype(width) * qsizetype(height / 2);
    }
};

class FrameItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit FrameItem(QQuickItem *parent = nullptr);
    void setImage(const QImage &image);
    void setNv12Frame(const Nv12Frame &frame);

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QImage m_image;
    Nv12Frame m_nv12;
    bool m_hasNv12 = false;
    bool m_dirty = false;
};

} // namespace omacam

Q_DECLARE_METATYPE(omacam::Nv12Frame)
