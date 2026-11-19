#ifndef __PFX_PARSER_WIDGET_H__
#define __PFX_PARSER_WIDGET_H__

#include <QWidget>

#include "core/pfx_parser_types.h"

class QLabel;
class QLineEdit;
class QCheckBox;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

/**
 * @brief PFX/P12 解析结果展示界面
 */
class PfxParserWidget
    : public QWidget
{
    Q_OBJECT

public:
    explicit PfxParserWidget(QWidget* parent = nullptr);

    QString pfxData() const;
    void    setPfxData(const QString& text);
    QString password() const;
    int     selectedCertificateIndex() const;
    int     selectedPrivateKeyIndex() const;

    void showResult(const core::PfxParseResult& result);
    void showActionMessage(const QString& message, bool success);
    void clearResult();
    void setFileLabel(const QString& filePath);

signals:
    void openFileRequested();
    void parseRequested();
    void exportSelectedCertificateRequested();
    void exportAllCertificatesRequested();
    void exportSelectedPrivateKeyRequested();

private:
    void createLayout();
    QWidget* createCertificateTab();
    QWidget* createPrivateKeyTab();
    void updateCertificateTable(const core::PfxParseResult& result);
    void updatePrivateKeyTable(const core::PfxParseResult& result);
    void updateCertificatePreview();
    void updatePrivateKeyPreview();
    void updateNotes(const core::PfxParseResult& result);
    void updateSummary(const core::PfxParseResult& result);
    void updateTableColumnWidths();
    void setExportButtonsEnabled(bool certificatesEnabled, bool privateKeysEnabled);

private:
    QLineEdit*      m_passwordEdit;
    QCheckBox*      m_showPasswordBox;
    QPlainTextEdit* m_pfxEdit;
    QLabel*         m_fileLabel;
    QLabel*         m_statusLabel;
    QLabel*         m_summaryLabel;
    QTabWidget*     m_resultTabs;

    QTableWidget*   m_certificateTable;
    QPlainTextEdit* m_certificatePreview;
    QTableWidget*   m_privateKeyTable;
    QPlainTextEdit* m_privateKeyPreview;
    QPlainTextEdit* m_notesEdit;

    QPushButton* m_openFileButton;
    QPushButton* m_parseButton;
    QPushButton* m_clearButton;
    QPushButton* m_exportCertificateButton;
    QPushButton* m_exportAllCertificatesButton;
    QPushButton* m_exportPrivateKeyButton;

    core::PfxParseResult m_lastResult;
};

#endif
