#ifndef __PLUGIN_PFX_PARSER_H__
#define __PLUGIN_PFX_PARSER_H__

#include <Common/IPlugin.hpp>
#include <Core/EventBus/IEventBus.hpp>
#include <Core/EventBus/IEventHandler.hpp>

#include <QWidget>

#include "core/pfx_parser_service.h"
#include "global_plugin_pfx_parser.hpp"

class PfxParserWidget;

/**
 * @brief PFX/P12 证书解析插件
 *
 * 参考 PluginP7bCertificateChain 的实现方式，使用 endecode 解析 ASN.1，
 * 并支持基于密码解密 pfx(p12) 中的证书与私钥。
 */
class PLUGINPFXPARSER_API PluginPfxParser
    : public QWidget
    , public IPlugin
    , public IEventHandler
{
    Q_OBJECT

public:
    explicit PluginPfxParser(QWidget* parent = nullptr);
    ~PluginPfxParser() override;

    bool             Init() override;
    bool             InitAppFinish() override;
    bool             Release() override;
    std::string      Version() override;
    std::string      Name() override;
    std::string      Description() override;
    std::string      Icon() override;
    PluginLocation   Location() override;
    void             WidgetShow() override;
    void             OnEvent(const Event* event) override;

private slots:
    void openPfxFile();
    void parsePfx();
    void exportSelectedCertificate();
    void exportAllCertificates();
    void exportSelectedPrivateKey();

private:
    void createLayout();
    bool exportTextToFile(const QString& title, const QString& defaultFileName, const QString& filter, const std::string& text);
    void publishLog(const std::string& message) const;

private:
    IEventBus*             m_eventBus;
    PfxParserWidget*       m_pfxWidget;
    core::PfxParserService m_service;
    core::PfxParseResult   m_lastResult;
};

#endif
