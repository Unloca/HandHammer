// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#include "ImageViewer.h"

#include <QImageReader>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>

#include <cmath>

namespace {

constexpr double kMinScale = 0.02;
constexpr double kMaxScale = 16.0;
constexpr qint64 kMaxPixels = 64LL * 1024 * 1024; // prescale above this count to keep decoding within memory
constexpr double kWheelZoomStep = 1.15;          // zoom factor per mouse wheel notch (120)
constexpr double kTrackpadZoomDamping = 1.0015;  // trackpad pixel deltas accumulate, so one swipe cannot over-zoom
constexpr double kMaxZoomPerEvent = 1.3;         // cap per wheel event to avoid jumps

} // namespace

ImageViewer::ImageViewer(QWidget *parent)
    : QAbstractScrollArea(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setAutoFillBackground(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    // Repaint the viewport whenever a scrollbar scrolls, keeping drawing in sync with the scroll values
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this,
            [this](int) { viewport()->update(); });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this,
            [this](int) { viewport()->update(); });
}

bool ImageViewer::loadFile(const QString &path, QString *error)
{
    QImageReader reader(path);
    // Let Qt apply the JPEG EXIF orientation so photos are not sideways
    reader.setAutoTransform(true);

    const QSize size = reader.size();
    if (size.isValid() && qint64(size.width()) * size.height() > kMaxPixels)
        reader.setScaledSize(size.scaled(4096, 4096, Qt::KeepAspectRatio));

    const QImage image = reader.read();
    if (image.isNull()) {
        if (error)
            *error = reader.errorString();
        return false;
    }

    m_path = path;
    m_image = image;
    m_fitToWindow = true;
    m_scale = fitScale();
    horizontalScrollBar()->setValue(0);
    verticalScrollBar()->setValue(0);
    updateScrollBars();
    updateCursorShape();

    // No new translatable text: show the pixel size directly on hover
    setToolTip(QStringLiteral("%1 × %2").arg(m_image.width()).arg(m_image.height()));
    return true;
}

// Images are read-only: saving is a no-op, so closing never prompts because of isDirty
bool ImageViewer::saveFile(QString *error)
{
    Q_UNUSED(error);
    return true;
}

QString ImageViewer::filePath() const
{
    return m_path;
}

// The positioning API below is meaningless for images; keep empty implementations to satisfy the IEditor contract
void ImageViewer::gotoLine(int line) { Q_UNUSED(line); }
void ImageViewer::gotoPosition(int line, int column)
{
    Q_UNUSED(line);
    Q_UNUSED(column);
}
int ImageViewer::currentLine() const { return 1; }
int ImageViewer::currentColumn() const { return 0; }
int ImageViewer::cursorOffset() const { return 0; }
void ImageViewer::gotoOffset(int offset) { Q_UNUSED(offset); }
int ImageViewer::topOffset() const { return 0; }
void ImageViewer::setTopOffset(int offset) { Q_UNUSED(offset); }
void ImageViewer::scrollCursorIntoView() {}

void ImageViewer::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), palette().brush(QPalette::Base));
    if (m_image.isNull())
        return;

    const QSize content = scaledImageSize();
    const QSize view = viewport()->size();
    // Center along axes where the content is smaller than the viewport; otherwise the scrollbar sets the origin
    const int x = content.width() <= view.width()
                      ? (view.width() - content.width()) / 2
                      : -horizontalScrollBar()->value();
    const int y = content.height() <= view.height()
                      ? (view.height() - content.height()) / 2
                      : -verticalScrollBar()->value();

    // Smooth sampling when shrinking; nearest-neighbor when zooming in so pixel grains stay visible
    painter.setRenderHint(QPainter::SmoothPixmapTransform, m_scale < 1.0);
    painter.drawImage(QRect(QPoint(x, y), content), m_image);
}

void ImageViewer::resizeEvent(QResizeEvent *event)
{
    QAbstractScrollArea::resizeEvent(event);
    if (m_fitToWindow) {
        const double before = m_scale;
        m_scale = fitScale();
        // A resize changes whether a small image fits entirely, which in turn decides if F9 is available
        if (!qFuzzyCompare(before, m_scale))
            emit zoomChanged();
    }
    updateScrollBars();
    updateCursorShape();
}

