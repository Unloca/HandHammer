#pragma once

#include <QAction>
#include <QWidget>

class QLayout;

// Toolbar content container: the outer QToolBar holds only this widget, which wraps its buttons
// and widgets onto several rows to fit the available width.
// QToolBar itself is single-row: when it runs short of width it collapses trailing actions into
// the >> menu on the right instead of wrapping.
class FlowToolBar : public QWidget
{
public:
    explicit FlowToolBar(QWidget *parent = nullptr);

    QAction *addAction(QAction *action);
    template <typename Receiver, typename Func>
    QAction *addAction(const QString &text, Receiver *receiver, Func slot)
    {
        auto *action = new QAction(text, receiver);
        QObject::connect(action, &QAction::triggered, receiver, slot);
        return addAction(action);
    }
    void addWidget(QWidget *widget);
    void addSeparator();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    int singleRowHeight() const;
    void relayout();
    void updateHeight();

    QLayout *m_layout = nullptr;
    int m_height = 0;
};
