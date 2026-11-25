#pragma once

// Dear ImGui compile-time configuration for AptNavNG (via IMGUI_USER_CONFIG).

// Airport meshes (pavements, lines) can exceed 65535 vertices per draw list.
#define ImDrawIdx unsigned int

// No obsolete API: keeps us on the current ImGui interface.
#define IMGUI_DISABLE_OBSOLETE_FUNCTIONS
