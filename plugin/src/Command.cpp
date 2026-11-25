#include "Command.h"

#include <XPLMProcessing.h>

#include <memory>

namespace aptnav {

Command::Command(const std::string &name, const std::string &description, Handler handler)
    : handler_(std::move(handler))
{
    ref_ = XPLMCreateCommand(name.c_str(), description.c_str());
    XPLMRegisterCommandHandler(ref_, callback, 1 /* before X-Plane */, this);
}

Command::~Command()
{
    if (ref_) {
        XPLMUnregisterCommandHandler(ref_, callback, 1, this);
    }
}

int Command::callback(XPLMCommandRef, XPLMCommandPhase phase, void *ref)
{
    auto *self = static_cast<Command *>(ref);
    if (self->handler_) {
        self->handler_(phase);
    }
    return 0; // handled: X-Plane does not need to process it further
}

Command::Handler Command::repeating(std::function<void()> action, float delay, float interval)
{
    auto next = std::make_shared<float>(0.0f);
    return [action = std::move(action), next, delay, interval](XPLMCommandPhase phase) {
        const float now = XPLMGetElapsedTime();
        if (phase == xplm_CommandBegin) {
            action();
            *next = now + delay;
        } else if (phase == xplm_CommandContinue && now >= *next) {
            action();
            *next = now + interval;
        }
    };
}

} // namespace aptnav
