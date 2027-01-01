#ifndef DS_SCENE_WIDGET_H
#define DS_SCENE_WIDGET_H

#include <QGraphicsScene>
#include <QWidget>

#include "scene_builder.h"
#include "scene_projection.h"
#include "structure_infer.h"
#include "trace_model.h"

class QGraphicsView;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;

// The "数据结构" tab: a zoomable, pannable drawing of the current step's objects.
// Forward single steps animate incrementally; jumps and backward steps rebuild,
// because interpolating across unrelated states would be misleading.
class DsSceneWidget : public QWidget
{
    Q_OBJECT
public:
    explicit DsSceneWidget(QWidget* parent = nullptr);

    void applyStep(const TStep& step);
    void reset();

    bool exportPng(const QString& path, QString* error);

signals:
    void playbackInterruptRequested();

public slots:
    void fitToWindow();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void refreshObjectCombo();
    void syncKindCombo();
    void renderCurrent(bool animate);

    QGraphicsView* m_view = nullptr;
    QGraphicsScene m_scene;
    SceneBuilder m_builder;
    QLabel* m_hint = nullptr;
    QLabel* m_notice = nullptr;
    QCheckBox* m_animateBox = nullptr;
    QComboBox* m_objectCombo = nullptr;
    QComboBox* m_kindCombo = nullptr;
    QPushButton* m_exportButton = nullptr;
    TStep m_current;
    infer::Overrides m_overrides;
    sceneproj::Projection m_projection;
    int m_lastApplied = -1;
    // Auto-fit stays on until the user zooms or pans; then their framing wins.
    bool m_autoFit = true;
};

#endif  // DS_SCENE_WIDGET_H