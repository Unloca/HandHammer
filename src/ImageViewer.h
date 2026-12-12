// Copyright 2026 Ji Ang
// SPDX-License-Identifier: Apache-2.0

#ifndef IMAGEVIEWER_H
#define IMAGEVIEWER_H

#include "Editor.h"

#include <QAbstractScrollArea>
#include <QImage>
#include <QPoint>

// Image view state: restores exactly when switching editors (image <-> hex)
struct ImageViewState
{
    double scale = 1.0;
    bool fitToWindow = true;
    int horizontalValue = 0;
    int verticalValue = 0;
};

// Read-only image preview:
//   - Wheel and Ctrl+wheel zoom (anchored at mouse, min = fit-to-window); Shift+wheel pans
//   - Native scroll bars once 1:1 or zoomed content exceeds the viewport; left-drag to pan
//   - Double-click toggles between "fit to window" and 1:1
// Implements IEditor to reuse tabs, session restore and closing; not editable, isDirty always false.
class ImageViewer : public QAbstractScrollArea, public IEditor
{
    Q_OBJECT

public:
    explicit ImageViewer(QWidget *parent = nullptr);

    bool loadFile(const QString &path, QString *error = nullptr) override;
    bool saveFile(QString *error = nullptr) override;
    QString filePath() const override;
    void gotoLine(int line) override;
    void gotoPosition(int line, int column) override;
    int currentLine() const override;
    int currentColumn() const override;
    int cursorOffset() const override;
    void gotoOffset(int offset) override;
    int topOffset() const override;
    void setTopOffset(int offset) override;
    void scrollCursorIntoView() override;
    bool isHex() const override { return false; }
    bool isDirty() const override { return false; }

    // View mode: fit to window / 1:1 actual pixels
    void zoomToFit();
    void zoomToActual();
    bool isFitToWindow() const { return m_fitToWindow; }
    double zoomScale() const { return m_scale; }
    // Whether toggling original/preview makes a visible difference: false for small images identical at fit and 1:1
    bool canToggleZoom() const;

    // Read/restore the current zoom scale and scroll position (used when swapping image and hex views)
    ImageViewState viewState() const;
    void setViewState(const ImageViewState &state);

signals:
    void zoomChanged(); // Zoom scale or "fit to window" state changed

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    QSize scaledImageSize() const;
    double fitScale() const;
    void applyFitScale();
    void setScaleAround(double scale, const QPoint &anchor);
    void updateScrollBars();
    QPointF imagePointAt(const QPoint &viewportPos) const;
    void updateCursorShape();

    QString m_path;
    QImage m_image;
    double m_scale = 1.0;
    bool m_fitToWindow = true;
    bool m_dragging = false;
    QPoint m_dragStart;
    int m_dragStartH = 0;
    int m_dragStartV = 0;
};

#endif // IMAGEVIEWER_H
