#include "pfx_parser_widget.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QStringList>
#include <QTableWidgetItem>
#include <QTextOption>
#include <QVBoxLayout>

namespace
{
constexpr int kCertificateColumnCount = 7;
constexpr int kPrivateKeyColumnCount  = 6;
constexpr int kIndexColumnWidth       = 60;
constexpr int kSerialColumnWidth      = 200;

QString toQString(const std::string& text)
{
    return QString::fromUtf8(text.c_str());
}
}

PfxParserWidget::PfxParserWidget(QWidget* parent)
    : QWidget(parent)
    , m_passwordEdit(nullptr)
    , m_showPasswordBox(nullptr)
    , m_pfxEdit(nullptr)
    , m_fileLabel(nullptr)
    , m_statusLabel(nullptr)
    , m_summaryLabel(nullptr)
    , m_resultTabs(nullptr)
    , m_certificateTable(nullptr)
    , m_certificatePreview(nullptr)
    , m_privateKeyTable(nullptr)
    , m_privateKeyPreview(nullptr)
    , m_notesEdit(nullptr)
    , m_openFileButton(nullptr)
    , m_parseButton(nullptr)
    , m_clearButton(nullptr)
    , m_exportCertificateButton(nullptr)
    , m_exportAllCertificatesButton(nullptr)
    , m_exportPrivateKeyButton(nullptr)
{
    createLayout();
}

QString PfxParserWidget::pfxData() const
{
    return m_pfxEdit->toPlainText();
}

void PfxParserWidget::setPfxData(const QString& text)
{
    m_pfxEdit->setPlainText(text);
}

QString PfxParserWidget::password() const
{
    return m_passwordEdit->text();
}

int PfxParserWidget::selectedCertificateIndex() const
{
    return m_certificateTable->currentRow();
}

int PfxParserWidget::selectedPrivateKeyIndex() const
{
    return m_privateKeyTable->currentRow();
}

void PfxParserWidget::setFileLabel(const QString& filePath)
{
    m_fileLabel->setText(filePath.isEmpty() ? tr("未选择文件") : tr("文件：%1").arg(filePath));
}

void PfxParserWidget::showResult(const core::PfxParseResult& result)
{
    m_lastResult = result;
    showActionMessage(toQString(result.message), result.success);

    if (!result.success)
    {
        m_summaryLabel->setText(tr("解析失败，未获取到证书或私钥"));
        m_certificateTable->setRowCount(0);
        m_privateKeyTable->setRowCount(0);
        m_certificatePreview->clear();
        m_privateKeyPreview->clear();
        updateNotes(result);
        setExportButtonsEnabled(false, false);
        return;
    }

    updateSummary(result);
    updateCertificateTable(result);
    updatePrivateKeyTable(result);
    updateNotes(result);
    setExportButtonsEnabled(!result.certificates.empty(), !result.privateKeys.empty());
}

void PfxParserWidget::showActionMessage(const QString& message, const bool success)
{
    m_statusLabel->setText(message);
    m_statusLabel->setStyleSheet(success ? QStringLiteral("QLabel { color: #1b7f3a; font-weight: 600; }")
                                         : QStringLiteral("QLabel { color: #b42318; font-weight: 600; }"));
}

void PfxParserWidget::clearResult()
{
    m_lastResult = {};
    m_statusLabel->setText(tr("尚未开始解析"));
    m_statusLabel->setStyleSheet(QStringLiteral("QLabel { color: #344054; font-weight: 600; }"));
    m_summaryLabel->setText(tr("请选择 pfx/p12 文件（或粘贴 Base64 内容），输入密码后点击“解析 PFX”。"));
    m_certificateTable->setRowCount(0);
    m_privateKeyTable->setRowCount(0);
    m_certificatePreview->setPlainText(tr("解析成功后，这里会显示选中证书的 PEM 内容。"));
    m_privateKeyPreview->setPlainText(tr("解析成功后，这里会显示选中私钥（PKCS#8）的 PEM 内容。"));
    m_notesEdit->clear();
    setExportButtonsEnabled(false, false);
}

