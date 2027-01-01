#include "theme.h"

#include <QApplication>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Theme {

QColor background() { return QColor(QStringLiteral("#0F141E")); }
QColor surface() { return QColor(QStringLiteral("#151C28")); }
QColor surfaceAlt() { return QColor(QStringLiteral("#1B2432")); }
QColor border() { return QColor(QStringLiteral("#2B3648")); }
QColor text() { return QColor(QStringLiteral("#E7ECF3")); }
QColor mutedText() { return QColor(QStringLiteral("#A4B0C2")); }
QColor primary() { return QColor(QStringLiteral("#2563EB")); }
QColor primaryHover() { return QColor(QStringLiteral("#1D4ED8")); }
QColor focus() { return QColor(QStringLiteral("#93C5FD")); }
QColor danger() { return QColor(QStringLiteral("#F87171")); }
QColor warning() { return QColor(QStringLiteral("#FBBF24")); }
QColor success() { return QColor(QStringLiteral("#34D399")); }
QColor info() { return QColor(QStringLiteral("#60A5FA")); }
QColor accent() { return QColor(QStringLiteral("#C4B5FD")); }
QColor dangerSurface() { return QColor(QStringLiteral("#2A1D24")); }
QColor warningSurface() { return QColor(QStringLiteral("#29251B")); }
QColor primarySurface() { return QColor(QStringLiteral("#17233A")); }
QColor successSurface() { return QColor(QStringLiteral("#152821")); }
QColor sceneBackground() { return QColor(QStringLiteral("#101824")); }
QColor sceneCell() { return QColor(QStringLiteral("#1B283A")); }
QColor sceneKeyCell() { return QColor(QStringLiteral("#292447")); }
QColor sceneRefCell() { return QColor(QStringLiteral("#162C46")); }
QColor sceneBorder() { return QColor(QStringLiteral("#52657F")); }

