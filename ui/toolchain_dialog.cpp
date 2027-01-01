#include "toolchain_dialog.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

ToolchainDialog::ToolchainDialog(const ToolchainConfig &cfg, QWidget *parent)
    : QDialog(parent), m_cfg(cfg)
{
    setWindowTitle(QString::fromUtf8("工具链与 AI 设置"));
    setMinimumWidth(560);

    QVBoxLayout *outer = new QVBoxLayout(this);

    QGroupBox *toolBox = new QGroupBox(QString::fromUtf8("外部工具链（留空则自动探测）"));
    QFormLayout *toolForm = new QFormLayout(toolBox);
    m_gxx = pathField(QString::fromUtf8("g++ 编译器"), cfg.gxx, &ToolchainDialog::browseGxx);
    m_gdb = pathField(QString::fromUtf8("gdb 调试器"), cfg.gdb, &ToolchainDialog::browseGdb);
    m_python = pathField(QString::fromUtf8("python 解释器"), cfg.python, &ToolchainDialog::browsePython);
    toolForm->addRow(QString::fromUtf8("g++"), m_gxx->parentWidget());
    toolForm->addRow(QString::fromUtf8("gdb"), m_gdb->parentWidget());
    toolForm->addRow(QString::fromUtf8("python"), m_python->parentWidget());

    m_detectButton = new QPushButton(QString::fromUtf8("重新探测"));
    m_detectButton->setAutoDefault(false);
    m_detectButton->setAccessibleName(QString::fromUtf8("重新探测外部工具链"));
    connect(m_detectButton, &QPushButton::clicked, this, &ToolchainDialog::redetect);
    toolForm->addRow(QString(), m_detectButton);

    m_availability = new QLabel();
    m_availability->setWordWrap(true);
    m_availability->setProperty("variant", "secondaryText");
    m_availability->setAccessibleName(QString::fromUtf8("工具链探测结果"));
    toolForm->addRow(QString(), m_availability);
    outer->addWidget(toolBox);

    QGroupBox *aiBox = new QGroupBox(QString::fromUtf8("AI 答疑（使用你自己的 API Key）"));
    QFormLayout *aiForm = new QFormLayout(aiBox);
    m_apiKey = new QLineEdit(QString::fromStdString(cfg.apiKey));
    m_apiKey->setEchoMode(QLineEdit::Password);
    m_apiKey->setAccessibleName(QString::fromUtf8("AI API Key"));
    m_apiKey->setPlaceholderText(QString::fromUtf8("也可用环境变量 DS_API_KEY 提供"));
    m_apiEndpoint = new QLineEdit(QString::fromStdString(cfg.apiEndpoint));
    m_apiEndpoint->setAccessibleName(QString::fromUtf8("AI API 端点"));
    m_apiModel = new QLineEdit(QString::fromStdString(cfg.apiModel));
    m_apiModel->setAccessibleName(QString::fromUtf8("AI 模型"));
    aiForm->addRow(QString::fromUtf8("API Key"), m_apiKey);
    aiForm->addRow(QString::fromUtf8("端点"), m_apiEndpoint);
    aiForm->addRow(QString::fromUtf8("模型"), m_apiModel);

    QLabel *keyNote = new QLabel(QString::fromUtf8(
        "密钥只写入本仓库的 config.local.json（已在 .gitignore 中），不会提交。"
        "未配置密钥时 AI 侧栏使用离线规则式讲解。"));
    keyNote->setWordWrap(true);
    keyNote->setProperty("variant", "secondaryText");
    aiForm->addRow(QString(), keyNote);
    outer->addWidget(aiBox);

    QDialogButtonBox *buttons =
        new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(QString::fromUtf8("保存"));
    buttons->button(QDialogButtonBox::Save)->setProperty("variant", "primary");
    buttons->button(QDialogButtonBox::Save)->setDefault(true);
    buttons->button(QDialogButtonBox::Cancel)->setText(QString::fromUtf8("取消"));
    connect(buttons, &QDialogButtonBox::accepted, this, &ToolchainDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);

    refreshAvailability();
}

