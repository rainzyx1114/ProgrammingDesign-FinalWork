#include "ds_scene_widget.h"
#include "theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <functional>

namespace {

class ZoomView : public QGraphicsView
{
public:
    explicit ZoomView(QWidget* parent = nullptr) : QGraphicsView(parent) {}

    std::function<void()> onUserAdjust;

protected:
    void wheelEvent(QWheelEvent* event) override
    {
        const double factor = event->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
        const double current = transform().m11();
        if ((current < 0.2 && factor < 1.0) || (current > 6.0 && factor > 1.0)) return;
        if (onUserAdjust) onUserAdjust();
        scale(factor, factor);
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (onUserAdjust) onUserAdjust();
        QGraphicsView::mousePressEvent(event);
    }
};

}  // namespace

DsSceneWidget::DsSceneWidget(QWidget* parent) : QWidget(parent)
{
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(4, 4, 4, 4);
    outer->setSpacing(4);

    auto* controls = new QVBoxLayout();
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(4);
    auto* viewBar = new QHBoxLayout();
    viewBar->setSpacing(6);
    auto* overrideBar = new QHBoxLayout();
    overrideBar->setSpacing(6);
    controls->addLayout(viewBar);
    controls->addLayout(overrideBar);

    auto* fitButton = new QPushButton(QString::fromUtf8("适应窗口"), this);
    connect(fitButton, &QPushButton::clicked, this, &DsSceneWidget::fitToWindow);
    viewBar->addWidget(fitButton);

    m_animateBox = new QCheckBox(QString::fromUtf8("动画"), this);
    m_animateBox->setChecked(!Theme::reducedMotion());
    m_animateBox->setEnabled(!Theme::reducedMotion());
    m_animateBox->setToolTip(Theme::reducedMotion()
                                 ? QString::fromUtf8("已遵循系统减少动态效果设置")
                                 : QString::fromUtf8("单步前进时增量动画；拖动滑杆或后退时直接重绘"));
    m_animateBox->setAccessibleName(QString::fromUtf8("启用数据结构步进动画"));
    viewBar->addWidget(m_animateBox);

    m_exportButton = new QPushButton(QString::fromUtf8("导出 PNG"), this);
    m_exportButton->setEnabled(false);
    connect(m_exportButton, &QPushButton::clicked, this, [this]() {
        emit playbackInterruptRequested();
        if (!m_projection.hasVisibleScene) {
            QMessageBox::warning(this, QString::fromUtf8("导出失败"),
                                 QString::fromUtf8("当前没有可导出的图形"));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(
            this, QString::fromUtf8("导出数据结构图"), QStringLiteral("structure.png"),
            QString::fromUtf8("PNG 图片 (*.png)"));
        if (path.isEmpty()) return;
        QString error;
        if (!exportPng(path, &error)) QMessageBox::warning(this, QString::fromUtf8("导出失败"), error);
    });
    viewBar->addWidget(m_exportButton);
    viewBar->addStretch(1);
    auto* zoomHint = new QLabel(QString::fromUtf8("滚轮缩放 · 拖拽平移"), this);
    zoomHint->setProperty("variant", "secondaryText");
    viewBar->addWidget(zoomHint);

    overrideBar->addWidget(new QLabel(QString::fromUtf8("改判"), this));
    m_objectCombo = new QComboBox(this);
    m_objectCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_objectCombo->setMinimumContentsLength(10);
    m_objectCombo->setToolTip(QString::fromUtf8("选择要重新判定的结构"));
    overrideBar->addWidget(m_objectCombo, 1);

    m_kindCombo = new QComboBox(this);
    m_kindCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_kindCombo->setMinimumContentsLength(6);
    m_kindCombo->setToolTip(QString::fromUtf8("推断有误时手动指定结构种类，仅重新布局，不重新执行"));
    for (const auto& k : {ck::Array, ck::List, ck::LinkedList, ck::Stack, ck::Queue, ck::Deque,
                          ck::CircularQueue, ck::Tree, ck::Heap, ck::Graph, ck::HashMap, ck::Map,
                          ck::Set, ck::Object})
        m_kindCombo->addItem(dsKindLabel(k), QString::fromLatin1(k));
    overrideBar->addWidget(m_kindCombo, 1);

    connect(m_objectCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { syncKindCombo(); });
    connect(m_kindCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString id = m_objectCombo->currentData().toString();
        const QString kind = m_kindCombo->currentData().toString();
        if (id.isEmpty() || kind.isEmpty()) return;
        emit playbackInterruptRequested();
        m_overrides[id.toStdString()] = kind.toStdString();
        renderCurrent(false);
    });

    outer->addLayout(controls);

    m_notice = new QLabel(this);
    m_notice->setObjectName("sceneNotice");
    m_notice->setWordWrap(true);
    m_notice->setVisible(false);
    outer->addWidget(m_notice);

    m_view = new ZoomView(this);
    static_cast<ZoomView*>(m_view)->onUserAdjust = [this]() { m_autoFit = false; };
    m_view->setScene(&m_scene);
    m_view->setRenderHint(QPainter::Antialiasing, true);
    m_view->setDragMode(QGraphicsView::ScrollHandDrag);
    m_view->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    m_view->setBackgroundBrush(Theme::sceneBackground());
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setAccessibleName(QString::fromUtf8("数据结构画布"));
    outer->addWidget(m_view, 1);

    m_hint = new QLabel(QString::fromUtf8("运行代码后，这里会画出当前的数据结构"), m_view);
    m_hint->setObjectName("canvasEmptyHint");
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setAttribute(Qt::WA_TransparentForMouseEvents);
}

void DsSceneWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_hint->resize(m_view->size());
}

void DsSceneWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (m_autoFit) fitToWindow();
    m_hint->resize(m_view->size());
}

void DsSceneWidget::reset()
{
    m_current = TStep{};
    m_overrides.clear();
    m_projection = sceneproj::projectStep(m_current);
    m_builder.rebuild(&m_scene, m_current, m_projection);
    m_lastApplied = -1;
    m_autoFit = true;
    m_notice->setVisible(false);
    m_exportButton->setEnabled(false);
    refreshObjectCombo();
    m_hint->setText(QString::fromUtf8("运行代码后，这里会画出当前的数据结构"));
    m_hint->setVisible(true);
    m_hint->resize(m_view->size());
}

void DsSceneWidget::applyStep(const TStep& step)
{
    const bool forward = step.stepIndex == m_lastApplied + 1;
    const bool animate = forward && m_animateBox->isChecked() && !Theme::reducedMotion();
    m_current = step;
    renderCurrent(animate);
    m_lastApplied = step.stepIndex;
}

void DsSceneWidget::renderCurrent(bool animate)
{
    infer::annotateStep(m_current, m_overrides);
    m_projection = sceneproj::projectStep(m_current, m_overrides);

    if (!animate || !m_builder.applyDiff(&m_scene, m_current, animate, m_projection))
        m_builder.rebuild(&m_scene, m_current, m_projection);
    if (m_autoFit) fitToWindow();

    QStringList guesses;
    for (const auto& g : m_projection.visibleGroups) {
        if (g.confidence >= infer::kConfidenceThreshold) continue;
        guesses << QString::fromUtf8("推断（%1，置信度 %2）：%3")
                       .arg(QString::fromStdString(g.rootId))
                       .arg(g.confidence, 0, 'f', 1)
                       .arg(QString::fromStdString(g.explanation));
    }
    m_notice->setText(guesses.join(QStringLiteral("；")));
    m_notice->setVisible(!guesses.isEmpty());

    refreshObjectCombo();
    m_exportButton->setEnabled(m_projection.hasVisibleScene);
    m_hint->setVisible(!m_projection.hasVisibleScene);
    if (!m_projection.hasVisibleScene)
        m_hint->setText(QString::fromUtf8("此步没有可展示的数据结构；普通变量请查看执行视图"));
    m_hint->resize(m_view->size());
}

void DsSceneWidget::refreshObjectCombo()
{
    const QString selected = m_objectCombo->currentData().toString();
    m_objectCombo->blockSignals(true);
    m_objectCombo->clear();
    // One entry per inferred structure, not per object: an override applies to a
    // group root, so offering its member nodes would silently do nothing.
    for (const auto& g : m_projection.visibleGroups) {
        const TObject* root = m_current.findObject(g.rootId);
        if (!root) continue;
        const QString id = QString::fromStdString(g.rootId);
        QString label = id + QStringLiteral(" · ") + QString::fromStdString(root->typeName);
        if (g.members.size() > 1)
            label += QStringLiteral(" (%1)").arg(static_cast<int>(g.members.size()));
        m_objectCombo->addItem(label, id);
    }
    const int index = m_objectCombo->findData(selected);
    m_objectCombo->setCurrentIndex(index >= 0 ? index : 0);
    m_objectCombo->blockSignals(false);
    m_objectCombo->setEnabled(m_objectCombo->count() > 0);
    m_kindCombo->setEnabled(m_objectCombo->count() > 0);
    syncKindCombo();
}

void DsSceneWidget::syncKindCombo()
{
    const QString id = m_objectCombo->currentData().toString();
    if (id.isEmpty()) return;
    for (const auto& g : m_projection.visibleGroups) {
        if (g.rootId != id.toStdString()) continue;
        m_kindCombo->blockSignals(true);
        m_kindCombo->setCurrentIndex(m_kindCombo->findData(QString::fromStdString(g.kind)));
        m_kindCombo->blockSignals(false);
        return;
    }
}

void DsSceneWidget::fitToWindow()
{
    m_autoFit = true;
    if (m_scene.sceneRect().isEmpty()) return;
    m_view->fitInView(m_scene.sceneRect(), Qt::KeepAspectRatio);
    // fitInView zooms in without bound on a tiny scene; keep boxes near life size.
    if (m_view->transform().m11() > 1.3) {
        m_view->resetTransform();
        m_view->centerOn(m_scene.sceneRect().center());
    }
}

bool DsSceneWidget::exportPng(const QString& path, QString* error)
{
    if (!m_projection.hasVisibleScene) {
        if (error) *error = QString::fromUtf8("当前没有可导出的图形");
        return false;
    }
    m_builder.finish();
    const QRectF rect = m_scene.sceneRect();
    if (rect.isEmpty()) {
        if (error) *error = QString::fromUtf8("当前没有可导出的图形");
        return false;
    }
    const qreal scale = 2.0;
    QImage image((rect.size() * scale).toSize(), QImage::Format_ARGB32);
    image.fill(Qt::white);
    m_builder.setLightExport(true);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    m_scene.render(&painter, QRectF(), rect);
    painter.end();
    m_builder.setLightExport(false);
    if (image.save(path)) return true;
    if (error) *error = QString::fromUtf8("无法写入文件：") + path;
    return false;
}