namespace {

QPalette palette()
{
    QPalette p;
    p.setColor(QPalette::Window, background());
    p.setColor(QPalette::WindowText, text());
    p.setColor(QPalette::Base, surface());
    p.setColor(QPalette::AlternateBase, surfaceAlt());
    p.setColor(QPalette::ToolTipBase, surfaceAlt());
    p.setColor(QPalette::ToolTipText, text());
    p.setColor(QPalette::Text, text());
    p.setColor(QPalette::Button, surfaceAlt());
    p.setColor(QPalette::ButtonText, text());
    p.setColor(QPalette::BrightText, QColor(Qt::white));
    p.setColor(QPalette::Highlight, primary());
    p.setColor(QPalette::HighlightedText, QColor(Qt::white));
    p.setColor(QPalette::Link, focus());
    p.setColor(QPalette::LinkVisited, accent());
    p.setColor(QPalette::PlaceholderText, mutedText());

    const QColor disabledText(QStringLiteral("#64748B"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Base, background());
    p.setColor(QPalette::Disabled, QPalette::Button, surface());
    p.setColor(QPalette::Disabled, QPalette::Highlight, border());
    p.setColor(QPalette::Disabled, QPalette::HighlightedText, mutedText());
    return p;
}

QString styleSheet()
{
    QString css = QStringLiteral(R"(
QWidget {
    color: @text@;
    font-size: 14px;
}
QMainWindow, QDialog, QWidget#centralwidget, QWidget#left_widget,
QWidget#bottom_widget {
    background-color: @background@;
}
QMenuBar, QMenu, QToolBar, QStatusBar {
    background-color: @surface@;
    color: @text@;
    border: none;
}
QMenuBar { border-bottom: 1px solid @border@; }
QMenuBar::item {
    padding: 6px 10px;
    background: transparent;
    border-radius: 4px;
}
QMenuBar::item:selected, QMenuBar::item:pressed { background-color: @surfaceAlt@; }
QMenu {
    border: 1px solid @border@;
    border-radius: 6px;
    padding: 4px;
}
QMenu::item { padding: 7px 28px 7px 12px; border-radius: 4px; }
QMenu::item:selected { background-color: @primary@; color: #FFFFFF; }
QMenu::item:disabled { color: #64748B; }
QMenu::separator { height: 1px; background: @border@; margin: 4px 8px; }
QLabel { background: transparent; }
QLabel[variant="secondaryText"], QLabel[variant="emptyState"] { color: @mutedText@; }
QLabel[variant="emptyState"] { padding: 8px 4px; font-style: italic; }
QLabel[variant="sectionTitle"] { font-size: 15px; font-weight: 600; padding: 4px 0; }
QLabel[variant="tertiaryText"] { color: @mutedText@; font-size: 12px; padding: 2px 8px; }
QLabel[variant="subsectionTitle"] { font-size: 13px; font-weight: 600; padding: 2px 8px; }
QPushButton, QToolButton {
    background-color: @surfaceAlt@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: 6px;
    padding: 6px 12px;
    min-height: 20px;
}
QPushButton:hover, QToolButton:hover { background-color: #243146; border-color: #46566F; }
QPushButton:pressed, QToolButton:pressed { background-color: @background@; }
QPushButton:focus, QToolButton:focus { border: 1px solid @focus@; }
QPushButton:disabled, QToolButton:disabled {
    background-color: @surface@;
    color: #64748B;
    border-color: @border@;
}
QPushButton[variant="primary"] {
    background-color: @primary@;
    color: #FFFFFF;
    border-color: @primary@;
    font-weight: 600;
}
QPushButton[variant="primary"]:hover { background-color: @primaryHover@; border-color: @primaryHover@; }
QPushButton[variant="primary"]:pressed { background-color: #1E40AF; }
QPushButton[variant="primary"]:disabled { background-color: @border@; color: @mutedText@; }
QPushButton[variant="danger"] { background-color: @dangerSurface@; color: @danger@; border-color: #7F3B46; }
QPushButton[variant="danger"]:hover { background-color: #3A232C; border-color: @danger@; }
QPushButton[variant="quiet"] { background: transparent; border-color: transparent; }
QPushButton[variant="quiet"]:hover { background-color: @surfaceAlt@; border-color: @border@; }
QPushButton[variant="mode"]:checked { background-color: @primarySurface@; color: @focus@; border-color: @primary@; }
QLineEdit, QTextEdit, QTextBrowser, QPlainTextEdit, QComboBox,
QSpinBox, QDoubleSpinBox, QDateEdit, QTimeEdit, QDateTimeEdit {
    background-color: @surface@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: 6px;
    padding: 6px 8px;
    selection-background-color: @primary@;
    selection-color: #FFFFFF;
}
QLineEdit:hover, QTextEdit:hover, QTextBrowser:hover, QPlainTextEdit:hover,
QComboBox:hover, QAbstractSpinBox:hover { border-color: #46566F; }
QLineEdit:focus, QTextEdit:focus, QTextBrowser:focus, QPlainTextEdit:focus,
QComboBox:focus, QAbstractSpinBox:focus { border: 1px solid @focus@; }
QLineEdit:disabled, QTextEdit:disabled, QTextBrowser:disabled,
QPlainTextEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled {
    background-color: @background@;
    color: #64748B;
}
QTextEdit[readOnly="true"], QTextBrowser { background-color: @surface@; }
QComboBox { min-height: 20px; padding-right: 28px; }
QComboBox::drop-down { border: none; width: 24px; }
QComboBox::down-arrow {
    width: 8px;
    height: 8px;
    border-left: 2px solid @mutedText@;
    border-bottom: 2px solid @mutedText@;
}
QComboBox QAbstractItemView {
    background-color: @surfaceAlt@;
    border: 1px solid @border@;
    selection-background-color: @primary@;
    selection-color: #FFFFFF;
    padding: 4px;
}
QAbstractItemView, QTableWidget, QTreeView, QTreeWidget, QListView, QListWidget {
    background-color: @surface@;
    alternate-background-color: @surfaceAlt@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: 6px;
    gridline-color: @border@;
    selection-background-color: @primary@;
    selection-color: #FFFFFF;
    outline: none;
}
QAbstractItemView::item { padding: 4px; }
QAbstractItemView::item:hover { background-color: #243146; }
QAbstractItemView::item:selected { background-color: @primary@; color: #FFFFFF; }
QAbstractItemView::item:disabled { color: #64748B; }
QHeaderView { background-color: @surfaceAlt@; border: none; }
QHeaderView::section {
    background-color: @surfaceAlt@;
    color: @mutedText@;
    border: none;
    border-bottom: 1px solid @border@;
    padding: 6px;
    font-weight: 600;
}
QTableCornerButton::section { background-color: @surfaceAlt@; border: none; }
QTabWidget::pane {
    background-color: @background@;
    border: 1px solid @border@;
    border-radius: 6px;
    top: -1px;
}
QTabBar::tab {
    background: transparent;
    color: @mutedText@;
    border: 1px solid transparent;
    border-radius: 6px;
    padding: 8px 14px;
    margin: 2px 2px 0 0;
}
QTabBar::tab:hover { color: @text@; background-color: @surfaceAlt@; }
QTabBar::tab:selected {
    color: @text@;
    background-color: @surfaceAlt@;
    border-color: @border@;
    border-bottom-color: @primary@;
}
QTabBar::tab:disabled { color: #64748B; }
QScrollArea { background-color: @background@; border: none; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar::handle:vertical { background: @border@; min-height: 24px; border-radius: 4px; }
QScrollBar::handle:vertical:hover { background: #46566F; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle:horizontal { background: @border@; min-width: 24px; border-radius: 4px; }
QScrollBar::handle:horizontal:hover { background: #46566F; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QSplitter::handle { background-color: @border@; }
QSplitter::handle:hover { background-color: @primary@; }
QToolTip {
    background-color: @surfaceAlt@;
    color: @text@;
    border: 1px solid @border@;
    border-radius: 4px;
    padding: 6px 8px;
}
QGroupBox {
    background-color: @surface@;
    border: 1px solid @border@;
    border-radius: 8px;
    margin-top: 18px;
    padding: 12px 8px 8px 8px;
    font-weight: 500;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 10px;
    top: 3px;
    padding: 0 4px;
    color: @text@;
    background: transparent;
}
QGroupBox[variant="stackCard"]::title { color: @focus@; }
QGroupBox[variant="heapCard"] { background-color: @warningSurface@; border-color: #6B5426; }
QGroupBox[variant="heapCard"]::title { color: @warning@; }
QGroupBox[variant="classCard"] { background-color: @successSurface@; border-color: #285946; }
QGroupBox[variant="classCard"]::title { color: @success@; }
QCheckBox, QRadioButton { background: transparent; spacing: 8px; }
QCheckBox::indicator, QRadioButton::indicator { width: 16px; height: 16px; }
QCheckBox::indicator {
    background-color: @surface@;
    border: 1px solid @border@;
    border-radius: 4px;
}
QCheckBox::indicator:hover { border-color: @focus@; }
QCheckBox::indicator:checked { background-color: @primary@; border-color: @primary@; }
QSlider::groove:horizontal { height: 4px; background: @border@; border-radius: 2px; }
QSlider::sub-page:horizontal { background: @primary@; border-radius: 2px; }
QSlider::handle:horizontal {
    background: @focus@;
    width: 16px;
    height: 16px;
    margin: -6px 0;
    border-radius: 8px;
}
QSlider::handle:horizontal:hover { background: #BFDBFE; }
QSlider::handle:horizontal:disabled { background: #64748B; }
QProgressBar {
    background-color: @surface@;
    border: 1px solid @border@;
    border-radius: 6px;
    text-align: center;
}
QProgressBar::chunk { background-color: @primary@; border-radius: 5px; }
QWidget#aiSidebar, QWidget#memoryPanel {
    background-color: @background@;
    border-left: 1px solid @border@;
}
QWidget#aiHeader, QWidget#inputCard { background-color: @surface@; }
QWidget#aiHeader { border-bottom: 1px solid @border@; }
QWidget#inputCard { border-top: 1px solid @border@; }
QWidget#memoryContent { background-color: @background@; }
QLabel#eventLabel {
    background-color: @warningSurface@;
    color: @warning@;
    border: 1px solid #6B5426;
    border-radius: 6px;
    padding: 6px 12px;
    font-weight: 600;
}
QLabel#functionLabel {
    background-color: @primarySurface@;
    color: @focus@;
    border: 1px solid @primary@;
    border-radius: 6px;
    padding: 6px 12px;
    font-weight: 600;
}
QLabel#diagnosticBanner {
    background-color: @dangerSurface@;
    color: @danger@;
    border: 1px solid #7F3B46;
    border-radius: 6px;
    padding: 8px 12px;
}
QLabel#sceneNotice {
    background-color: @warningSurface@;
    color: @warning@;
    border: 1px solid #6B5426;
    border-radius: 6px;
    padding: 6px 8px;
    font-size: 12px;
}
QLabel#canvasEmptyHint { color: #64748B; font-size: 14px; }
QWidget#searchPopup { background-color: @surface@; border: 1px solid @border@; border-radius: 6px; }
)");

    const QList<QPair<QString, QColor>> roles = {
        {QStringLiteral("@background@"), background()},
        {QStringLiteral("@surface@"), surface()},
        {QStringLiteral("@surfaceAlt@"), surfaceAlt()},
        {QStringLiteral("@border@"), border()},
        {QStringLiteral("@text@"), text()},
        {QStringLiteral("@mutedText@"), mutedText()},
        {QStringLiteral("@primary@"), primary()},
        {QStringLiteral("@primaryHover@"), primaryHover()},
        {QStringLiteral("@focus@"), focus()},
        {QStringLiteral("@danger@"), danger()},
        {QStringLiteral("@warning@"), warning()},
        {QStringLiteral("@success@"), success()},
        {QStringLiteral("@dangerSurface@"), dangerSurface()},
        {QStringLiteral("@warningSurface@"), warningSurface()},
        {QStringLiteral("@primarySurface@"), primarySurface()},
        {QStringLiteral("@successSurface@"), successSurface()}
    };
    for (const auto &role : roles) css.replace(role.first, role.second.name());
    return css;
}

}  // namespace

void install(QApplication &app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setFont(QFontDatabase::systemFont(QFontDatabase::GeneralFont));
    app.setPalette(palette());
    app.setStyleSheet(styleSheet());
}

bool reducedMotion()
{
    if (qEnvironmentVariable("DS_REDUCE_MOTION") == QLatin1String("1")) return true;
#ifdef Q_OS_WIN
    BOOL enabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0)) return !enabled;
#endif
    return false;
}

QString darkRichText(const QString &html)
{
    QString out = html;
    const QList<QPair<QString, QString>> replacements = {
        {QStringLiteral("#F0F0F0"), surfaceAlt().name()},
        {QStringLiteral("#E0E0E0"), QStringLiteral("#253146")},
        {QStringLiteral("#FFFFFF"), surface().name()},
        {QStringLiteral("#CCC"), border().name()},
        {QStringLiteral("#666"), mutedText().name()},
        {QStringLiteral("color:red"), QStringLiteral("color:") + danger().name()}
    };
    for (const auto &replacement : replacements)
        out.replace(replacement.first, replacement.second, Qt::CaseInsensitive);
    out.replace(QStringLiteral("<body style='"),
                QStringLiteral("<body style='color:%1; background-color:%2; ")
                    .arg(text().name(), surface().name()));
    return out;
}

}  // namespace Theme