void ImageViewer::wheelEvent(QWheelEvent *event)
{
    if (m_image.isNull()) {
        QAbstractScrollArea::wheelEvent(event);
        return;
    }

    const QPoint angle = event->angleDelta();
    const QPoint pixel = event->pixelDelta();
    const int delta = angle.y() != 0 ? angle.y() : angle.x();

    // Shift+wheel: scroll horizontally (map the vertical wheel delta to the horizontal scrollbar)
    if (event->modifiers() & Qt::ShiftModifier) {
        if (delta != 0)
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta);
        event->accept();
        return;
    }

    // Pure horizontal scroll (no vertical delta): keep the left/right scrolling semantics
    if (angle.y() == 0 && pixel.y() == 0) {
        const int horizontal = angle.x() != 0 ? angle.x() : pixel.x();
        if (horizontal != 0)
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() - horizontal);
        event->accept();
        return;
    }

    // Plain wheel and Ctrl+wheel behave the same: zoom anchored at the mouse position
    // Trackpads send pixel deltas, so accumulate a damped factor per pixel; a mouse wheel steps per notch
    const double factor = pixel.y() != 0
                              ? std::pow(kTrackpadZoomDamping, pixel.y())
                              : std::pow(kWheelZoomStep, angle.y() / 120.0);
    const double bounded = qBound(1.0 / kMaxZoomPerEvent, factor, kMaxZoomPerEvent);
    setScaleAround(m_scale * bounded, event->position().toPoint());
    event->accept();
}

void ImageViewer::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !m_image.isNull()) {
        m_dragging = true;
        m_dragStart = event->position().toPoint();
        m_dragStartH = horizontalScrollBar()->value();
        m_dragStartV = verticalScrollBar()->value();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void ImageViewer::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging) {
        const QPoint delta = event->position().toPoint() - m_dragStart;
        horizontalScrollBar()->setValue(m_dragStartH - delta.x());
        verticalScrollBar()->setValue(m_dragStartV - delta.y());
        event->accept();
        return;
    }
    QAbstractScrollArea::mouseMoveEvent(event);
}

void ImageViewer::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragging && event->button() == Qt::LeftButton) {
        m_dragging = false;
        updateCursorShape();
        event->accept();
        return;
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

// Double-click toggles between fit-to-window and 1:1, sharing the same path as the F10 toggle
void ImageViewer::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_image.isNull()) {
        QAbstractScrollArea::mouseDoubleClickEvent(event);
        return;
    }

    if (m_fitToWindow)
        zoomToActual();
    else
        zoomToFit();
    event->accept();
}

void ImageViewer::zoomToFit()
{
    applyFitScale();
    updateCursorShape();
    emit zoomChanged();
}

void ImageViewer::zoomToActual()
{
    m_fitToWindow = false;
    m_scale = 1.0;
    horizontalScrollBar()->setValue(0);
    verticalScrollBar()->setValue(0);
    updateScrollBars();
    updateCursorShape();
    emit zoomChanged();
}

QSize ImageViewer::scaledImageSize() const
{
    if (m_image.isNull())
        return QSize();
    return QSize(qMax(1, qRound(m_image.width() * m_scale)),
                 qMax(1, qRound(m_image.height() * m_scale)));
}

double ImageViewer::fitScale() const
{
    if (m_image.isNull() || !viewport())
        return 1.0;
    const double sx = double(viewport()->width()) / m_image.width();
    const double sy = double(viewport()->height()) / m_image.height();
    // Never enlarge small images, to avoid blur
    return qMin(1.0, qMin(sx, sy));
}

void ImageViewer::applyFitScale()
{
    m_fitToWindow = true;
    m_scale = fitScale();
    horizontalScrollBar()->setValue(0);
    verticalScrollBar()->setValue(0);
    updateScrollBars();
}

