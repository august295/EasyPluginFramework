#ifndef __GLOBAL_PLUGIN_PFX_PARSER_HPP__
#define __GLOBAL_PLUGIN_PFX_PARSER_HPP__

#if defined(_WIN32) || defined(_WIN64)
    #ifdef PLUGINPFXPARSER_EXPORTS
        #define PLUGINPFXPARSER_API __declspec(dllexport)
    #else
        #define PLUGINPFXPARSER_API __declspec(dllimport)
    #endif
#elif defined(__linux__)
    #define PLUGINPFXPARSER_API __attribute__((visibility("default")))
#else
    #define PLUGINPFXPARSER_API
#endif

#endif
