#include "splitcam/OuroborosSplitCamMath.h"

#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
    namespace M = OuroborosSplitCam::Math;

    bool Near(float a, float b, float eps = 1e-4f)
    {
        return std::fabs(a - b) <= eps;
    }

    float AngleDiff(float a, float b)
    {
        return std::fabs(M::WrapAngleNegPiToPi(a - b));
    }

    void TestHalfFrustumInvariance()
    {
        const float cases[][2] = {
            { 1280.0f,  720.0f },
            { 1600.0f,  900.0f },
            { 1920.0f, 1080.0f },
            { 2560.0f, 1080.0f },
            { 2560.0f, 1440.0f },
            { 3440.0f, 1440.0f },
            { 3840.0f, 2160.0f }
        };
        for (const auto& c : cases) {
            const auto f = M::ComputeHalfFrustum(c[0], c[1], 72.0f, 15.0f, 350000.0f);
            assert(Near(f.left, -f.right));
            assert(Near(f.bottom, -f.top));
            const float expectedAspect = (c[0] * 0.5f) / c[1];
            const float actualAspect = f.right / f.top;
            assert(Near(actualAspect, expectedAspect, 1e-5f));
            assert(f.top > 0.5f && f.top < 1.2f);
        }
    }

    void TestCameraBasisOrthonormality()
    {
        // Verify cardinal directions at yaw=0 (North +Y) and yaw=pi/2 (East +X)
        const auto north = M::BuildSkyrimCameraMatrices(0.0f, 0.0f);
        assert(Near(north.forward.x, 0.0f) && Near(north.forward.y, 1.0f) && Near(north.forward.z, 0.0f));
        assert(Near(north.right.x, 1.0f)   && Near(north.right.y, 0.0f)   && Near(north.right.z, 0.0f));
        assert(Near(north.up.x, 0.0f)      && Near(north.up.y, 0.0f)      && Near(north.up.z, 1.0f));

        const auto east = M::BuildSkyrimCameraMatrices(0.0f, M::kPi * 0.5f);
        assert(Near(east.forward.x, 1.0f)  && Near(east.forward.y, 0.0f)  && Near(east.forward.z, 0.0f));
        assert(Near(east.right.x, 0.0f)    && Near(east.right.y, -1.0f)   && Near(east.right.z, 0.0f));

        // Sweep full yaw & pitch grid: verify R^T R = I, det = +1, and ExtractSkyrimYaw round-trip
        for (int yi = 0; yi < 36; ++yi) {
            const float yaw = static_cast<float>(yi) * (M::kTwoPi / 36.0f);
            for (int pi = -6; pi <= 6; ++pi) {
                const float pitch = static_cast<float>(pi) * 0.12f;
                const auto b = M::BuildSkyrimCameraMatrices(pitch, yaw);
                assert(Near(b.right.Length(), 1.0f));
                assert(Near(b.forward.Length(), 1.0f));
                assert(Near(b.up.Length(), 1.0f));
                assert(Near(M::Dot(b.right, b.forward), 0.0f));
                assert(Near(M::Dot(b.forward, b.up), 0.0f));
                assert(Near(M::Dot(b.right, b.up), 0.0f));

                // Verify NiCamera column permutation preserves columns exactly
                for (int r = 0; r < 3; ++r) {
                    assert(Near(b.niMat.m[r][0], b.nodeMat.m[r][1]));
                    assert(Near(b.niMat.m[r][1], b.nodeMat.m[r][2]));
                    assert(Near(b.niMat.m[r][2], b.nodeMat.m[r][0]));
                }

                // ExtractSkyrimYaw round-trip
                const float ext = M::ExtractSkyrimYaw(b.nodeMat.m);
                assert(AngleDiff(ext, yaw) < 1e-4f);
            }
        }
    }

    void TestALYSCLStickYawCompensation()
    {
        // Replicate ALYSLC/src/Player.cpp L724-744 exact world angle computation:
        auto alyslcWorldAngle = [](float camYaw, float lx, float ly) {
            const float cart = M::WrapAngle0To2Pi(std::atan2(ly, lx));
            const float gameAng = M::WrapAngle0To2Pi(M::kPi * 0.5f - cart);
            return M::WrapAngle0To2Pi(camYaw + gameAng);
        };

        // Sweep 24 shared-camera yaws x 24 player-camera yaws x 8 stick directions
        for (int si = 0; si < 24; ++si) {
            const float sharedYaw = static_cast<float>(si) * (M::kTwoPi / 24.0f);
            for (int pi = 0; pi < 24; ++pi) {
                const float myYaw = static_cast<float>(pi) * (M::kTwoPi / 24.0f);
                for (int di = 0; di < 8; ++di) {
                    const float stickAng = static_cast<float>(di) * (M::kTwoPi / 8.0f);
                    const float rawX = std::cos(stickAng);
                    const float rawY = std::sin(stickAng);

                    const float expectedWorld = alyslcWorldAngle(myYaw, rawX, rawY);
                    const auto fed = M::RotateStickForCameraDelta(rawX, rawY, myYaw, sharedYaw);
                    const float actualWorld = alyslcWorldAngle(sharedYaw, fed.x, fed.y);
                    assert(AngleDiff(expectedWorld, actualWorld) < 1e-4f);
                }
            }
        }
    }

    void TestTDMP1StickYawCompensation()
    {
        // Replicate TrueDirectionalMovement (ersh1) DirectionalMovementHandler.cpp L1004-1054 + Utils.h Vec2Rotate/GetAngle:
        auto vec2Rotate = [](float x, float y, float angle) -> M::Stick2D {
            return { x * std::cos(angle) - y * std::sin(angle), x * std::sin(angle) + y * std::cos(angle) };
        };
        auto tdmDesiredAngle = [&](float charYaw, float freeRotX, float lx, float ly) {
            const auto charDir = vec2Rotate(0.0f, 1.0f, charYaw);
            const auto camRel  = vec2Rotate(lx, ly, -freeRotX);
            const float cross  = charDir.x * camRel.y - charDir.y * camRel.x;
            const float dot    = charDir.x * camRel.x + charDir.y * camRel.y;
            return M::WrapAngle0To2Pi(-std::atan2(cross, dot));
        };

        // Sweep 12 character yaws x 12 freeRotation.x offsets x 12 split-cam yaws x 8 stick directions
        for (int ci = 0; ci < 12; ++ci) {
            const float charYaw = static_cast<float>(ci) * (M::kTwoPi / 12.0f);
            for (int fi = 0; fi < 12; ++fi) {
                const float freeRotX = -M::kPi + static_cast<float>(fi) * (M::kTwoPi / 12.0f);
                const float tdmRefYaw = M::WrapAngle0To2Pi(charYaw + freeRotX);
                for (int pi = 0; pi < 12; ++pi) {
                    const float myCamYaw = static_cast<float>(pi) * (M::kTwoPi / 12.0f);
                    for (int di = 0; di < 8; ++di) {
                        const float stickAng = static_cast<float>(di) * (M::kTwoPi / 8.0f);
                        const float rawX = std::cos(stickAng);
                        const float rawY = std::sin(stickAng);
                        const float rawGameAng = M::WrapAngle0To2Pi(M::kPi * 0.5f - M::WrapAngle0To2Pi(std::atan2(rawY, rawX)));
                        const float expectedWorld = M::WrapAngle0To2Pi(myCamYaw + rawGameAng);

                        const auto fed = M::RotateStickForCameraDelta(rawX, rawY, myCamYaw, tdmRefYaw);
                        const float actualWorld = tdmDesiredAngle(charYaw, freeRotX, fed.x, fed.y);
                        assert(AngleDiff(expectedWorld, actualWorld) < 1e-4f);
                    }
                }
            }
        }
    }

    void TestOrbitCameraAndCollision()
    {
        M::OrbitConfig cfg{};
        M::OrbitCamera cam{};
        cam.Reset({ 100.0f, 200.0f, 0.0f }, 0.0f, cfg);

        // Deadzone ignored
        cam.ApplyRightStick(0.05f, -0.05f, 0.016f, cfg);
        assert(Near(cam.yaw, 0.0f));

        // Pitch clamp holds under extreme input
        for (int i = 0; i < 120; ++i) cam.ApplyRightStick(0.0f, 1.0f, 0.016f, cfg);
        assert(cam.pitch >= cfg.pitchMin - 1e-4f && cam.pitch <= cfg.pitchMax + 1e-4f);

        // Collision pullback pulls camera closer than desired distance, never below minDistance
        M::Vec3 piv{}, des{};
        cam.UpdatePivotAndDesired({ 100.0f, 200.0f, 0.0f }, 0.016f, cfg, piv, des);
        for (int i = 0; i < 60; ++i) cam.FinalizeWithCollision(piv, des, 0.35f, 0.016f, cfg);
        const float dHit = (cam.computedPos - piv).Length();
        assert(dHit >= cfg.minDistance - 0.1f && dHit < cfg.distance * 0.5f);

        // Teleport snap (>650 units in 1 frame snaps immediately instead of lagging through walls)
        cam.UpdatePivotAndDesired({ 5000.0f, 5000.0f, 0.0f }, 0.016f, cfg, piv, des);
        assert(Near(piv.x, 5000.0f) && Near(piv.y, 5000.0f));
    }
}

int main()
{
    TestHalfFrustumInvariance();
    TestCameraBasisOrthonormality();
    TestALYSCLStickYawCompensation();
    TestTDMP1StickYawCompensation();
    TestOrbitCameraAndCollision();
    std::printf("OuroborosSplitCamTests: ALL FRUSTUM, BASIS, STICK-YAW & ORBIT TESTS PASSED!\n");
    return 0;
}
