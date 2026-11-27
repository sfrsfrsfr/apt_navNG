#pragma once

// Shows something only after the mouse has rested on the same item for a
// while (hover labels in the plugin and the viewer). No UI dependency.

namespace aptmap {

class HoverDelay {
public:
    explicit HoverDelay(double delaySeconds) : delay_(delaySeconds) {}

    // `id` of the item under the mouse this frame (0 = none) at time `now`
    // (seconds). True once the same item has been hovered for the delay; a
    // different item (or none) restarts it.
    bool update(int id, double now)
    {
        if (id != id_) {
            id_ = id;
            since_ = now;
        }
        return id_ != 0 && now - since_ >= delay_;
    }

private:
    double delay_;
    int    id_ = 0;
    double since_ = 0.0;
};

} // namespace aptmap
