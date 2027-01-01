#include "memory_tables_panel.h"

#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableWidget>
#include <QVBoxLayout>

// Helper: 将 event 字符串转换为用户友好的描述
static QString eventToDisplayString(const std::string& event) {
    if (event == "line")           return QString::fromUtf8("执行一行");
    if (event == "call")           return QString::fromUtf8("进入函数");
    if (event == "exception")      return QString::fromUtf8("抛出异常");
    if (event == "var_decl")       return QString::fromUtf8("变量声明");
    if (event == "assignment")     return QString::fromUtf8("赋值操作");
    if (event == "call_enter")     return QString::fromUtf8("进入函数调用");
    if (event == "call_return")    return QString::fromUtf8("函数返回");
    if (event == "return")         return QString::fromUtf8("函数返回");
    if (event == "scope_exit")     return QString::fromUtf8("退出作用域");
    if (event == "program_end")    return QString::fromUtf8("程序结束");
    return QString::fromStdString(event);
}

namespace {

QLabel *emptyState(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setProperty("variant", "emptyState");
    return label;
}

}  // namespace

MemoryTablesPanel::MemoryTablesPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("memoryPanel");
    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    // 创建新的右侧滚动区域
    QScrollArea *rightScrollArea = new QScrollArea(this);
    rightScrollArea->setWidgetResizable(true);
    rightScrollArea->setMinimumWidth(240);
    setMinimumWidth(240);
    // 右侧面板容器
    QWidget *rightPanel = new QWidget();
    rightPanel->setObjectName("memoryContent");
    QVBoxLayout *rightPanelLayout = new QVBoxLayout(rightPanel);
    rightPanelLayout->setSpacing(8);
    rightPanelLayout->setContentsMargins(8, 8, 8, 8);

    // --- 1. 事件信息 + 当前函数 行 ---
    QWidget *infoBar = new QWidget();
    QHBoxLayout *infoBarLayout = new QHBoxLayout(infoBar);
    infoBarLayout->setContentsMargins(0, 0, 0, 0);
    infoBarLayout->setSpacing(8);

    m_eventLabel = new QLabel(QString::fromUtf8("Event: -"));
    m_eventLabel->setObjectName("eventLabel");

    m_functionLabel = new QLabel(QString::fromUtf8("Function: -"));
    m_functionLabel->setObjectName("functionLabel");

    infoBarLayout->addWidget(m_eventLabel);
    infoBarLayout->addWidget(m_functionLabel);
    infoBarLayout->addStretch();
    rightPanelLayout->addWidget(infoBar);

    // --- 2. Stack Frames 分区 ---
    QLabel *stackTitle = new QLabel(QString::fromUtf8("Stack Frames"));
    stackTitle->setProperty("variant", "sectionTitle");
    rightPanelLayout->addWidget(stackTitle);

    QWidget *stackContainer = new QWidget();
    m_stackLayout = new QVBoxLayout(stackContainer);
    m_stackLayout->setSpacing(4);
    m_stackLayout->setContentsMargins(0, 0, 0, 0);
    m_stackLayout->setAlignment(Qt::AlignTop);
    rightPanelLayout->addWidget(stackContainer);

    // --- 3. Heap Objects 分区 ---
    QLabel *heapTitle = new QLabel(QString::fromUtf8("Heap Objects"));
    heapTitle->setProperty("variant", "sectionTitle");
    rightPanelLayout->addWidget(heapTitle);

    QWidget *heapContainer = new QWidget();
    m_heapLayout = new QVBoxLayout(heapContainer);
    m_heapLayout->setSpacing(4);
    m_heapLayout->setContentsMargins(0, 0, 0, 0);
    m_heapLayout->setAlignment(Qt::AlignTop);
    rightPanelLayout->addWidget(heapContainer);

    // --- 4. Class Definitions 分区 ---
    QLabel *classTitle = new QLabel(QString::fromUtf8("Class Definitions"));
    classTitle->setProperty("variant", "sectionTitle");
    rightPanelLayout->addWidget(classTitle);

    QWidget *classContainer = new QWidget();
    m_classLayout = new QVBoxLayout(classContainer);
    m_classLayout->setSpacing(4);
    m_classLayout->setContentsMargins(0, 0, 0, 0);
    m_classLayout->setAlignment(Qt::AlignTop);
    rightPanelLayout->addWidget(classContainer);

    // 底部弹簧：stretch 必须为正，否则多余高度会平分给三个分区，
    // 把固定高度的表格在拉高的分区里垂直居中。
    rightPanelLayout->addStretch(1);

    rightScrollArea->setWidget(rightPanel);
    outer->addWidget(rightScrollArea);
    reset();
}