void PfxParserWidget::createLayout()
{
    auto* rootLayout = new QVBoxLayout(this);

    auto* fileRow    = new QHBoxLayout();
    auto* inputLabel = new QLabel(tr("pfx / p12 内容（Base64/PEM 或由文件载入）"), this);
    m_fileLabel      = new QLabel(tr("未选择文件"), this);
    m_openFileButton = new QPushButton(tr("选择 pfx/p12 文件"), this);
    m_clearButton    = new QPushButton(tr("清空"), this);

    m_fileLabel->setStyleSheet(QStringLiteral("QLabel { color: #475467; }"));
    fileRow->addWidget(m_openFileButton);
    fileRow->addWidget(m_fileLabel, 1);
    fileRow->addWidget(m_clearButton);

    m_pfxEdit = new QPlainTextEdit(this);
    m_pfxEdit->setPlaceholderText(tr("Base64 编码的 pfx/p12 内容，或 PEM 包裹的 PKCS#12 数据"));
    m_pfxEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_pfxEdit->setWordWrapMode(QTextOption::WrapAnywhere);
    m_pfxEdit->setMinimumHeight(120);

    auto* passwordRow = new QHBoxLayout();
    auto* passwordLabel = new QLabel(tr("密码"), this);
    m_passwordEdit      = new QLineEdit(this);
    m_showPasswordBox   = new QCheckBox(tr("显示密码"), this);
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_passwordEdit->setPlaceholderText(tr("pfx/p12 的保护密码，无密码时留空"));
    passwordRow->addWidget(passwordLabel);
    passwordRow->addWidget(m_passwordEdit, 1);
    passwordRow->addWidget(m_showPasswordBox);

    auto* actionRow      = new QHBoxLayout();
    m_parseButton        = new QPushButton(tr("解析 PFX"), this);
    m_exportCertificateButton    = new QPushButton(tr("导出选中证书"), this);
    m_exportAllCertificatesButton = new QPushButton(tr("导出全部证书"), this);
    m_exportPrivateKeyButton     = new QPushButton(tr("导出选中私钥"), this);
    actionRow->addWidget(m_parseButton);
    actionRow->addStretch();
    actionRow->addWidget(m_exportCertificateButton);
    actionRow->addWidget(m_exportAllCertificatesButton);
    actionRow->addWidget(m_exportPrivateKeyButton);

    m_statusLabel  = new QLabel(this);
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setWordWrap(true);
    m_summaryLabel->setStyleSheet(QStringLiteral("QLabel { color: #344054; }"));

    m_resultTabs = new QTabWidget(this);
    m_resultTabs->addTab(createCertificateTab(), tr("证书"));
    m_resultTabs->addTab(createPrivateKeyTab(), tr("私钥"));

    auto* notesLabel = new QLabel(tr("解析信息"), this);
    m_notesEdit      = new QPlainTextEdit(this);
    m_notesEdit->setReadOnly(true);
    m_notesEdit->setMinimumHeight(70);
    m_notesEdit->setMaximumHeight(110);

    rootLayout->addWidget(inputLabel);
    rootLayout->addLayout(fileRow);
    rootLayout->addWidget(m_pfxEdit);
    rootLayout->addLayout(passwordRow);
    rootLayout->addLayout(actionRow);
    rootLayout->addWidget(m_statusLabel);
    rootLayout->addWidget(m_summaryLabel);
    rootLayout->addWidget(m_resultTabs, 1);
    rootLayout->addWidget(notesLabel);
    rootLayout->addWidget(m_notesEdit);

    clearResult();
    updateTableColumnWidths();

    connect(m_openFileButton, &QPushButton::clicked, this, &PfxParserWidget::openFileRequested);
    connect(m_parseButton, &QPushButton::clicked, this, &PfxParserWidget::parseRequested);
    connect(m_exportCertificateButton, &QPushButton::clicked, this, &PfxParserWidget::exportSelectedCertificateRequested);
    connect(m_exportAllCertificatesButton, &QPushButton::clicked, this, &PfxParserWidget::exportAllCertificatesRequested);
    connect(m_exportPrivateKeyButton, &QPushButton::clicked, this, &PfxParserWidget::exportSelectedPrivateKeyRequested);
    connect(m_certificateTable, &QTableWidget::itemSelectionChanged, this, &PfxParserWidget::updateCertificatePreview);
    connect(m_privateKeyTable, &QTableWidget::itemSelectionChanged, this, &PfxParserWidget::updatePrivateKeyPreview);
    connect(m_clearButton, &QPushButton::clicked, this, [this]() {
        m_pfxEdit->clear();
        m_passwordEdit->clear();
        setFileLabel(QString());
        clearResult();
    });
    connect(m_showPasswordBox, &QCheckBox::toggled, this, [this](const bool checked) {
        m_passwordEdit->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
    });
}