QLineEdit *ToolchainDialog::pathField(const QString &label, const std::string &value,
                                      void (ToolchainDialog::*browse)())
{
    QWidget *row = new QWidget(this);
    QHBoxLayout *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    QLineEdit *edit = new QLineEdit(QString::fromStdString(value), row);
    edit->setPlaceholderText(QString::fromUtf8("自动探测"));
    edit->setAccessibleName(label);
    QPushButton *button = new QPushButton(QString::fromUtf8("浏览…"), row);
    button->setAutoDefault(false);
    button->setToolTip(label);
    connect(button, &QPushButton::clicked, this, browse);
    layout->addWidget(edit, 1);
    layout->addWidget(button);
    return edit;
}

void ToolchainDialog::browseGxx()
{
    const QString path = QFileDialog::getOpenFileName(this, QString::fromUtf8("选择 g++ 可执行文件"));
    if (!path.isEmpty()) m_gxx->setText(path);
}

void ToolchainDialog::browseGdb()
{
    const QString path = QFileDialog::getOpenFileName(this, QString::fromUtf8("选择 gdb 可执行文件"));
    if (!path.isEmpty()) m_gdb->setText(path);
}

void ToolchainDialog::browsePython()
{
    const QString path = QFileDialog::getOpenFileName(this, QString::fromUtf8("选择 python 可执行文件"));
    if (!path.isEmpty()) m_python->setText(path);
}

void ToolchainDialog::pullFields()
{
    m_cfg.gxx = m_gxx->text().trimmed().toStdString();
    m_cfg.gdb = m_gdb->text().trimmed().toStdString();
    m_cfg.python = m_python->text().trimmed().toStdString();
    m_cfg.apiKey = m_apiKey->text().trimmed().toStdString();
    const QString endpoint = m_apiEndpoint->text().trimmed();
    if (!endpoint.isEmpty()) m_cfg.apiEndpoint = endpoint.toStdString();
    const QString model = m_apiModel->text().trimmed();
    if (!model.isEmpty()) m_cfg.apiModel = model.toStdString();
}

void ToolchainDialog::pushFields()
{
    m_gxx->setText(QString::fromStdString(m_cfg.gxx));
    m_gdb->setText(QString::fromStdString(m_cfg.gdb));
    m_python->setText(QString::fromStdString(m_cfg.python));
}

void ToolchainDialog::redetect()
{
    m_detectButton->setEnabled(false);
    m_availability->setText(QString::fromUtf8("正在重新探测工具链…"));
    QCoreApplication::processEvents();
    pullFields();
    // Reload honours the paths just typed, then falls back to env / PATH / known dirs.
    m_cfg = ToolchainConfig::load(m_cfg.repoRoot);
    pushFields();
    refreshAvailability();
    m_availability->setText(QString::fromUtf8("探测完成\n") + m_availability->text());
    m_detectButton->setEnabled(true);
}

void ToolchainDialog::refreshAvailability()
{
    const BackendAvailability a = probeAvailability(m_cfg);
    QString text = QString::fromUtf8("C++ (g++ + GDB)：%1\nPython (settrace)：%2\n"
                                     "内置解释器 / 黄金回放：始终可用")
                       .arg(a.gdbCpp ? QString::fromUtf8("可用")
                                     : QString::fromUtf8("不可用 — ") + QString::fromStdString(a.gdbWhy))
                       .arg(a.pythonTracer ? QString::fromUtf8("可用")
                                           : QString::fromUtf8("不可用 — ") + QString::fromStdString(a.pythonWhy));
    m_availability->setText(text);
}

void ToolchainDialog::accept()
{
    const std::pair<QLineEdit *, QString> paths[] = {
        {m_gxx, QString::fromUtf8("g++")},
        {m_gdb, QString::fromUtf8("gdb")},
        {m_python, QString::fromUtf8("python")},
    };
    for (const auto &[edit, label] : paths) {
        const QString path = edit->text().trimmed();
        if (path.isEmpty() || (!path.contains(u'/') && !path.contains(u'\\')) ||
            QFileInfo(path).isFile())
            continue;
        QMessageBox::warning(this, QString::fromUtf8("无法保存"),
            QString::fromUtf8("%1 路径不存在，请选择有效文件或留空自动探测。").arg(label));
        edit->setFocus();
        edit->selectAll();
        return;
    }

    pullFields();
    if (!m_cfg.saveLocal()) {
        QMessageBox::warning(this, QString::fromUtf8("保存失败"),
                             QString::fromUtf8("无法写入 %1")
                                 .arg(QString::fromStdString(m_cfg.configPath())));
        return;
    }
    m_cfg = ToolchainConfig::load(m_cfg.repoRoot);
    QDialog::accept();
}