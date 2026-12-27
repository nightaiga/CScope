#pragma once

#include <cstdint>

namespace cscope {

struct Settings {
    bool toggle = true;
    bool doubleZoom = false;
    bool exitAfterShot = false;
    bool autoRescope = false;
    int firstFov = 70;
    int secondFov = 15;
};

struct Ammo {
    std::uint32_t clip;
    std::uint32_t total; // Includes rounds in the clip.
    bool reloading;
};

enum class Aim { native, press, release };

class Scope {
    enum class Phase { idle, aiming, waiting, blocked };
    Phase phase = Phase::idle;
    bool zoomed = false;
    Ammo previous{};
    float lastFov = 0;
    float pendingFov = 0;

    Aim close(bool rmb) {
        *this = {};
        if (rmb) phase = Phase::blocked;
        return Aim::release;
    }

public:
    // Called after GTA has merged the physical inputs and saved the old pad.
    Aim update(const Settings& cfg, bool rmb, bool clicked, bool target, Ammo ammo) {
        if (phase == Phase::blocked) {
            if (rmb) return Aim::release;
            phase = Phase::idle;
        }
        if (phase == Phase::idle) {
            if (!rmb || !target) return Aim::native;
            if (cfg.toggle && !clicked) return Aim::release;
            if (!ammo.total) return Aim::release;
            phase = Phase::aiming;
            previous = ammo;
            if (cfg.toggle && cfg.doubleZoom) pendingFov = float(cfg.firstFov);
        } else if (!ammo.total || (!cfg.toggle && (!rmb || !target))) {
            return close(rmb);
        } else if (phase == Phase::waiting) {
            if (clicked) return close(rmb);
            if (!ammo.clip || ammo.reloading) return Aim::release;
            phase = Phase::aiming;
            previous = ammo;
            if (!pendingFov) pendingFov = lastFov;
            return Aim::press;
        } else if (clicked && cfg.toggle) {
            if (zoomed || !cfg.doubleZoom) return close(rmb);
            zoomed = true;
            // A wheel adjustment may already have zoomed in further.
            if (!lastFov || lastFov > cfg.secondFov) pendingFov = float(cfg.secondFov);
        }

        const bool shot = ammo.clip < previous.clip || ammo.total < previous.total;
        previous = ammo;
        if (cfg.autoRescope && (ammo.reloading || !ammo.clip)) {
            phase = Phase::waiting;
            return Aim::release;
        }
        if (cfg.exitAfterShot && shot) return close(rmb);
        return Aim::press;
    }

    // Consume a zoom change only when GTA is actually processing the sniper camera.
    float takeFov() {
        if (phase != Phase::aiming) return 0;
        const float result = pendingFov;
        pendingFov = 0;
        return result;
    }

    void rememberFov(float fov) {
        if (phase == Phase::aiming && fov >= 15 && fov <= 70) lastFov = fov;
    }
};

} // namespace cscope