QWidget* PfxParserWidget::createCertificateTab()
{
    auto* tab            = new QWidget(this);
    auto* tabLayout      = new QVBoxLayout(tab);
    auto* tableLabel     = new QLabel(tr("证书列表"), tab);
    auto* previewLabel   = new QLabel(tr("PEM 预览"), tab);

    m_certificateTable   = new QTableWidget(0, kCertificateColumnCount, tab);
    m_certificatePreview = new QPlainTextEdit(tab);

    m_certificateTable->setHorizontalHeaderLabels(
        {tr("序号"), tr("Subject"), tr("Issuer"), tr("Serial"), tr("有效期"), tr("私钥"), tr("FriendlyName")});
    m_certificateTable->verticalHeader()->setVisible(false);
    m_certificateTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_certificateTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_certificateTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_certificateTable->setAlternatingRowColors(true);
    m_certificateTable->horizontalHeader()->setStretchLastSection(true);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Fixed);
    m_certificateTable->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    m_certificateTable->setMinimumHeight(150);

    m_certificatePreview->setReadOnly(true);
    m_certificatePreview->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_certificatePreview->setWordWrapMode(QTextOption::WrapAnywhere);
    m_certificatePreview->setMinimumHeight(160);

    tabLayout->addWidget(tableLabel);
    tabLayout->addWidget(m_certificateTable, 2);
    tabLayout->addWidget(previewLabel);
    tabLayout->addWidget(m_certificatePreview, 2);
    return tab;
}

QWidget* PfxParserWidget::createPrivateKeyTab()
{
    auto* tab          = new QWidget(this);
    auto* tabLayout    = new QVBoxLayout(tab);
    auto* tableLabel   = new QLabel(tr("私钥列表"), tab);
    auto* previewLabel = new QLabel(tr("PKCS#8 PEM 预览（未加密）"), tab);

    m_privateKeyTable   = new QTableWidget(0, kPrivateKeyColumnCount, tab);
    m_privateKeyPreview = new QPlainTextEdit(tab);

    m_privateKeyTable->setHorizontalHeaderLabels(
        {tr("序号"), tr("算法"), tr("密钥位数"), tr("保护算法"), tr("LocalKeyId"), tr("FriendlyName")});
    m_privateKeyTable->verticalHeader()->setVisible(false);
    m_privateKeyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_privateKeyTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_privateKeyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_privateKeyTable->setAlternatingRowColors(true);
    m_privateKeyTable->horizontalHeader()->setStretchLastSection(true);
    m_privateKeyTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_privateKeyTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_privateKeyTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_privateKeyTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_privateKeyTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_privateKeyTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_privateKeyTable->setMinimumHeight(150);

    m_privateKeyPreview->setReadOnly(true);
    m_privateKeyPreview->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_privateKeyPreview->setWordWrapMode(QTextOption::WrapAnywhere);
    m_privateKeyPreview->setMinimumHeight(160);

    tabLayout->addWidget(tableLabel);
    tabLayout->addWidget(m_privateKeyTable, 2);
    tabLayout->addWidget(previewLabel);
    tabLayout->addWidget(m_privateKeyPreview, 2);
    return tab;
}

