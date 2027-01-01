#ifndef MEMORY_TABLES_PANEL_H
#define MEMORY_TABLES_PANEL_H

// The Python-Tutor-style table view: event/function banner, stack frames, heap
// objects and class definitions. Extracted from MainWindow so the window only
// wires things together.
//
// This is the base view and works for every backend, because it consumes the
// legacy string-flattened contract. The graphics panel is an additional view on
// the structured contract, not a replacement.

#include <QWidget>
#include <string>
#include <vector>

#include "visualization_data.h"

class QLabel;
class QVBoxLayout;
class QLayout;

class MemoryTablesPanel : public QWidget {
    Q_OBJECT
public:
    explicit MemoryTablesPanel(QWidget *parent = nullptr);

    void renderStep(const Stepsnapshot &snapshot, const std::vector<ClassView> &classViews);
    void reset();

private:
    void clearLayout(QLayout *layout);
    void renderStackTrace(const StackTraceView &trace);
    void renderEventInfo(const std::string &event, int currentLine, const std::string &currentFunction);
    void renderHeapObjects(const std::vector<ObjectView> &objects);
    void renderClassViews(const std::vector<ClassView> &classViews);

    QVBoxLayout *m_stackLayout = nullptr;
    QVBoxLayout *m_heapLayout = nullptr;
    QVBoxLayout *m_classLayout = nullptr;
    QLabel *m_eventLabel = nullptr;
    QLabel *m_functionLabel = nullptr;
};

#endif  // MEMORY_TABLES_PANEL_H