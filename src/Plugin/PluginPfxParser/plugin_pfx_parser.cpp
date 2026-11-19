#include "plugin_pfx_parser.h"

#include <algorithm>
#include <cctype>

#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QMessageBox>
#include <QScreen>
#include <QVBoxLayout>

#include "ui/pfx_parser_widget.h"

namespace
{
bool isLikelyTextContent(const QByteArray& data)
{
    if (data.isEmpty())
    {
        return false;
    }

    for (const char ch : data)
    {
        const unsigned char value = static_cast<unsigned char>(ch);
        if (value == 0U)
        {
            return false;
        }
        if (std::isprint(value) != 0 || std::isspace(value) != 0)
        {
            continue;
        }
        return false;
    }

    return true;
}
}

PluginPfxParser::PluginPfxParser(QWidget* parent)
    : QWidget(parent)
    , m_eventBus(nullptr)
    , m_pfxWidget(nullptr)
{
    createLayout();
}

PluginPfxParser::~PluginPfxParser() = default;

bool PluginPfxParser::Init()
{
    m_eventBus = GetEventBus();

    QScreen* screen = QGuiApplication::primaryScreen();
    if (screen != nullptr)
    {
        const QRect screenGeometry = screen->availableGeometry();
        resize(screenGeometry.width() * 2 / 3, screenGeometry.height() * 2 / 3);
    }

    setWindowTitle(tr("PFX/P12 证书解析"));
    return true;
}

bool PluginPfxParser::InitAppFinish()
{
    publishLog("PFX/P12 证书解析插件初始化完成");
    return true;
}

bool PluginPfxParser::Release()
{
    delete this;
    return true;
}

std::string PluginPfxParser::Version()
{
    return "0.0.1";
}

std::string PluginPfxParser::Name()
{
    return "PluginPfxParser";
}

std::string PluginPfxParser::Description()
{
    return "基于 endecode ASN.1 的 PFX/P12 证书与私钥解析工具，支持密码解密";
}

std::string PluginPfxParser::Icon()
{
    return "";
}

PluginLocation PluginPfxParser::Location()
{
    return PluginLocation(PluginType::WIDGET, "PFX 证书解析", "证书", "工具");
}

void PluginPfxParser::WidgetShow()
{
    show();
    raise();
    activateWindow();
}

void PluginPfxParser::OnEvent(const Event* event)
{
    Q_UNUSED(event);
}

void PluginPfxParser::openPfxFile()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("选择 PFX/P12 文件"),
        QString(),
        tr("PFX/P12 文件 (*.pfx *.p12 *.pfx12);;所有文件 (*)"));
    if (filePath.isEmpty())
    {
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        m_pfxWidget->showActionMessage(tr("文件读取失败：无法打开 %1").arg(filePath), false);
        publishLog(QString("文件读取失败：%1").arg(filePath).toStdString());
        return;
    }

    const QByteArray fileBytes = file.readAll();
    if (fileBytes.isEmpty())
    {
        m_pfxWidget->showActionMessage(tr("文件读取失败：文件为空 %1").arg(filePath), false);
        publishLog(QString("文件读取失败：%1").arg(filePath).toStdString());
        return;
    }

    const bool    isTextFile = isLikelyTextContent(fileBytes);
    const QString pfxText = isTextFile ? QString::fromUtf8(fileBytes) : QString::fromLatin1(fileBytes.toBase64());

    m_pfxWidget->setPfxData(pfxText);
    m_pfxWidget->setFileLabel(filePath);
    m_pfxWidget->clearResult();
    m_pfxWidget->showActionMessage(
        isTextFile ? tr("已载入文本 pfx 文件：%1").arg(filePath) : tr("已载入二进制 pfx 文件并转换为 Base64：%1").arg(filePath),
        true);
    publishLog(
        isTextFile ? QString("已载入文本 pfx 文件：%1").arg(filePath).toStdString()
                   : QString("已载入二进制 pfx 文件：%1").arg(filePath).toStdString());
}

void PluginPfxParser::parsePfx()
{
    core::PfxParseRequest request;
    request.pfxData  = m_pfxWidget->pfxData().toStdString();
    request.password = m_pfxWidget->password().toStdString();

    if (request.pfxData.empty())
    {
        m_pfxWidget->showActionMessage(tr("请先选择 pfx/p12 文件或输入 Base64 内容"), false);
        return;
    }

    m_lastResult = m_service.parse(request);
    m_pfxWidget->showResult(m_lastResult);
    publishLog(m_lastResult.message);
}

