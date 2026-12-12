#include "FlowToolBar.h"

#include <QFrame>
#include <QLayout>
#include <QResizeEvent>
#include <QToolButton>
#include <QVector>

namespace {

// Simplified flow layout: widgets run left to right and wrap when they do not fit; centered vertically per row.
class FlowLayout : public QLayout
{
public:
    explicit FlowLayout(QWidget *parent = nullptr, int spacing = 6)
        : QLayout(parent)
    {
        setContentsMargins(2, 2, 2, 2);
        setSpacing(spacing);
    }

    ~FlowLayout() override
    {
        while (QLayoutItem *item = takeAt(0))
            delete item;
    }

    void addItem(QLayoutItem *item) override { m_items.append(item); }
    int count() const override { return m_items.size(); }
    QLayoutItem *itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem *takeAt(int index) override
    {
        if (index < 0 || index >= m_items.size())
            return nullptr;
        return m_items.takeAt(index);
    }

    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override
    {
        return doLayout(QRect(0, 0, width, 0), true);
    }
    void setGeometry(const QRect &rect) override
    {
        QLayout::setGeometry(rect);
        doLayout(rect, false);
    }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override
    {
        QSize size;
        for (const QLayoutItem *item : m_items)
            size = size.expandedTo(item->minimumSize());
        const QMargins margins = contentsMargins();
        return size + QSize(margins.left() + margins.right(),
                            margins.top() + margins.bottom());
    }

private:
    int doLayout(const QRect &rect, bool measureOnly) const
    {
        QVector<QLayoutItem *> visible;
        visible.reserve(m_items.size());
        for (QLayoutItem *item : m_items) {
            if (!item->isEmpty())
                visible.append(item);
        }

        const QMargins margins = contentsMargins();
        const QRect area = rect.marginsRemoved(margins);
        const int gap = spacing();

        // Split into rows by width first; each row is as tall as its tallest widget
        struct Row
        {
            int begin;
            int end;
            int height;
        };
        QVector<Row> rows;
        int begin = 0;
        int lineHeight = 0;
        int x = area.x();
        for (int i = 0; i < visible.size(); ++i) {
            const QSize hint = visible.at(i)->sizeHint();
            if (i > begin && x + hint.width() > area.x() + area.width()) {
                rows.append({begin, i, lineHeight});
                begin = i;
                x = area.x();
                lineHeight = 0;
            }
            x += hint.width() + gap;
            lineHeight = qMax(lineHeight, hint.height());
        }
        rows.append({begin, static_cast<int>(visible.size()), lineHeight});

        int y = area.y();
        for (const Row &row : rows) {
            x = area.x();
            for (int i = row.begin; i < row.end; ++i) {
                QLayoutItem *item = visible.at(i);
                const QSize hint = item->sizeHint();
                const int itemY = y + (row.height - hint.height()) / 2;
                if (!measureOnly)
                    item->setGeometry(QRect(QPoint(x, itemY), hint));
                x += hint.width() + gap;
            }
            y += row.height + gap;
        }

        if (rows.isEmpty())
            return margins.top() + margins.bottom();
        return y - gap - rect.y() + margins.bottom();
    }

    QVector<QLayoutItem *> m_items;
};

} // namespace

FlowToolBar::FlowToolBar(QWidget *parent)
    : QWidget(parent)
    , m_layout(new FlowLayout(this))
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QAction *FlowToolBar::addAction(QAction *action)
{
    if (!action)
        return nullptr;

    auto *button = new QToolButton(this);
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setDefaultAction(action);
    addWidget(button);
    // WindowShortcut only works inside this window once the action is added to this widget
    QWidget::addAction(action);

    // QToolButton does not follow the action's visibility; text, check state, and enabled state
    // do follow automatically via setDefaultAction
    connect(action, &QAction::changed, this, [this, action, button] {
        button->setVisible(action->isVisible());
        relayout();
    });
    button->setVisible(action->isVisible());
    return action;
}

void FlowToolBar::addWidget(QWidget *widget)
{
    if (!widget)
        return;
    widget->setParent(this);
    m_layout->addWidget(widget);
    relayout();
}

void FlowToolBar::addSeparator()
{
    auto *line = new QFrame(this);
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Sunken);
    line->setFixedSize(1, qMax(16, fontMetrics().height()));
    m_layout->addWidget(line);
    relayout();
}

QSize FlowToolBar::sizeHint() const
{
    const int height = m_height > 0 ? m_height : singleRowHeight();
    return QSize(200, height);
}

QSize FlowToolBar::minimumSizeHint() const
{
    return QSize(100, singleRowHeight());
}

int FlowToolBar::heightForWidth(int width) const
{
    return m_layout ? m_layout->heightForWidth(width) : -1;
}

void FlowToolBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateHeight();
}

int FlowToolBar::singleRowHeight() const
{
    int height = 0;
    for (int i = 0; i < m_layout->count(); ++i) {
        QLayoutItem *item = m_layout->itemAt(i);
        if (item && !item->isEmpty())
            height = qMax(height, item->sizeHint().height());
    }
    const QMargins margins = m_layout->contentsMargins();
    return height > 0 ? height + margins.top() + margins.bottom() : 0;
}

void FlowToolBar::relayout()
{
    m_layout->invalidate();
    updateGeometry();
    updateHeight();
}

void FlowToolBar::updateHeight()
{
    if (!m_layout || width() <= 0)
        return;
    const int height = m_layout->heightForWidth(width());
    if (height <= 0 || height == m_height)
        return;
    m_height = height;
    setFixedHeight(height);
    updateGeometry();
}
