#pragma once

#include <algorithm>
#include <array>
#include <cmath>

// Pure engine-free math for OuroborosSplitCam (dual-camera vertical split-screen for ALYSLC).
// Tested directly by OuroborosSplitCamTests.exe with zero engine dependencies.
namespace OuroborosSplitCam::Math
{
    inline constexpr float kPi    = 3.14159265358979323846f;
    inline constexpr float kTwoPi = 6.28318530717958647692f;
    inline constexpr float kDegToRad = kPi / 180.0f;

    struct Vec3
    {
        float x{ 0.0f }, y{ 0.0f }, z{ 0.0f };

        Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
        Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
        Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }

        float LengthSq() const { return x * x + y * y + z * z; }
        float Length() const { return std::sqrt(LengthSq()); }
    };

    inline float Dot(const Vec3& a, const Vec3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    inline float WrapAngle0To2Pi(float a)
    {
        a = std::fmod(a, kTwoPi);
        if (a < 0.0f) a += kTwoPi;
        return a;
    }

    inline float WrapAngleNegPiToPi(float a)
    {
        a = std::fmod(a + kPi, kTwoPi);
        if (a < 0.0f) a += kTwoPi;
        return a - kPi;
    }

    // ---- 1. Half-Width Split-Screen Projection Frustum ----------------------
    // Computes frustum bounds for a single half-width viewport (W/2 x H).
    // Rendering at full W x H with this frustum horizontally supersamples 2x,
    // and downsampling W -> W/2 in the DX11 compositor restores exact 1:1 square
    // pixels with ZERO stretching and 100% compatibility with Skyrim shaders.
    struct FrustumBounds
    {
        float left{ -0.5f };
        float right{ 0.5f };
        float top{ 0.5f };
        float bottom{ -0.5f };
        float nearPlane{ 15.0f };
        float farPlane{ 353840.0f };
    };

    [[nodiscard]] inline FrustumBounds ComputeHalfFrustum(
        float a_screenW, float a_screenH, float a_vfovDeg,
        float a_nearPlane, float a_farPlane)
    {
        const float w = (std::max)(320.0f, a_screenW);
        const float h = (std::max)(240.0f, a_screenH);
        const float halfAspect = (w * 0.5f) / h;
        const float vfovRad = std::clamp(a_vfovDeg, 40.0f, 105.0f) * kDegToRad;
        const float fTop = std::tan(vfovRad * 0.5f);
        const float fRight = fTop * halfAspect;

        return { -fRight, fRight, fTop, -fTop, a_nearPlane, a_farPlane };
    }

    // ---- 2. Skyrim Camera Rotation Matrices (Exact ALYSLC / SmoothCam) ------
    // Column 0 = Right (+X), Column 1 = Forward (+Y), Column 2 = Up (+Z).
    // At yaw=0, pitch=0: Forward=(0,+1,0) North, Right=(+1,0,0) East, Up=(0,0,+1) Sky.
    // Pitch > 0 tilts camera downward (matching Skyrim PlayerCamera convention).
    struct Mat3
    {
        float m[3][3]{};
    };

    struct SkyrimCameraBasis
    {
        Mat3 nodeMat{};  // cameraRoot->local/world.rotate
        Mat3 niMat{};    // NiCamera->world.rotate (columns permuted: [Fwd, Up, Right])
        Vec3 right{};
        Vec3 forward{};
        Vec3 up{};
    };

    [[nodiscard]] inline SkyrimCameraBasis BuildSkyrimCameraMatrices(float a_pitch, float a_yaw)
    {
        const float cp = std::cos(a_pitch), sp = std::sin(a_pitch);
        const float cy = std::cos(a_yaw),   sy = std::sin(a_yaw);

        SkyrimCameraBasis out{};
        // Right (+X)
        out.right   = {  cy,     -sy,      0.0f };
        // Forward (+Y)
        out.forward = {  sy * cp, cy * cp, -sp  };
        // Up (+Z)
        out.up      = {  sy * sp, cy * sp,  cp  };

        // cameraRoot matrix columns = [Right, Forward, Up]
        out.nodeMat.m[0][0] = out.right.x;   out.nodeMat.m[0][1] = out.forward.x; out.nodeMat.m[0][2] = out.up.x;
        out.nodeMat.m[1][0] = out.right.y;   out.nodeMat.m[1][1] = out.forward.y; out.nodeMat.m[1][2] = out.up.y;
        out.nodeMat.m[2][0] = out.right.z;   out.nodeMat.m[2][1] = out.forward.z; out.nodeMat.m[2][2] = out.up.z;

        // NiCamera child matrix columns = [Forward, Up, Right]
        out.niMat.m[0][0] = out.nodeMat.m[0][1]; out.niMat.m[0][1] = out.nodeMat.m[0][2]; out.niMat.m[0][2] = out.nodeMat.m[0][0];
        out.niMat.m[1][0] = out.nodeMat.m[1][1]; out.niMat.m[1][1] = out.nodeMat.m[1][2]; out.niMat.m[1][2] = out.nodeMat.m[1][0];
        out.niMat.m[2][0] = out.nodeMat.m[2][1]; out.niMat.m[2][1] = out.nodeMat.m[2][2]; out.niMat.m[2][2] = out.nodeMat.m[2][0];
        return out;
    }

    // Extract Skyrim clockwise-from-North yaw from a cameraRoot world.rotate matrix
    [[nodiscard]] inline float ExtractSkyrimYaw(const float a_nodeMat[3][3])
    {
        return WrapAngle0To2Pi(std::atan2(a_nodeMat[0][1], a_nodeMat[1][1]));
    }

    // ---- 3. ALYSLC Camera-Relative Left-Stick Yaw Compensation --------------
    // Verified against ALYSLC/src/Player.cpp L724-744:
    //   lsGameAng  = pi/2 - atan2(lsY, lsX)   (clockwise from +Y)
    //   lsWorldAng = alyslcCamYaw + lsGameAng
    // Rotating (lx, ly) clockwise by d = (myCamYaw - alyslcCamYaw) makes ALYSLC
    // produce lsWorldAng = myCamYaw + lsGameAng_raw -> exact movement relative to
    // EACH player's own independent split-screen camera!
    struct Stick2D
    {
        float x{ 0.0f }, y{ 0.0f };
    };

    [[nodiscard]] inline Stick2D RotateStickForCameraDelta(
        float a_lx, float a_ly, float a_myCamYaw, float a_alyslcCamYaw)
    {
        const float d = a_myCamYaw - a_alyslcCamYaw;
        const float c = std::cos(d);
        const float s = std::sin(d);
        return {
            std::clamp(a_lx * c + a_ly * s, -1.0f, 1.0f),
            std::clamp(-a_lx * s + a_ly * c, -1.0f, 1.0f)
        };
    }

    // ---- 4. Independent Smooth 3rd-Person Orbit Camera State ----------------
    struct OrbitConfig
    {
        float distance{ 235.0f };
        float minDistance{ 48.0f };
        float heightOffset{ 118.0f };
        float shoulderOffset{ 46.0f };
        float pitchMin{ -0.78f };
        float pitchMax{ 1.05f };
        float sensX{ 2.65f };
        float sensY{ 1.95f };
        float deadzone{ 0.16f };
        float followSpeed{ 16.0f };
        float collisionPullInSpeed{ 26.0f };
        float collisionRelaxSpeed{ 7.5f };
        bool  invertY{ false };
    };

    struct OrbitCamera
    {
        bool  initialized{ false };
        float yaw{ 0.0f };
        float pitch{ 0.14f };
        float curDist{ 235.0f };
        Vec3  smoothPivot{};
        Vec3  computedPos{};

        void Reset(const Vec3& a_actorPos, float a_initialYaw, const OrbitConfig& a_cfg)
        {
            initialized = true;
            yaw = WrapAngle0To2Pi(a_initialYaw);
            pitch = std::clamp(0.14f, a_cfg.pitchMin, a_cfg.pitchMax);
            curDist = a_cfg.distance;
            smoothPivot = { a_actorPos.x, a_actorPos.y, a_actorPos.z + a_cfg.heightOffset };
            const auto basis = BuildSkyrimCameraMatrices(pitch, yaw);
            computedPos = smoothPivot - basis.forward * curDist + basis.right * a_cfg.shoulderOffset;
        }

        void ApplyRightStick(float a_rx, float a_ry, float a_dt, const OrbitConfig& a_cfg)
        {
            const float mag = std::hypot(a_rx, a_ry);
            if (mag <= a_cfg.deadzone) return;
            const float norm = std::clamp((mag - a_cfg.deadzone) / (1.0f - a_cfg.deadzone), 0.0f, 1.0f);
            // Smooth quadratic response for fine aiming + fast turns
            const float resp = norm * (0.35f + 0.65f * norm);
            const float sx = (a_rx / mag) * resp;
            const float sy = (a_ry / mag) * resp;

            yaw = WrapAngle0To2Pi(yaw + sx * a_cfg.sensX * a_dt);
            const float ySign = a_cfg.invertY ? 1.0f : -1.0f;
            pitch = std::clamp(pitch + sy * ySign * a_cfg.sensY * a_dt, a_cfg.pitchMin, a_cfg.pitchMax);
        }

        // Compute target pivot and desired unoccluded camera world position
        void UpdatePivotAndDesired(const Vec3& a_actorPos, float a_dt, const OrbitConfig& a_cfg,
                                   Vec3& a_outPivot, Vec3& a_outDesiredPos)
        {
            const Vec3 targetPivot{ a_actorPos.x, a_actorPos.y, a_actorPos.z + a_cfg.heightOffset };
            if (!initialized || (targetPivot - smoothPivot).LengthSq() > 650.0f * 650.0f) {
                smoothPivot = targetPivot;
                initialized = true;
            } else {
                const float alpha = 1.0f - std::exp(-a_cfg.followSpeed * std::clamp(a_dt, 0.001f, 0.05f));
                smoothPivot = smoothPivot + (targetPivot - smoothPivot) * alpha;
            }
            const auto basis = BuildSkyrimCameraMatrices(pitch, yaw);
            a_outPivot = smoothPivot;
            a_outDesiredPos = smoothPivot - basis.forward * a_cfg.distance + basis.right * a_cfg.shoulderOffset;
        }

        // Apply Havok wall-collision hit fraction [0..1] (1.0 = no wall hit)
        void FinalizeWithCollision(const Vec3& a_pivot, const Vec3& a_desiredPos,
                                   float a_hitFraction, float a_dt, const OrbitConfig& a_cfg)
        {
            const Vec3 delta = a_desiredPos - a_pivot;
            const float fullLen = (std::max)(1.0f, delta.Length());
            const float clampedFrac = std::clamp(a_hitFraction, 0.0f, 1.0f);
            const float targetDist = (clampedFrac < 0.999f)
                ? (std::max)(a_cfg.minDistance, fullLen * clampedFrac * 0.88f)
                : fullLen;

            const float dt = std::clamp(a_dt, 0.001f, 0.05f);
            const float rate = (targetDist < curDist) ? a_cfg.collisionPullInSpeed : a_cfg.collisionRelaxSpeed;
            curDist += (targetDist - curDist) * (1.0f - std::exp(-rate * dt));
            curDist = std::clamp(curDist, a_cfg.minDistance, fullLen);

            const Vec3 dir = delta * (1.0f / fullLen);
            computedPos = a_pivot + dir * curDist;
        }
    };
}
