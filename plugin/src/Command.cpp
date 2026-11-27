#include "Command.h"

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

} // namespace aptnav