// Zooms around anchor (viewport coordinates): the image point under it stays put across the zoom
void ImageViewer::setScaleAround(double scale, const QPoint &anchor)
{
    // Zoom floor is fit-to-window: the whole image may not shrink below the viewport
    const double fitted = fitScale();
    const double clamped = qBound(fitted, scale, kMaxScale);
    if (qFuzzyCompare(clamped, m_scale))
        return;

    // Returning to the fit ratio restores fit-to-window mode, so window resizes still adapt automatically
    if (!m_fitToWindow && clamped <= fitted) {
        applyFitScale();
        updateCursorShape();
        emit zoomChanged();
        return;
    }

    const QPointF imagePoint = imagePointAt(anchor);
    m_scale = clamped;
    m_fitToWindow = false;

    // Update the scroll range for the new size first, then derive the scroll values for the anchor
    updateScrollBars();

    const QSize content = scaledImageSize();
    const QSize view = viewport()->size();
    if (content.width() > view.width())
        horizontalScrollBar()->setValue(qRound(anchor.x() - imagePoint.x() * m_scale));
    if (content.height() > view.height())
        verticalScrollBar()->setValue(qRound(anchor.y() - imagePoint.y() * m_scale));

    updateCursorShape();
    emit zoomChanged();
}

void ImageViewer::updateScrollBars()
{
    if (!viewport())
        return;

    const QSize content = scaledImageSize();
    const QSize view = viewport()->size();
    const int singleStep = qMax(1, qRound(24 * m_scale));

    QScrollBar *hBar = horizontalScrollBar();
    hBar->setRange(0, qMax(0, content.width() - view.width()));
    hBar->setPageStep(view.width());
    hBar->setSingleStep(singleStep);

    QScrollBar *vBar = verticalScrollBar();
    vBar->setRange(0, qMax(0, content.height() - view.height()));
    vBar->setPageStep(view.height());
    vBar->setSingleStep(singleStep);

    viewport()->update();
}

// Image coordinates of a viewport point (used to keep the anchor fixed while zooming)
QPointF ImageViewer::imagePointAt(const QPoint &viewportPos) const
{
    const QSize content = scaledImageSize();
    const QSize view = viewport()->size();
    const int x = content.width() <= view.width()
                      ? (view.width() - content.width()) / 2
                      : -horizontalScrollBar()->value();
    const int y = content.height() <= view.height()
                      ? (view.height() - content.height()) / 2
                      : -verticalScrollBar()->value();
    if (m_scale <= 0.0)
        return QPointF();
    return QPointF((viewportPos.x() - x) / m_scale, (viewportPos.y() - y) / m_scale);
}

bool ImageViewer::canToggleZoom() const
{
    if (m_image.isNull())
        return false;
    // In fit-to-window, switching to 1:1 is pointless when the image already fits: the two are identical
    if (m_fitToWindow)
        return fitScale() < 1.0;
    // Outside fit mode, switching back to preview is pointless when the current zoom already equals the fit scale
    return !qFuzzyCompare(m_scale, fitScale());
}

ImageViewState ImageViewer::viewState() const
{
    ImageViewState state;
    state.scale = m_scale;
    state.fitToWindow = m_fitToWindow;
    state.horizontalValue = horizontalScrollBar()->value();
    state.verticalValue = verticalScrollBar()->value();
    return state;
}

void ImageViewer::setViewState(const ImageViewState &state)
{
    if (m_image.isNull())
        return;

    m_fitToWindow = state.fitToWindow;
    m_scale = m_fitToWindow ? fitScale() : qBound(kMinScale, state.scale, kMaxScale);
    updateScrollBars();
    // The scroll range may have just changed with the viewport size; setValue clamps to the valid range
    horizontalScrollBar()->setValue(state.horizontalValue);
    verticalScrollBar()->setValue(state.verticalValue);
    updateCursorShape();
    viewport()->update();
    emit zoomChanged();
}

void ImageViewer::updateCursorShape()
{
    if (m_dragging)
        viewport()->setCursor(Qt::ClosedHandCursor);
    else if (horizontalScrollBar()->maximum() > 0 || verticalScrollBar()->maximum() > 0)
        viewport()->setCursor(Qt::OpenHandCursor);
    else
        viewport()->unsetCursor();
}
