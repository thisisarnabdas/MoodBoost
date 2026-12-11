// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/SecureBuffer.h"

#include <QAction>
#include <QEvent>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QString>
#include <QWidget>

namespace moodboost {

/// Secure passphrase input (§2.2): QLineEdit in Password mode with an eye-icon QAction toggle.
/// On `extractPassphraseAndReset()`, extracts UTF-8 bytes into `SecureByteBuffer` and destroys & recreates
/// the underlying `QLineEdit` so Qt's internal undo buffer is dropped immediately.
class PassphraseInputWidget : public QWidget {
    Q_OBJECT

public:
    explicit PassphraseInputWidget(const QString& placeholder = QString(), QWidget* parent = nullptr);

    QString currentText() const;
    bool isEmpty() const;
    void setPlaceholderText(const QString& text);
    void setFocusToInput();

    /// Copies UTF-8 bytes into locked memory and destroys/recreates the QLineEdit widget (§2.2).
    SecureByteBuffer extractPassphraseAndReset();

    /// Clears and destroys/recreates the QLineEdit without returning bytes.
    void resetAndScrub();

signals:
    void textChanged(const QString& text);
    void returnPressed();

protected:
    void changeEvent(QEvent* event) override;

private:
    void rebuildLineEdit();
    void updateToggleIcon();

    QHBoxLayout* m_layout = nullptr;
    QLineEdit* m_lineEdit = nullptr;
    QAction* m_toggleAction = nullptr;
    QString m_placeholder;
    bool m_revealed = false;
};

} // namespace moodboost