void PluginPfxParser::exportSelectedCertificate()
{
    if (!m_lastResult.success)
    {
        m_pfxWidget->showActionMessage(tr("请先成功解析 PFX 后再导出"), false);
        return;
    }

    const int row = m_pfxWidget->selectedCertificateIndex();
    if (row < 0 || static_cast<std::size_t>(row) >= m_lastResult.certificates.size())
    {
        m_pfxWidget->showActionMessage(tr("请先选择一张证书再导出"), false);
        return;
    }

    const core::PfxCertificateInfo& certificate = m_lastResult.certificates[static_cast<std::size_t>(row)];
    if (exportTextToFile(tr("导出选中证书"),
                         QStringLiteral("certificate_%1.pem").arg(row + 1),
                         tr("PEM 文件 (*.pem);;所有文件 (*)"),
                         certificate.pem))
    {
        m_pfxWidget->showActionMessage(tr("选中证书导出成功"), true);
        publishLog("选中证书导出成功");
    }
}

void PluginPfxParser::exportAllCertificates()
{
    if (!m_lastResult.success || m_lastResult.allCertificatesPem.empty())
    {
        m_pfxWidget->showActionMessage(tr("请先成功解析 PFX 后再导出"), false);
        return;
    }

    if (exportTextToFile(tr("导出全部证书"),
                         QStringLiteral("all_certificates.pem"),
                         tr("PEM 文件 (*.pem);;所有文件 (*)"),
                         m_lastResult.allCertificatesPem))
    {
        m_pfxWidget->showActionMessage(tr("全部证书导出成功"), true);
        publishLog("全部证书导出成功");
    }
}

void PluginPfxParser::exportSelectedPrivateKey()
{
    if (!m_lastResult.success)
    {
        m_pfxWidget->showActionMessage(tr("请先成功解析 PFX 后再导出"), false);
        return;
    }

    const int row = m_pfxWidget->selectedPrivateKeyIndex();
    if (row < 0 || static_cast<std::size_t>(row) >= m_lastResult.privateKeys.size())
    {
        m_pfxWidget->showActionMessage(tr("请先在“私钥”页选择一条私钥再导出"), false);
        return;
    }

    const core::PfxPrivateKeyInfo& privateKey = m_lastResult.privateKeys[static_cast<std::size_t>(row)];

    const QMessageBox::StandardButton answer =
        QMessageBox::question(this,
                              tr("导出私钥"),
                              tr("私钥将以未加密的 PKCS#8 PEM 形式导出，导出的文件包含敏感信息，请妥善保存。是否继续？"),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No);
    if (answer != QMessageBox::Yes)
    {
        return;
    }

    if (exportTextToFile(tr("导出选中私钥"),
                         QStringLiteral("private_key_%1.pem").arg(row + 1),
                         tr("PEM 文件 (*.pem);;所有文件 (*)"),
                         privateKey.pem))
    {
        m_pfxWidget->showActionMessage(tr("选中私钥导出成功"), true);
        publishLog("选中私钥导出成功");
    }
}

bool PluginPfxParser::exportTextToFile(const QString&     title,
                                       const QString&     defaultFileName,
                                       const QString&     filter,
                                       const std::string& text)
{
    if (text.empty())
    {
        m_pfxWidget->showActionMessage(tr("导出失败：没有可写入的内容"), false);
        return false;
    }

    const QString filePath = QFileDialog::getSaveFileName(this, title, defaultFileName, filter);
    if (filePath.isEmpty())
    {
        return false;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        m_pfxWidget->showActionMessage(tr("导出失败：无法写入文件 %1").arg(filePath), false);
        publishLog(QString("导出失败：%1").arg(filePath).toStdString());
        return false;
    }

    const QByteArray data = QByteArray::fromStdString(text);
    if (file.write(data) != data.size())
    {
        m_pfxWidget->showActionMessage(tr("导出失败：文件写入不完整 %1").arg(filePath), false);
        publishLog(QString("导出失败：%1").arg(filePath).toStdString());
        return false;
    }

    return true;
}

void PluginPfxParser::createLayout()
{
    auto* rootLayout = new QVBoxLayout(this);
    m_pfxWidget      = new PfxParserWidget(this);
    rootLayout->addWidget(m_pfxWidget);

    connect(m_pfxWidget, &PfxParserWidget::openFileRequested, this, &PluginPfxParser::openPfxFile);
    connect(m_pfxWidget, &PfxParserWidget::parseRequested, this, &PluginPfxParser::parsePfx);
    connect(m_pfxWidget, &PfxParserWidget::exportSelectedCertificateRequested, this,
            &PluginPfxParser::exportSelectedCertificate);
    connect(m_pfxWidget, &PfxParserWidget::exportAllCertificatesRequested, this, &PluginPfxParser::exportAllCertificates);
    connect(m_pfxWidget, &PfxParserWidget::exportSelectedPrivateKeyRequested, this,
            &PluginPfxParser::exportSelectedPrivateKey);
}

void PluginPfxParser::publishLog(const std::string& message) const
{
    if (m_eventBus == nullptr)
    {
        return;
    }

    m_eventBus->publish("log",
                        new LogEvent(0, ET_LOG, "PluginPfxParser", __FILE__, __LINE__, __FUNCTION__, message));
}

extern "C" PLUGINPFXPARSER_API IPlugin* CreatePlugin()
{
    return new PluginPfxParser();
}
