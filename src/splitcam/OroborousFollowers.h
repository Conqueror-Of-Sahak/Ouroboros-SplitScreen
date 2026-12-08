#pragma once

#include <cstdint>

namespace SKSE
{
    class SerializationInterface;
}

namespace OuroborosSplitCam
{
    // Native multi-follower manager (default up to 3 vanilla followers for P1,
    // full dialogue support for both P1 and P2, zero-ESP-edit, and automatic
    // yield whenever an external follower framework such as NFF/AFT/EFF/UMF/SFE
    // is loaded). ALYSLC co-op players (P2-P4) are never counted as followers.
    class OroborousFollowers final
    {
    public:
        static constexpr std::uint32_t kCosaveRecFollowers = 'FLW1';
        static constexpr std::uint32_t kCosaveFollowersVer = 1;

        static OroborousFollowers& Get()
        {
            static OroborousFollowers s;
            return s;
        }

        void InitializeOnDataLoaded(int a_maxVanillaFollowers);
        void OnPostLoadGame();

        void OnCosaveSave(SKSE::SerializationInterface* a_intfc);
        void OnCosaveLoad(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version);
        void OnCosaveRevert();

        [[nodiscard]] bool IsMultiFollowerActive() const noexcept;
        [[nodiscard]] int  GetMaxVanillaFollowers() const noexcept;

    private:
        OroborousFollowers() = default;
    };
}