void PfxParserWidget::updateSummary(const core::PfxParseResult& result)
{
    QStringList parts;
    parts << tr("PFX 版本：%1").arg(static_cast<qlonglong>(result.pfxVersion));
    parts << tr("文件大小：%1 字节").arg(static_cast<qulonglong>(result.parsedBytes));
    parts << tr("证书：%1 张").arg(static_cast<qulonglong>(result.certificates.size()));
    parts << tr("私钥：%1 个").arg(static_cast<qulonglong>(result.privateKeys.size()));

    if (result.hasMac)
    {
        const QString macState = result.macVerified ? tr("校验通过") : tr("未通过/未校验");
        parts << tr("MAC：%1（%2，迭代 %3）")
                     .arg(toQString(result.macAlgorithm))
                     .arg(macState)
                     .arg(static_cast<qlonglong>(result.macIterations));
    }
    else
    {
        parts << tr("MAC：文件未包含");
    }

    parts << tr("未加密内容：%1 / 加密内容：%2")
                 .arg(static_cast<qulonglong>(result.safeContentsCount - result.encryptedContentsCount))
                 .arg(static_cast<qulonglong>(result.encryptedContentsCount));

    m_summaryLabel->setText(parts.join(QStringLiteral("    |    ")));
}

void PfxParserWidget::updateCertificateTable(const core::PfxParseResult& result)
{
    m_certificateTable->setRowCount(static_cast<int>(result.certificates.size()));
    for (int row = 0; row < m_certificateTable->rowCount(); ++row)
    {
        const core::PfxCertificateInfo& certificate = result.certificates[static_cast<std::size_t>(row)];

        auto* indexItem = new QTableWidgetItem(QString::number(static_cast<qulonglong>(certificate.index + 1U)));
        auto* subjectItem =
            new QTableWidgetItem(toQString(certificate.subject).isEmpty() ? tr("(空)") : toQString(certificate.subject));
        auto* issuerItem = new QTableWidgetItem(toQString(certificate.issuer));
        auto* serialItem = new QTableWidgetItem(toQString(certificate.serialNumber));
        auto* validityItem = new QTableWidgetItem(
            QStringLiteral("%1 ~ %2").arg(toQString(certificate.notBefore)).arg(toQString(certificate.notAfter)));
        auto* keyItem = new QTableWidgetItem(certificate.hasMatchedPrivateKey ? tr("是") : tr("否"));
        auto* friendlyNameItem = new QTableWidgetItem(toQString(certificate.friendlyName));

        subjectItem->setData(Qt::UserRole, toQString(certificate.pem));
        subjectItem->setToolTip(tr("SHA1 指纹：%1\n签名算法：%2\n公钥算法：%3\nLocalKeyId：%4")
                                    .arg(toQString(certificate.fingerprintSha1))
                                    .arg(toQString(certificate.signatureAlgorithm))
                                    .arg(toQString(certificate.publicKeyAlgorithm))
                                    .arg(toQString(certificate.localKeyId)));

        m_certificateTable->setItem(row, 0, indexItem);
        m_certificateTable->setItem(row, 1, subjectItem);
        m_certificateTable->setItem(row, 2, issuerItem);
        m_certificateTable->setItem(row, 3, serialItem);
        m_certificateTable->setItem(row, 4, validityItem);
        m_certificateTable->setItem(row, 5, keyItem);
        m_certificateTable->setItem(row, 6, friendlyNameItem);
    }

    if (m_certificateTable->rowCount() > 0)
    {
        m_certificateTable->selectRow(0);
    }
    else
    {
        m_certificatePreview->clear();
    }
    updateTableColumnWidths();
}

