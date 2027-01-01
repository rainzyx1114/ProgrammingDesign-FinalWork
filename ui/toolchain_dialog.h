#ifndef TOOLCHAIN_DIALOG_H
#define TOOLCHAIN_DIALOG_H

// One dialog for both kinds of configuration: where the external tools live and
// how to reach the AI endpoint. Saving writes config.local.json, which is
// gitignored, so no credential ever lands in the repository.

#include <QDialog>
#include <string>

#include "toolchain_config.h"

class QLineEdit;
class QLabel;
class QPushButton;

class ToolchainDialog : public QDialog {
    Q_OBJECT
public:
    ToolchainDialog(const ToolchainConfig &cfg, QWidget *parent = nullptr);

    ToolchainConfig config() const { return m_cfg; }

private slots:
    void browseGxx();
    void browseGdb();
    void browsePython();
    void redetect();
    void accept() override;

private:
    void pullFields();
    void pushFields();
    void refreshAvailability();
    QLineEdit *pathField(const QString &label, const std::string &value,
                         void (ToolchainDialog::*browse)());

    ToolchainConfig m_cfg;
    QLineEdit *m_gxx = nullptr;
    QLineEdit *m_gdb = nullptr;
    QLineEdit *m_python = nullptr;
    QLineEdit *m_apiKey = nullptr;
    QLineEdit *m_apiEndpoint = nullptr;
    QLineEdit *m_apiModel = nullptr;
    QLabel *m_availability = nullptr;
    QPushButton *m_detectButton = nullptr;
};

#endif  // TOOLCHAIN_DIALOG_H