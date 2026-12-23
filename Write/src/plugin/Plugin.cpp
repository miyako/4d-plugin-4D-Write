// The entry point 4D calls: lifecycle and dispatch only.
#include "SdkHost.h"

void PluginMain(PA_long32 selector, PA_PluginParameters params) {
    try {
        switch (selector) {
            case kInitPlugin: case kServerInitPlugin: wr::plugin::start(); return;
            case kDeinitPlugin: case kServerDeinitPlugin: wr::plugin::stop(); return;
            case kCloseProcess: return;           // offscreen areas belong to the database, not to a process
            default: break;
        }
        if (selector == 1) wr::plugin::areaEvent(params);
        else wr::plugin::dispatch(selector, params);
    } catch (...) {}                                                              // no exception may reach 4D
}
