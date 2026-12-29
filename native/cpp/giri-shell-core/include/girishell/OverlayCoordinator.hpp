#ifndef GIRISHELL_OVERLAY_COORDINATOR_HPP
#define GIRISHELL_OVERLAY_COORDINATOR_HPP

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace giri::shell {

enum class OverlayState {
    Idle = 0,
    Launcher = 1,
    QuickSettings = 2,
    Session = 3,
    Notifications = 4,
    Network = 5
};

class OverlayCoordinator {
public:
    using Listener = std::function<void(OverlayState prev, OverlayState next, std::uint64_t generation)>;

    OverlayState state() const noexcept { return m_state; }
    std::uint64_t generation() const noexcept { return m_generation; }

    void subscribe(Listener listener);
    bool transition(OverlayState target);
    bool closeAll();

    // Coordinated Dock rim accent token role (never marks app slots as running).
    const char* dockRimRole() const noexcept;

private:
    OverlayState m_state{OverlayState::Idle};
    std::uint64_t m_generation{0};
    std::vector<Listener> m_listeners;
};

}  // namespace giri::shell

#endif  // GIRISHELL_OVERLAY_COORDINATOR_HPP