void PfxParserWidget::updatePrivateKeyTable(const core::PfxParseResult& result)
{
    m_privateKeyTable->setRowCount(static_cast<int>(result.privateKeys.size()));
    for (int row = 0; row < m_privateKeyTable->rowCount(); ++row)
    {
        const core::PfxPrivateKeyInfo& privateKey = result.privateKeys[static_cast<std::size_t>(row)];

        auto* indexItem = new QTableWidgetItem(QString::number(static_cast<qulonglong>(privateKey.index + 1U)));
        auto* algorithmItem = new QTableWidgetItem(toQString(privateKey.algorithm));
        auto* bitsItem = new QTableWidgetItem(privateKey.keyBits == 0U
                                                  ? QStringLiteral("-")
                                                  : QString::number(static_cast<qulonglong>(privateKey.keyBits)));
        auto* protectionItem = new QTableWidgetItem(toQString(privateKey.protectionAlgorithm));
        auto* localKeyIdItem = new QTableWidgetItem(toQString(privateKey.localKeyId));
        auto* friendlyNameItem = new QTableWidgetItem(toQString(privateKey.friendlyName));

        algorithmItem->setData(Qt::UserRole, toQString(privateKey.pem));
        algorithmItem->setToolTip(tr("算法 OID：%1").arg(toQString(privateKey.algorithmOid)));

        m_privateKeyTable->setItem(row, 0, indexItem);
        m_privateKeyTable->setItem(row, 1, algorithmItem);
        m_privateKeyTable->setItem(row, 2, bitsItem);
        m_privateKeyTable->setItem(row, 3, protectionItem);
        m_privateKeyTable->setItem(row, 4, localKeyIdItem);
        m_privateKeyTable->setItem(row, 5, friendlyNameItem);
    }

    if (m_privateKeyTable->rowCount() > 0)
    {
        m_privateKeyTable->selectRow(0);
    }
    else
    {
        m_privateKeyPreview->clear();
    }
}

void PfxParserWidget::updateCertificatePreview()
{
    const int row = m_certificateTable->currentRow();
    if (row < 0)
    {
        m_certificatePreview->clear();
        return;
    }

    QTableWidgetItem* subjectItem = m_certificateTable->item(row, 1);
    if (subjectItem == nullptr)
    {
        m_certificatePreview->clear();
        return;
    }
    m_certificatePreview->setPlainText(subjectItem->data(Qt::UserRole).toString());
}

void PfxParserWidget::updatePrivateKeyPreview()
{
    const int row = m_privateKeyTable->currentRow();
    if (row < 0)
    {
        m_privateKeyPreview->clear();
        return;
    }

    QTableWidgetItem* algorithmItem = m_privateKeyTable->item(row, 1);
    if (algorithmItem == nullptr)
    {
        m_privateKeyPreview->clear();
        return;
    }
    m_privateKeyPreview->setPlainText(algorithmItem->data(Qt::UserRole).toString());
}

void PfxParserWidget::updateNotes(const core::PfxParseResult& result)
{
    QStringList notes;
    if (!result.macDetail.empty())
    {
        notes << toQString(result.macDetail);
    }
    if (!result.macSalt.empty())
    {
        notes << tr("MAC Salt：%1").arg(toQString(result.macSalt));
    }
    for (const std::string& note : result.notes)
    {
        notes << toQString(note);
    }

    m_notesEdit->setPlainText(notes.join(QStringLiteral("\n")));
}

void PfxParserWidget::updateTableColumnWidths()
{
    if (m_certificateTable == nullptr)
    {
        return;
    }

    m_certificateTable->setColumnWidth(0, kIndexColumnWidth);
    m_certificateTable->setColumnWidth(3, kSerialColumnWidth);
    m_certificateTable->setColumnWidth(5, 60);

    if (m_privateKeyTable != nullptr)
    {
        m_privateKeyTable->setColumnWidth(0, kIndexColumnWidth);
        m_privateKeyTable->setColumnWidth(2, 90);
    }
}

void PfxParserWidget::setExportButtonsEnabled(const bool certificatesEnabled, const bool privateKeysEnabled)
{
    m_exportCertificateButton->setEnabled(certificatesEnabled);
    m_exportAllCertificatesButton->setEnabled(certificatesEnabled);
    m_exportPrivateKeyButton->setEnabled(privateKeysEnabled);
}
