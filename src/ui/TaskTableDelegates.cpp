#include "ui/TaskTableDelegates.hpp"
#include "ui/IconFactory.hpp"
#include "ui/TaskTableModel.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QWidget>

// 任务表的四类委托：
// - StateDelegate：状态列，保留模型的状态语义色，避免 QSS 选中态覆盖
// - ProgressDelegate：进度列，自绘圆角进度条 + 右侧百分比
// - TimeSpeedDelegate：耗时/速度列，只替换显示文本
// - ActionDelegate：操作列，按任务状态自绘按钮并处理 hover/点击/tooltip

namespace {

// 将两种颜色按比例混合，用于生成与背景有轻微对比的 tooltip 底色。
QColor mixColor(const QColor &base, const QColor &overlay, qreal ratio)
{
    const qreal inv = 1.0 - ratio;
    return QColor(qRound(base.red() * inv + overlay.red() * ratio),
                  qRound(base.green() * inv + overlay.green() * ratio),
                  qRound(base.blue() * inv + overlay.blue() * ratio),
                  base.alpha());
}

// 将毫秒和倍速格式化为“mm:ss · 1.25x”；没有数据时显示破折号。
QString formatTimeSpeed(qint64 elapsedMs, double speed)
{
    if (elapsedMs <= 0 && speed <= 0.001)
        return QStringLiteral("—");

    const qint64 secs = qMax<qint64>(0, elapsedMs / 1000);
    QString text = QStringLiteral("%1:%2")
                       .arg(secs / 60, 2, 10, QChar('0'))
                       .arg(secs % 60, 2, 10, QChar('0'));
    if (speed > 0.001)
        text += QStringLiteral(" · %1x").arg(speed, 0, 'f', 2);
    return text;
}

} // namespace

// ---------------------------------------------------------------- StateDelegate

// 状态列：选中行也要保持模型给出的状态颜色。
// 默认 delegate 会把文字交给 style/QSS，选中时可能使用 HighlightedText 覆盖
// ForegroundRole；所以这里先让 style 画背景，再用模型颜色自己画状态文字。
StateDelegate::StateDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

void StateDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    // 先读取默认文本、字体和调色板；文本稍后清空，让样式只画背景。
    initStyleOption(&opt, index);

    const QString text = opt.text;

    // ForegroundRole 由 TaskTableModel 根据 task.state 返回；直接读取可绕过
    // 选中态的 HighlightedText/QSS 颜色。
    QColor color = index.data(Qt::ForegroundRole).value<QBrush>().color();
    if (!color.isValid()) {
        // 模型没有提供颜色时，退回主题的普通/选中文字色。
        color = opt.palette.color((opt.state & QStyle::State_Selected)
                                      ? QPalette::HighlightedText
                                      : QPalette::Text);
    }

    // 让样式只画背景、选中态和 hover；文字由后面的 drawText 自己绘制。
    opt.text.clear();
    opt.state &= ~QStyle::State_HasFocus;
    QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    if (text.isEmpty())
        return;

    // save/restore 保护画笔和字体，避免影响后续单元格。
    painter->save();
    painter->setPen(color);
    painter->setFont(opt.font);

    // 内容区由样式决定，自动应用主题里的 QSS padding；样式不可用时回退到 10px。
    QRect content = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);
    if (!content.isValid())
        content = opt.rect.adjusted(10, 0, -10, 0);

    // 选中行也使用模型给的状态色，而不是 QSS 的选中文字色。
    painter->drawText(content, Qt::AlignLeft | Qt::AlignVCenter, text);
    painter->restore();
}

// ---------------------------------------------------------------- ProgressDelegate

// 进度列：8px 圆角进度条 + 右侧百分比；背景和选中态仍由样式绘制。
ProgressDelegate::ProgressDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

void ProgressDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                             const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    // 清空 DisplayRole 默认文本（例如 "37%"），避免样式在默认位置重复画文字。
    opt.text.clear();
    opt.state &= ~QStyle::State_HasFocus;

    // 先让样式画背景、选中态和 hover，进度条内容随后叠加。
    QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    // 使用 ProgressRole 的原始数值，不解析 DisplayRole 的文本。
    const double pct =
        qBound(0.0, index.data(TaskTableModel::ProgressRole).toDouble(), 100.0);

    // 内容区由样式决定，自动应用主题里的 QSS padding；样式不可用时回退到 10px。
    QRect content =
        style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);
    if (!content.isValid())
        content = opt.rect.adjusted(10, 0, -10, 0);

    // 百分比是次要信息：缩小 1pt，最低 8pt；像素字号不调整。
    QFont font = opt.font;
    if (font.pointSizeF() > 0)
        font.setPointSizeF(qMax(8.0, font.pointSizeF() - 1.0));

    // 按实际字体计算 "100%" 宽度，避免大字体或高 DPI 下被裁切。
    const QFontMetrics fm(font);
    const int pctWidth =
        qMax(40, fm.horizontalAdvance(QStringLiteral("100%")) + 8);

    constexpr int barHeight = 8;
    constexpr int gap = 8;

    // 右侧给百分比和间距预留空间，剩余宽度给进度条。
    const qreal barWidth =
        qMax<qreal>(0.0, content.width() - pctWidth - gap);
    // 轨道垂直居中；QRectF 便于按小数比例计算填充宽度。
    const QRectF trackRect(content.x(),
                           content.y() + (content.height() - barHeight) / 2.0,
                           barWidth, barHeight);
    if (trackRect.width() <= 0)
        return;

    // 保护 painter 状态，避免污染后续单元格。
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);

    // 轨道：主题 Mid 色 + 低透明度，圆角半径等于高度一半。
    QColor trackColor = opt.palette.color(QPalette::Mid);
    trackColor.setAlpha(30);
    painter->setBrush(trackColor);
    painter->drawRoundedRect(trackRect, barHeight / 2.0, barHeight / 2.0);

    if (pct > 0.0) {
        // 填充使用独立强调色，避免与选中行背景同色而“消失”；宽度按百分比缩放。
        const QColor fillColor("#4c8dff");
        QRectF fillRect = trackRect;
        fillRect.setWidth(trackRect.width() * pct / 100.0);
        painter->setBrush(fillColor);
        painter->drawRoundedRect(fillRect, barHeight / 2.0, barHeight / 2.0);
    }

    // 百分比区域放在内容区右侧；+1 是因为 QRect::right() 包含端点。
    const QRect textRect(content.right() - pctWidth + 1, content.y(),
                         pctWidth, content.height());

    // 交给样式画文字，自动处理选中/禁用态颜色；字体已经缩放。
    painter->setFont(font);
    style->drawItemText(
        painter, textRect, Qt::AlignRight | Qt::AlignVCenter, opt.palette,
        opt.state.testFlag(QStyle::State_Enabled),
        QStringLiteral("%1%").arg(static_cast<int>(pct)),
        opt.state.testFlag(QStyle::State_Selected) ? QPalette::HighlightedText
                                                   : QPalette::Text);
    painter->restore();
}

// ---------------------------------------------------------------- TimeSpeedDelegate

// 耗时/速度列：不改变默认绘制方式，只通过 initStyleOption 替换显示文本。
TimeSpeedDelegate::TimeSpeedDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

void TimeSpeedDelegate::initStyleOption(QStyleOptionViewItem *option,
                                        const QModelIndex &index) const
{
    // 保留默认 delegate 的字体、颜色、背景和选中态处理，只覆盖文字。
    QStyledItemDelegate::initStyleOption(option, index);
    if (!index.isValid())
        return;
    option->text = formatTimeSpeed(index.data(TaskTableModel::ElapsedMsRole).toLongLong(),
                                   index.data(TaskTableModel::SpeedRole).toDouble());
}

// ---------------------------------------------------------------- ActionDelegate

// 操作列：没有真实 QToolButton，按任务状态自绘图标按钮，并处理 hover/tooltip/点击。
ActionDelegate::ActionDelegate(QObject *parent) : QStyledItemDelegate(parent)
{
    // 需要 viewport 的鼠标移动事件来实现按钮 hover；parent 必须是 QAbstractItemView。
    m_view = qobject_cast<QAbstractItemView *>(parent);
    if (!m_view)
        return;
    m_view->setMouseTracking(true);
    m_view->viewport()->setMouseTracking(true);
    m_view->viewport()->installEventFilter(this);
}

void ActionDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                           const QModelIndex &index) const
{
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    opt.text.clear();
    opt.state &= ~QStyle::State_HasFocus;

    // 先让样式画背景/选中态，再在上面叠加操作按钮。
    QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    // StateRole 决定当前状态可用的按钮集合，不依赖显示文本。
    const auto state = index.data(TaskTableModel::StateRole).value<TranscodeTask::State>();
    const QVector<int> actions = actionsForState(state);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    for (int action : actions) {
        const QRect rect = buttonRect(opt.rect, state, action);
        if (rect.isEmpty())
            continue;

        // 只有 hover 的 index 和 action 同时匹配时才画背景。
        if (m_hoverAction == action && m_hoverIndex.isValid() && m_hoverIndex == index) {
            QColor hover = opt.palette.color(QPalette::Highlight);
            hover.setAlpha(100);
            painter->setPen(Qt::NoPen);
            painter->setBrush(hover);
            painter->drawRoundedRect(rect, 7, 7);
        }

        // 图标居中绘制，四周留 6px 内边距。
        const QIcon icon = IconFactory::icon(iconName(action));
        if (!icon.isNull())
            icon.paint(painter, rect.adjusted(6, 6, -6, -6), Qt::AlignCenter);
    }
    painter->restore();
}

bool ActionDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view,
                               const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (event->type() == QEvent::ToolTip && index.isValid()
        && index.column() == TaskTableModel::ActionColumn) {
        // tooltip 按具体按钮命中，而不是整个操作单元格。
        const QRect cellRect = view ? view->visualRect(index) : option.rect;
        const int action = actionAt(index, cellRect, event->pos());
        if (action >= 0) {
            showToolTip(toolTip(action), event->globalPos());
            return true;
        }
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

bool ActionDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                 const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (event->type() == QEvent::MouseButtonRelease && index.isValid()
        && index.column() == TaskTableModel::ActionColumn) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            // 点击后先隐藏自定义 tooltip，再处理动作。
            hideToolTip();
            // 鼠标释放时做按钮命中；发出业务 id + 动作，不直接操作队列。
            const QRect cellRect = m_view ? m_view->visualRect(index) : option.rect;
            const int action = actionAt(index, cellRect, mouseEvent->position().toPoint());
            if (action >= 0) {
                emit actionTriggered(index.data(TaskTableModel::TaskIdRole).toString(), action);
                return true;
            }
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

bool ActionDelegate::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_view || watched != m_view->viewport())
        return QStyledItemDelegate::eventFilter(watched, event);

    if (event->type() == QEvent::MouseMove) {
        // 鼠标移动：更新 hover 的按钮，并仅在状态变化时请求重绘。
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        const QPoint pos = mouseEvent->position().toPoint();
        const QModelIndex index = m_view->indexAt(pos);

        QPersistentModelIndex newHoverIndex;
        int newHoverAction = -1;
        if (index.isValid() && index.column() == TaskTableModel::ActionColumn) {
            const int action = actionAt(index, m_view->visualRect(index), pos);
            if (action >= 0) {
                newHoverIndex = index;
                newHoverAction = action;
            }
        }

        if (newHoverIndex != m_hoverIndex || newHoverAction != m_hoverAction) {
            // 鼠标移到别的按钮/离开按钮时，先隐藏旧 tooltip。
            hideToolTip();
            m_hoverIndex = newHoverIndex;
            m_hoverAction = newHoverAction;
            m_view->viewport()->update();
        }
        m_view->viewport()->setCursor(newHoverAction >= 0 ? Qt::PointingHandCursor
                                                          : Qt::ArrowCursor);
    } else if (event->type() == QEvent::Leave) {
        // 离开 viewport：清除 hover、tooltip 和鼠标指针。
        hideToolTip();
        if (m_hoverIndex.isValid() || m_hoverAction >= 0) {
            m_hoverIndex = QPersistentModelIndex();
            m_hoverAction = -1;
            m_view->viewport()->update();
        }
        m_view->viewport()->unsetCursor();
    } else if (event->type() == QEvent::Wheel
               || event->type() == QEvent::MouseButtonPress) {
        // 滚动或点击时，tooltip 的位置/上下文可能已经变化。
        hideToolTip();
    }
    return QStyledItemDelegate::eventFilter(watched, event);
}

// 状态 -> 可用操作；结束态只保留删除。
QVector<int> ActionDelegate::actionsForState(TranscodeTask::State state) const
{
    switch (state) {
    case TranscodeTask::State::Waiting:
        return {Start, Stop, Remove};
    case TranscodeTask::State::Running:
        return {Pause, Stop};
    case TranscodeTask::State::Paused:
        return {Resume, Stop};
    case TranscodeTask::State::Done:
    case TranscodeTask::State::Failed:
    case TranscodeTask::State::Cancelled:
        return {Remove};
    }
    return {};
}