void MemoryTablesPanel::renderStep(const Stepsnapshot &snapshot,
                                   const std::vector<ClassView> &classViews)
{
    renderEventInfo(snapshot.event, snapshot.state.currentLine, snapshot.state.currentFunction);
    renderStackTrace(snapshot.state.stackTrace);
    renderHeapObjects(snapshot.state.objectsOnHeap);
    renderClassViews(classViews);
}

void MemoryTablesPanel::reset()
{
    clearLayout(m_stackLayout);
    clearLayout(m_heapLayout);
    clearLayout(m_classLayout);
    m_stackLayout->addWidget(emptyState(QString::fromUtf8("运行代码后显示当前调用栈"),
                                       m_stackLayout->parentWidget()));
    m_heapLayout->addWidget(emptyState(QString::fromUtf8("运行代码后显示堆对象"),
                                      m_heapLayout->parentWidget()));
    m_classLayout->addWidget(emptyState(QString::fromUtf8("运行代码后显示类定义"),
                                       m_classLayout->parentWidget()));
    if (m_eventLabel) m_eventLabel->setText(QString::fromUtf8("Event: -"));
    if (m_functionLabel) m_functionLabel->setText(QString::fromUtf8("Function: -"));
}

void MemoryTablesPanel::clearLayout(QLayout *layout) {
    if (layout == nullptr) return;
    QLayoutItem *item;
    while ((item = layout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            delete item->widget(); // 删除控件
        }
        delete item;
    }
}

void MemoryTablesPanel::renderStackTrace(const StackTraceView& trace)
{
    // 1. 清空旧的界面
    clearLayout(m_stackLayout);
    if (trace.frames.empty()) {
        m_stackLayout->addWidget(emptyState(QString::fromUtf8("当前步骤没有栈帧"),
                                           m_stackLayout->parentWidget()));
        return;
    }

    // 2. 遍历所有的栈帧 (通常调用栈是从底向上，最外层函数在最下面，当前函数在最上面)
    // 为了模仿 Python Tutor，我们采用逆序遍历，把当前正在执行的栈帧放在最上面
    for (auto it = trace.frames.rbegin(); it != trace.frames.rend(); ++it) {
        const StackFrameView& frame = *it;

        // 3. 创建一个 GroupBox 代表这个函数
        QString frameTitle = QString::fromStdString(frame.functionName) +
                             " (Line: " + QString::number(frame.lineNumber) + ")";
        QGroupBox *frameBox = new QGroupBox(frameTitle);
        frameBox->setObjectName("stackFrameCard");
        frameBox->setProperty("variant", "stackCard");
        frameBox->setAccessibleName(QString::fromUtf8("栈帧 %1").arg(frameTitle));
        QVBoxLayout *frameLayout = new QVBoxLayout(frameBox);

        // 4. 创建一个表格来显示变量
        QTableWidget *table = new QTableWidget();
        table->setColumnCount(3); // 3列：名称，类型，值
        table->setHorizontalHeaderLabels(QStringList() << "Name" << "Type" << "Value");

        // 美化表格
        // Name列根据内容自动适应宽度
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        // Type列也根据内容自动适应
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        // Value列最长，让它填满剩余的所有空间！
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        table->verticalHeader()->setVisible(false); // 隐藏左侧行号
        table->setEditTriggers(QAbstractItemView::NoEditTriggers); // 禁止双击编辑
        table->setSelectionMode(QAbstractItemView::NoSelection); // 禁止选中

        // 5. 将变量数据填入表格
        int rowCount = frame.variables.size();
        table->setRowCount(rowCount);
        for (int i = 0; i < rowCount; ++i) {
            const VariableInfo& var = frame.variables[i];
            // 注意：队友给的是 std::string，Qt 需要用 QString，所以要转换
            table->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(var.name)));
            table->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(var.type)));
            table->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(var.value)));
        }

        // 根据行数自动调整表格高度，避免出现滚动条
        table->setFixedHeight(table->horizontalHeader()->height() + (table->rowHeight(0) * rowCount) + 2);

        // 6. 把表格装进 GroupBox，把 GroupBox 装进主布局
        frameLayout->addWidget(table);
        m_stackLayout->addWidget(frameBox);
    }
}

