#pragma once

namespace livekit {

// Explicitly registers desktop media, codec, frame-mapping, and plugin discovery
// providers into the cross-platform kernel. Call once during desktop executable
// initialization rather than relying on static library auto-registration.
void RegisterDesktopMediaProviders();

} // namespace livekit