QRect ActionDelegate::buttonRect(const QRect &cellRect, TranscodeTask::State state,
                                 int action) const
{
    const QVector<int> actions = actionsForState(state);
    const int index = actions.indexOf(action);
    if (index < 0)
        return {};

    // 按钮从单元格左侧开始排列；每个 28x28，间距 2px。
    // 如果希望整体居中，可先计算 totalWidth 再改为：
    // x = cellRect.x() + (cellRect.width() - totalWidth) / 2 + ...
    constexpr int buttonSize = 28;
    constexpr int spacing = 2;
    const int x = cellRect.x() + index * (buttonSize + spacing);
    const int y = cellRect.y() + (cellRect.height() - buttonSize) / 2;
    return QRect(x, y, buttonSize, buttonSize);
}

int ActionDelegate::actionAt(const QModelIndex &index, const QRect &cellRect,
                             const QPoint &pos) const
{
    if (!index.isValid())
        return -1;
    // 用与绘制相同的 buttonRect 做命中测试，保证视觉区域和点击区域一致。
    const auto state = index.data(TaskTableModel::StateRole).value<TranscodeTask::State>();
    for (int action : actionsForState(state)) {
        if (buttonRect(cellRect, state, action).contains(pos))
            return action;
    }
    return -1;
}

// 动作 -> 图标资源名；IconFactory 负责 SVG 着色。
QString ActionDelegate::iconName(int action) const
{
    switch (action) {
    case Start: return QStringLiteral("play");
    case Pause: return QStringLiteral("pause");
    case Resume: return QStringLiteral("resume");
    case Stop: return QStringLiteral("stop");
    case Remove: return QStringLiteral("trash");
    default: return {};
    }
}

// 动作 -> tooltip 文案。
QString ActionDelegate::toolTip(int action) const
{
    switch (action) {
    case Start: return tr("启动");
    case Pause: return tr("暂停");
    case Resume: return tr("恢复");
    case Stop: return tr("停止");
    case Remove: return tr("移除");
    default: return {};
    }
}

// 自定义圆角 tooltip：无边框顶层窗口 + 半透明背景，避免 QToolTip 的
// 原生窗口 frame 在圆角外侧留下矩形边框。
class RoundedToolTip : public QWidget
{
public:
    explicit RoundedToolTip(QWidget *parent)
        : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setWindowFlag(Qt::NoDropShadowWindowHint, true);
        if (parent)
            setFont(parent->font());
    }

    void setColors(const QColor &background, const QColor &text)
    {
        m_background = background;
        m_textColor = text;
        update();
    }

    void showText(const QString &text, const QPoint &globalPos)
    {
        m_text = text;
        const QFontMetrics fm(font());
        resize(fm.horizontalAdvance(text) + 40, fm.height() + 24);
        move(globalPos + QPoint(12, 16));
        show();
        raise();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_background);
        painter.drawRoundedRect(rect(), 8, 8);

        painter.setPen(m_textColor);
        painter.drawText(rect().adjusted(10, 6, -10, -6),
                         Qt::AlignCenter, m_text);
    }

private:
    QString m_text;
    QColor m_background;
    QColor m_textColor;
};

void ActionDelegate::showToolTip(const QString &text, const QPoint &globalPos)
{
    if (!m_view)
        return;

    if (!m_toolTip)
        m_toolTip = new RoundedToolTip(m_view);

    // 跟随当前主题的卡片/文字色，不依赖 QToolTip 的 QSS。
    const QPalette pal = m_view->palette();
    QColor background = pal.color(QPalette::Base);
    QColor textColor = pal.color(QPalette::Text);
    if (!background.isValid())
        background = pal.color(QPalette::Window);
    if (!textColor.isValid())
        textColor = pal.color(QPalette::WindowText);

    // 轻微混入文字色，让 tooltip 与主窗口/表格背景区分开，同时保持无边框。
    background = mixColor(background, textColor, 0.10);

    m_toolTip->setColors(background, textColor);
    m_toolTip->showText(text, globalPos);
}

void ActionDelegate::hideToolTip()
{
    if (m_toolTip)
        m_toolTip->hide();
}
