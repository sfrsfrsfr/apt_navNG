#pragma once

// RAII wrapper for a custom X-Plane command (XPLMCreateCommand + handler).
// Users bind keys or joystick buttons to commands in X-Plane's settings.

#include <XPLMUtilities.h>

#include <functional>
#include <string>

namespace aptnav {

class Command {
public:
    // Called for every phase: xplm_CommandBegin, xplm_CommandContinue (while held), xplm_CommandEnd.
    using Handler = std::function<void(XPLMCommandPhase)>;

    Command(const std::string &name, const std::string &description, Handler handler);
    ~Command();
    Command(const Command &) = delete;
    Command &operator=(const Command &) = delete;

    XPLMCommandRef ref() const { return ref_; }

private:
    static int callback(XPLMCommandRef, XPLMCommandPhase phase, void *ref);

    XPLMCommandRef ref_ = nullptr;
    Handler        handler_;
};

} // namespace aptnav
