#ifndef GIRISHELL_LOCK_LAYOUT_HPP
#define GIRISHELL_LOCK_LAYOUT_HPP

namespace giri::shell {

// Circle-free minimal frosted-glass lock-screen layout geometry.
// All obsolete dial/ring fields have been permanently removed.
struct LockScreenGeometry {
    int width{1920};
    int height{1080};
    int cx{960};
    int cy{540};
    bool compact{false};
    int cardX0{756};
    int cardX1{1164};
    int cardY0{448};
    int cardY1{704};
    int cardRadius{22};
    int clockSize{78};
    int dateSize{18};
    int clockY{310};
    int dateY{400};
    int badgeSize{56};
    int badgeY0{480};
    int badgeRadius{14};
    int nameY{552};
    int handleY{576};
    int promptX0{788};
    int promptX1{1132};
    int promptY0{610};
    int promptY1{650};
    int securityCaptionY{678};
};

LockScreenGeometry computeLockLayout(int width, int height) noexcept;
double easeOutCubic(double t) noexcept;
double computeSlideOffset(int frameIndex, int totalFrames, double startVal, double endVal, bool reducedMotion) noexcept;

}  // namespace giri::shell

#endif  // GIRISHELL_LOCK_LAYOUT_HPP