void MemoryTablesPanel::renderEventInfo(const std::string& event, int currentLine, const std::string& currentFunction)
{
    if (m_eventLabel) {
        QString eventText = eventToDisplayString(event);
        if (currentLine > 0) {
            m_eventLabel->setText(QString::fromUtf8("Event: %1  (Line %2)")
                .arg(eventText)
                .arg(currentLine));
        } else {
            m_eventLabel->setText(QString::fromUtf8("Event: %1").arg(eventText));
        }
    }
    if (m_functionLabel) {
        QString funcName = currentFunction.empty()
            ? QString::fromUtf8("全局作用域")
            : QString::fromStdString(currentFunction);
        m_functionLabel->setText(QString::fromUtf8("Function: %1").arg(funcName));
    }
}

void MemoryTablesPanel::renderHeapObjects(const std::vector<ObjectView>& objects)
{
    clearLayout(m_heapLayout);

    if (objects.empty()) {
        m_heapLayout->addWidget(emptyState(QString::fromUtf8("当前没有堆对象"),
                                          m_heapLayout->parentWidget()));
        return;
    }

    for (const auto& obj : objects) {
        // 每个堆对象一个 GroupBox，橙色风格（Python Tutor 的 heap 区域风格）
        QString title = QString::fromStdString(obj.className);
        QGroupBox *objBox = new QGroupBox(title);
        objBox->setObjectName("heapObjectCard");
        objBox->setProperty("variant", "heapCard");
        objBox->setAccessibleName(QString::fromUtf8("堆对象 %1").arg(title));

        QVBoxLayout *objLayout = new QVBoxLayout(objBox);

        // 如果有基类信息，显示继承关系
        if (!obj.baseClass.empty()) {
            QLabel *baseLabel = new QLabel(
                QString::fromUtf8("继承自") + QString::fromStdString(obj.baseClass));
            baseLabel->setProperty("variant", "tertiaryText");
            objLayout->addWidget(baseLabel);
        }

        // 成员变量表格
        if (!obj.members.empty()) {
            QTableWidget *table = new QTableWidget();
            table->setColumnCount(3);
            table->setHorizontalHeaderLabels(
                QStringList() << QString::fromUtf8("成员") << QString::fromUtf8("类型") << QString::fromUtf8("值"));

            table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
            table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
            table->verticalHeader()->setVisible(false);
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            table->setSelectionMode(QAbstractItemView::NoSelection);

            int row = 0;
            for (const auto& mem : obj.members) {
                if (mem.isMethod) continue; // 跳过方法，只显示数据成员
                table->setRowCount(row + 1);
                table->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(mem.name)));
                table->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(mem.type)));
                table->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(mem.value)));
                ++row;
            }

            // 如果没有数据成员（全是方法），显示提示
            if (row == 0) {
                delete table;
                QLabel *noDataLabel = emptyState(QString::fromUtf8("无数据成员"), objBox);
                objLayout->addWidget(noDataLabel);
            } else {
                table->setFixedHeight(
                    table->horizontalHeader()->height() + (table->rowHeight(0) * row) + 2);
                objLayout->addWidget(table);
            }
        } else {
            QLabel *noMembers = emptyState(QString::fromUtf8("无成员"), objBox);
            objLayout->addWidget(noMembers);
        }

        // 虚表信息
        if (!obj.vtable.empty()) {
            QLabel *vtableLabel = new QLabel(QString::fromUtf8("虚函数表 (VTable)"));
            vtableLabel->setProperty("variant", "subsectionTitle");
            objLayout->addWidget(vtableLabel);
            for (const auto& vt : obj.vtable) {
                QLabel *entry = new QLabel("  " + QString::fromStdString(vt.first) +
                    " → " + QString::fromStdString(vt.second));
                entry->setProperty("variant", "tertiaryText");
                objLayout->addWidget(entry);
            }
        }

        m_heapLayout->addWidget(objBox);
    }
}

void MemoryTablesPanel::renderClassViews(const std::vector<ClassView>& classViews)
{
    clearLayout(m_classLayout);

    if (classViews.empty()) {
        m_classLayout->addWidget(emptyState(QString::fromUtf8("当前没有类定义"),
                                           m_classLayout->parentWidget()));
        return;
    }

    for (const auto& cv : classViews) {
        // 每个类一个 GroupBox，绿色风格
        QString title = QString::fromStdString(cv.classname);
        if (!cv.baseClass.empty()) {
            title += QString::fromUtf8(" 继承自 ") + QString::fromStdString(cv.baseClass);
        }
        QGroupBox *classBox = new QGroupBox(title);
        classBox->setObjectName("classDefinitionCard");
        classBox->setProperty("variant", "classCard");
        classBox->setAccessibleName(QString::fromUtf8("类定义 %1").arg(title));

        QVBoxLayout *classLayout = new QVBoxLayout(classBox);

        bool hasContent = false; // 追踪是否有任何内容被添加

        // 继承深度
        if (cv.inheritance_depth > 0) {
            QLabel *depthLabel = new QLabel(
                QString::fromUtf8("继承深度: %1").arg(cv.inheritance_depth));
            depthLabel->setProperty("variant", "tertiaryText");
            classLayout->addWidget(depthLabel);
            hasContent = true;
        }

        // 派生类
        if (!cv.derived_classes.empty()) {
            QString derivedStr = QString::fromUtf8("派生类: ");
            for (size_t i = 0; i < cv.derived_classes.size(); ++i) {
                if (i > 0) derivedStr += ", ";
                derivedStr += QString::fromStdString(cv.derived_classes[i]);
            }
            QLabel *derivedLabel = new QLabel(derivedStr);
            derivedLabel->setProperty("variant", "tertiaryText");
            classLayout->addWidget(derivedLabel);
            hasContent = true;
        }

        // 数据成员
        bool hasDataMembers = false;
        for (const auto& m : cv.members) {
            if (!m.isMethod) { hasDataMembers = true; break; }
        }

        if (hasDataMembers) {
            QLabel *memSectionLabel = new QLabel(QString::fromUtf8("数据成员"));
            memSectionLabel->setProperty("variant", "subsectionTitle");
            classLayout->addWidget(memSectionLabel);

            QTableWidget *memTable = new QTableWidget();
            memTable->setColumnCount(3);
            memTable->setHorizontalHeaderLabels(
                QStringList() << QString::fromUtf8("名称") << QString::fromUtf8("类型") << QString::fromUtf8("值"));

            memTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
            memTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
            memTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
            memTable->verticalHeader()->setVisible(false);
            memTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
            memTable->setSelectionMode(QAbstractItemView::NoSelection);

            int row = 0;
            for (const auto& m : cv.members) {
                if (m.isMethod) continue;
                memTable->setRowCount(row + 1);
                memTable->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(m.name)));
                memTable->setItem(row, 1, new QTableWidgetItem(QString::fromStdString(m.type)));
                memTable->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(m.value)));
                ++row;
            }
            if (row > 0) {
                memTable->setFixedHeight(
                    memTable->horizontalHeader()->height() + (memTable->rowHeight(0) * row) + 2);
                classLayout->addWidget(memTable);
                hasContent = true;
            } else {
                delete memTable;
            }
        }

        // 方法
        bool hasMethods = false;
        for (const auto& m : cv.methods) {
            if (m.isMethod) { hasMethods = true; break; }
        }

        if (hasMethods) {
            QLabel *methSectionLabel = new QLabel(QString::fromUtf8("方法"));
            methSectionLabel->setProperty("variant", "subsectionTitle");
            classLayout->addWidget(methSectionLabel);
            hasContent = true;

            for (const auto& m : cv.methods) {
                if (!m.isMethod) continue;
                QString methodSig = "  " + QString::fromStdString(m.name) +
                    "(" + QString::fromStdString(m.type) + ")";
                if (!m.value.empty()) {
                    methodSig += " → " + QString::fromStdString(m.value);
                }
                QLabel *methodLabel = new QLabel(methodSig);
                methodLabel->setProperty("variant", "tertiaryText");
                classLayout->addWidget(methodLabel);
            }
        }

        // 虚表
        if (!cv.vtable.empty()) {
            QLabel *vtableLabel = new QLabel(QString::fromUtf8("虚函数表 (VTable)"));
            vtableLabel->setProperty("variant", "subsectionTitle");
            classLayout->addWidget(vtableLabel);
            hasContent = true;
            for (const auto& vt : cv.vtable) {
                QLabel *entry = new QLabel("  " + QString::fromStdString(vt.first) +
                    " → " + QString::fromStdString(vt.second));
                entry->setProperty("variant", "tertiaryText");
                classLayout->addWidget(entry);
            }
        }

        // 只有当有内容时才添加 classBox，避免空白区域
        if (hasContent) {
            m_classLayout->addWidget(classBox);
        } else {
            delete classBox; // 无内容时删除，避免内存泄漏
        }
    }
}
