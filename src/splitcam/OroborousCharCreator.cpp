#include "PCH.h"

#include "splitcam/OroborousCharCreator.h"
#include "splitcam/OroborousLobby.h"
#include "splitcam/SplitSlimUI.h"
#include "api/ALYSLC_API.h"

#include <RE/S/Script.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace OuroborosSplitCam
{
    namespace
    {
        constexpr std::uint16_t kPadUp    = 0x0001;
        constexpr std::uint16_t kPadDown  = 0x0002;
        constexpr std::uint16_t kPadLeft  = 0x0004;
        constexpr std::uint16_t kPadRight = 0x0008;
        constexpr std::uint16_t kPadStart = 0x0010;
        constexpr std::uint16_t kPadBack  = 0x0020;
        constexpr std::uint16_t kPadL3    = 0x0040;
        constexpr std::uint16_t kPadR3    = 0x0080;
        constexpr std::uint16_t kPadLB    = 0x0100;
        constexpr std::uint16_t kPadRB    = 0x0200;
        constexpr std::uint16_t kPadA     = 0x1000;
        constexpr std::uint16_t kPadB     = 0x2000;
        constexpr std::uint16_t kPadX     = 0x4000;
        constexpr std::uint16_t kPadY     = 0x8000;

        constexpr ImU32 kBg       = IM_COL32( 11,  16,  14, 236);
        constexpr ImU32 kHeader   = IM_COL32( 17,  24,  21, 245);
        constexpr ImU32 kRowAlt   = IM_COL32(255, 255, 255,  10);
        constexpr ImU32 kBorder   = IM_COL32(138, 150, 132, 115);
        constexpr ImU32 kText     = IM_COL32(226, 224, 210, 255);
        constexpr ImU32 kMuted    = IM_COL32(174, 184, 170, 228);
        constexpr ImU32 kWarnCol  = IM_COL32(236, 186, 108, 255);

        // P1 = Pastel Pale Green, P2 = Pale Ice Blue
        inline ImU32 PlayerAccent(int pid)
        {
            return (pid == 0) ? IM_COL32(168, 234, 186, 255) : IM_COL32(166, 224, 248, 255);
        }
        inline ImU32 PlayerRowSel(int pid)
        {
            return (pid == 0) ? IM_COL32(36, 70, 48, 220) : IM_COL32(28, 58, 78, 220);
        }
        inline ImU32 PlayerAccentDim(int pid)
        {
            return (pid == 0) ? IM_COL32(126, 198, 146, 190) : IM_COL32(120, 188, 220, 190);
        }

        // Exact vanilla / RaceMenu tab order (STRICTLY NO 3BA / CBBE body sliders!)
        enum class CreatorTab : int
        {
            kRace      = 0,
            kBody      = 1,
            kHead      = 2,
            kFace      = 3,
            kEyes      = 4,
            kBrow      = 5,
            kMouth     = 6,
            kNose      = 7,
            kHair      = 8,
            kMakeup    = 9,
            kFacePaint = 10,
            kCount     = 11
        };

        constexpr std::array<const char*, static_cast<int>(CreatorTab::kCount)> kTabNames = {{
            "RACE", "BODY", "HEAD", "FACE", "EYES", "BROW",
            "MOUTH", "NOSE", "HAIR", "MAKEUP", "FACE PAINT"
        }};

        enum class TintBucket : int
        {
            kWarPaint = 0,
            kDirt,
            kLips,
            kCheek,
            kLowerCheek,
            kEyeliner,
            kEyeUpper,
            kEyeLower,
            kNoseTint,
            kLaughLines,
            kCount
        };

        struct TintBucketSpec
        {
            RE::TESRace::FaceRelatedData::TintAsset::TintLayer::SkinTone skinTone;
            RE::TintMask::Type                                           maskType;
            bool                                                         hasNoneOption;
        };

        using SkinToneEnum = RE::TESRace::FaceRelatedData::TintAsset::TintLayer::SkinTone;
        constexpr std::array<TintBucketSpec, static_cast<int>(TintBucket::kCount)> kTintSpecs = {{
            { SkinToneEnum::kPaint,           RE::TintMask::Type::kWarPaint,       true  }, // kWarPaint
            { SkinToneEnum::kDirt,            RE::TintMask::Type::kDirt,           true  }, // kDirt
            { SkinToneEnum::kLipColor,        RE::TintMask::Type::kLips,           false }, // kLips
            { SkinToneEnum::kCheekColor,      RE::TintMask::Type::kCheeks,         false }, // kCheek
            { SkinToneEnum::kCheekColorLower, RE::TintMask::Type::kLowerCheeks,    false }, // kLowerCheek
            { SkinToneEnum::kEyeliner,        RE::TintMask::Type::kEyeliner,       false }, // kEyeliner
            { SkinToneEnum::kEyeSocketUpper,  RE::TintMask::Type::kUpperEyeSocket, false }, // kEyeUpper
            { SkinToneEnum::kEyeSocketLower,  RE::TintMask::Type::kLowerEyeSocket, false }, // kEyeLower
            { SkinToneEnum::kNose,            RE::TintMask::Type::kNose,            false }, // kNoseTint
            { SkinToneEnum::kLaughLines,      RE::TintMask::Type::kFrownLines,     false }, // kLaughLines
        }};

        enum class RowKind : int
        {
            // RACE tab
            kRace = 0,
            kSex,
            kPreset,
            kVoice,
            kConfirm,

            // BODY tab (vanilla only — NO 3BA!)
            kWeight,
            kHeight,
            kSkinTone,

            // HEAD / EYES / BROW / MOUTH / NOSE / HAIR headparts & face part indices
            kComplexion,
            kScars,
            kEyes,
            kEyeShape,
            kBrows,
            kMouthShape,
            kNoseType,
            kHair,
            kHairColor,
            kBeard,

            // All 18 vanilla FaceData morph sliders
            kMorphJawUpDown,
            kMorphJawWidth,
            kMorphJawForward,
            kMorphCheekHeight,
            kMorphCheekWidth,
            kMorphChinWidth,
            kMorphChinLength,
            kMorphChinForward,
            kMorphEyeHeight,
            kMorphEyeSpacing,
            kMorphEyeDepth,
            kMorphBrowHeight,
            kMorphBrowWidth,
            kMorphBrowForward,
            kMorphMouthHeight,
            kMorphMouthForward,
            kMorphNoseLength,
            kMorphNoseHeight,

            // Tint layers (Face Paint, Dirt, Makeup, Nose Tint, Laugh Lines)
            kWarPaintStyle,
            kWarPaintColor,
            kWarPaintAlpha,
            kDirtStyle,
            kDirtColor,
            kDirtAlpha,
            kLipColor,
            kLipAlpha,
            kCheekColor,
            kCheekAlpha,
            kLowerCheekColor,
            kLowerCheekAlpha,
            kEyelinerColor,
            kEyelinerAlpha,
            kEyeUpperColor,
            kEyeUpperAlpha,
            kEyeLowerColor,
            kEyeLowerAlpha,
            kNoseTintColor,
            kNoseTintAlpha,
            kLaughColor,
            kLaughAlpha,

            // Actions
            kClearMakeup,
            kClearFacePaint
        };

        struct MorphDef
        {
            RowKind     row;
            int         morphIndex;
            const char* label;
        };

        using FaceMorphs = RE::TESNPC::FaceData::Morphs;
        constexpr std::array<MorphDef, 18> kMorphDefs = {{
            { RowKind::kMorphJawUpDown,   FaceMorphs::kJaw_UpDown,            "Jaw Height"       },
            { RowKind::kMorphJawWidth,    FaceMorphs::kJaw_NarrowWide,        "Jaw Width"        },
            { RowKind::kMorphJawForward,  FaceMorphs::kJaw_ForwardBack,       "Jaw Forward"      },
            { RowKind::kMorphCheekHeight, FaceMorphs::kCheeks_UpDown,         "Cheekbone Height" },
            { RowKind::kMorphCheekWidth,  FaceMorphs::kCheeks_ForwardBack,    "Cheekbone Width"  },
            { RowKind::kMorphChinWidth,   FaceMorphs::kChin_NarrowWide,       "Chin Width"       },
            { RowKind::kMorphChinLength,  FaceMorphs::kChin_UpDown,           "Chin Length"      },
            { RowKind::kMorphChinForward, FaceMorphs::kChin_UnderbiteOverbite,"Chin Forward"     },
            { RowKind::kMorphEyeHeight,   FaceMorphs::kEyes_UpDown,           "Eye Height"       },
            { RowKind::kMorphEyeSpacing,  FaceMorphs::kEyes_InOut,            "Eye Spacing"      },
            { RowKind::kMorphEyeDepth,    FaceMorphs::kEyes_ForwardBack,      "Eye Depth"        },
            { RowKind::kMorphBrowHeight,  FaceMorphs::kBrows_UpDown,          "Brow Height"      },
            { RowKind::kMorphBrowWidth,   FaceMorphs::kBrows_InOut,           "Brow Width"       },
            { RowKind::kMorphBrowForward, FaceMorphs::kBrows_ForwardBack,     "Brow Forward"     },
            { RowKind::kMorphMouthHeight, FaceMorphs::kLips_UpDown,           "Mouth Height"     },
            { RowKind::kMorphMouthForward,FaceMorphs::kLips_InOut,            "Mouth Forward"    },
            { RowKind::kMorphNoseLength,  FaceMorphs::kNose_LongShort,        "Nose Length"      },
            { RowKind::kMorphNoseHeight,  FaceMorphs::kNose_UpDown,           "Nose Height"      }
        }};

        struct TintRowBinding
        {
            RowKind     colorRow;
            RowKind     alphaRow;
            RowKind     styleRow; // or colorRow if no separate style row
            TintBucket  bucket;
        };

        constexpr std::array<TintRowBinding, 10> kTintBindings = {{
            { RowKind::kWarPaintColor,    RowKind::kWarPaintAlpha,    RowKind::kWarPaintStyle,   TintBucket::kWarPaint   },
            { RowKind::kDirtColor,        RowKind::kDirtAlpha,        RowKind::kDirtStyle,       TintBucket::kDirt       },
            { RowKind::kLipColor,         RowKind::kLipAlpha,         RowKind::kLipColor,        TintBucket::kLips       },
            { RowKind::kCheekColor,       RowKind::kCheekAlpha,       RowKind::kCheekColor,      TintBucket::kCheek      },
            { RowKind::kLowerCheekColor,  RowKind::kLowerCheekAlpha,  RowKind::kLowerCheekColor, TintBucket::kLowerCheek },
            { RowKind::kEyelinerColor,    RowKind::kEyelinerAlpha,    RowKind::kEyelinerColor,   TintBucket::kEyeliner   },
            { RowKind::kEyeUpperColor,    RowKind::kEyeUpperAlpha,    RowKind::kEyeUpperColor,   TintBucket::kEyeUpper   },
            { RowKind::kEyeLowerColor,    RowKind::kEyeLowerAlpha,    RowKind::kEyeLowerColor,   TintBucket::kEyeLower   },
            { RowKind::kNoseTintColor,    RowKind::kNoseTintAlpha,    RowKind::kNoseTintColor,   TintBucket::kNoseTint   },
            { RowKind::kLaughColor,       RowKind::kLaughAlpha,       RowKind::kLaughColor,      TintBucket::kLaughLines }
        }};

        struct NamedForm
        {
            std::uint32_t formID{ 0 };
            std::string   name;
            std::uint8_t  r{ 0 }, g{ 0 }, b{ 0 };
            bool          hasColor{ false };
        };

        struct TintAssetEntry
        {
            std::uint16_t   tintIndex{ 0 };
            std::string     name;
            std::string     texPath;
            RE::TESTexture* texPtr{ nullptr };
        };

        struct SkinPreset
        {
            const char*  name;
            std::uint8_t r, g, b;
        };

        constexpr std::array<SkinPreset, 14> kSkinPresets = {{
            { "Snow Nord",      236, 214, 198 },
            { "Pale Nordic",    228, 202, 184 },
            { "Fair Ivory",     218, 186, 162 },
            { "Warm Breton",    210, 174, 144 },
            { "Warm Imperial",  204, 166, 136 },
            { "Sun-Tanned",     184, 142, 110 },
            { "Olive Nibenean", 168, 136, 102 },
            { "Bronze Crown",   142, 104,  76 },
            { "Deep Redguard",  102,  72,  52 },
            { "Umber",           84,  58,  42 },
            { "Ashen Dunmer",   138, 144, 152 },
            { "Obsidian",        96, 104, 116 },
            { "Golden Altmer",  202, 182, 126 },
            { "Verdant Orsimer",122, 136, 108 }
        }};

        constexpr std::array<SkinPreset, 18> kTintColors = {{
            { "Obsidian Black",  20,  20,  22 },
            { "Charcoal",        52,  50,  54 },
            { "Ash Grey",       118, 120, 124 },
            { "War White",      226, 224, 218 },
            { "Crimson",        162,  28,  34 },
            { "Blood Red",      108,  18,  24 },
            { "Rose",           188,  84,  96 },
            { "Berry",          142,  42,  76 },
            { "Plum",           106,  38,  84 },
            { "Coral",          204, 106,  86 },
            { "Terracotta",     164,  86,  64 },
            { "Copper",         176, 104,  62 },
            { "Bronze",         136,  92,  58 },
            { "Burnished Gold", 204, 168,  72 },
            { "Deep Violet",     84,  44, 126 },
            { "Woad Blue",       46,  88, 148 },
            { "Emerald",         42, 122,  76 },
            { "Soot Umber",      72,  52,  40 }
        }};

        struct RaceMenuPreset
        {
            std::string              displayName;
            std::string              relPath;      // relative to Data folder
            std::string              tintRelPath;  // relative to Data folder or empty
            std::string              stem;
            // Pre-parsed metadata (used so browsing Presets modal never mutates actor)
            bool                     metaHasSex{ false };
            bool                     metaFemale{ false };
            bool                     metaIsCotr{ false };
            std::string              metaRaceTag;  // e.g. "Nord", "Dark Elf", "COTR", "Human"
            std::vector<RE::FormID>  metaValidRaceIDs;
        };

        struct TintSlotState
        {
            int   styleIdx{ 0 };
            int   colorIdx{ 0 };
            float alpha{ 0.0f };
        };

        struct CatalogSnap
        {
            std::vector<NamedForm>      races;
            std::vector<RaceMenuPreset> presets;
            std::vector<NamedForm>      voices;
            std::vector<NamedForm>      hairs;
            std::vector<NamedForm>      hairColors;
            std::vector<NamedForm>      eyes;
            std::vector<NamedForm>      brows;
            std::vector<NamedForm>      beards;
            std::vector<NamedForm>      scars;
            std::vector<NamedForm>      complexions;
            int                         eyeShapeCount{ 16 };
            int                         mouthShapeCount{ 16 };
            int                         noseTypeCount{ 20 };
            std::array<std::vector<TintAssetEntry>, static_cast<int>(TintBucket::kCount)> tintAssets{};
        };

        // ---- Minimal ABI-compatible SKEE (RaceMenu skee64.dll) interfaces ----
        namespace Skee
        {
            class TESObjectREFR;
            class Actor;

            class IPluginInterface
            {
            public:
                IPluginInterface() = default;
                virtual ~IPluginInterface() = default;
                virtual std::uint32_t GetVersion() = 0;
                virtual void Revert() = 0;
            };

            class IInterfaceMap
            {
            public:
                virtual IPluginInterface* QueryInterface(const char* name) = 0;
                virtual bool AddInterface(const char* name, IPluginInterface* pluginInterface) = 0;
                virtual IPluginInterface* RemoveInterface(const char* name) = 0;
            };

            struct InterfaceExchangeMessage
            {
                enum { kMessage_ExchangeInterface = 0x9E3779B9u };
                IInterfaceMap* interfaceMap = nullptr;
            };

            class IOverlayInterface : public IPluginInterface
            {
            public:
                virtual bool HasOverlays(TESObjectREFR* reference) = 0;
                virtual void AddOverlays(TESObjectREFR* reference, bool defer = true) = 0;
                virtual void RemoveOverlays(TESObjectREFR* reference, bool defer = true) = 0;
                virtual void RevertOverlays(TESObjectREFR* reference, bool resetDiffuse, bool defer = true) = 0;
                virtual void RevertOverlay(TESObjectREFR* reference, const char* nodeName, std::uint32_t armorMask, std::uint32_t addonMask, bool resetDiffuse, bool defer = true) = 0;
                virtual void EraseOverlays(TESObjectREFR* reference, bool defer = true) = 0;
            };

            class IActorUpdateManager : public IPluginInterface
            {
            public:
                virtual void AddBodyUpdate(std::uint32_t formId) = 0;
                virtual void AddTransformUpdate(std::uint32_t formId) = 0;
                virtual void AddOverlayUpdate(std::uint32_t formId) = 0;
                virtual void AddNodeOverrideUpdate(std::uint32_t formId) = 0;
                virtual void AddWeaponOverrideUpdate(std::uint32_t formId) = 0;
                virtual void AddAddonOverrideUpdate(std::uint32_t formId) = 0;
                virtual void AddSkinOverrideUpdate(std::uint32_t formId) = 0;
                virtual void Flush() = 0;
            };

            class IPresetInterface : public IPluginInterface
            {
            public:
                enum ApplyTypes
                {
                    kPresetApplyFace          = (0 << 0),
                    kPresetApplyOverrides     = (1 << 0),
                    kPresetApplyBodyMorphs    = (1 << 1),
                    kPresetApplyTransforms    = (1 << 2),
                    kPresetApplySkinOverrides = (1 << 3),
                    kPresetApplyAll           = kPresetApplyFace | kPresetApplyOverrides | kPresetApplyBodyMorphs | kPresetApplyTransforms | kPresetApplySkinOverrides
                };
                virtual bool SavePreset(const char* filePath, const char* tintPath, Actor* actor) = 0;
                virtual bool LoadPreset(const char* filePath, const char* tintPath, Actor* actor, ApplyTypes applyTypes = kPresetApplyAll) = 0;
            };
        }

        Skee::IPresetInterface*    g_skeePreset    = nullptr;
        Skee::IOverlayInterface*   g_skeeOverlay   = nullptr;
        Skee::IActorUpdateManager* g_skeeUpdateMgr = nullptr;
        std::atomic<bool>          g_skeeQueried{ false };

        struct MutateReq
        {
            int         pid{ 0 };
            RowKind     kind{ RowKind::kRace };
            int         delta{ 0 };
            bool        openFullRaceMenu{ false };
            bool        randomize{ false };
            std::string presetRelPath;
        };

        struct PlayerCreatorState
        {
            bool          open{ false };
            CreatorTab    tab{ CreatorTab::kRace };
            int           selRow{ 0 };
            float         tabScrollX{ 0.0f };
            bool          closeUpZoom{ true }; // true = Face Close-Up, false = Full Body
            float         orbitYaw{ 0.0f };    // 0 = facing front of actor
            float         orbitPitch{ 0.06f };
            float         stickRX{ 0.0f };
            float         stickRY{ 0.0f };

            // Separate Presets Modal Popup
            bool          presetModalOpen{ false };
            int           presetModalSel{ 0 };
            bool          presetFilterMatchOnly{ true };

            // Current values & indices
            int           raceIdx{ 0 };
            bool          isFemale{ false };
            float         weight{ 50.0f };
            float         height{ 1.00f };
            int           voiceIdx{ 0 };
            int           hairIdx{ 0 };
            int           hairColorIdx{ 0 };
            int           eyesIdx{ 0 };
            int           eyeShape{ 0 };
            int           browsIdx{ 0 };
            int           mouthShape{ 0 };
            int           noseType{ 0 };
            int           beardIdx{ 0 };
            int           scarIdx{ 0 };
            int           skinIdx{ 3 };
            int           complexionIdx{ 0 };
            std::array<float, kMorphDefs.size()>                        morphs{};
            std::array<TintSlotState, static_cast<int>(TintBucket::kCount)> tints{};

            CatalogSnap   cat{};
            std::string   selectedPresetRelPath;
            bool          catalogDirty{ true };

            // Input tracking
            std::uint16_t prevButtons{ 0 };
            bool          prevLT{ false };
            bool          prevRT{ false };
            std::uint16_t heldDir{ 0 };
            double        nextRepeat{ 0.0 };
            bool          lsLatchU{ false }, lsLatchD{ false }, lsLatchL{ false }, lsLatchR{ false };
            std::string   toast;
            double        toastUntil{ 0.0 };
        };

        std::mutex                          g_ccMtx;
        std::array<PlayerCreatorState, 2>   g_cc{};
        std::atomic<bool>                   g_open0{ false };
        std::atomic<bool>                   g_open1{ false };
        std::mutex                          g_mutMtx;
        std::vector<MutateReq>              g_muts;
        double                              g_ccTime{ 0.0 };

        double NowSec()
        {
            static const auto s_t0 = std::chrono::steady_clock::now();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - s_t0).count();
        }

        ALYSLC_API::IVALYSLC3* GetApiCached()
        {
            static ALYSLC_API::IVALYSLC3* s_api = nullptr;
            if (!s_api) {
                if (auto* p = ALYSLC_API::RequestPluginAPI(ALYSLC_API::InterfaceVersion::V1)) {
                    s_api = static_cast<ALYSLC_API::IVALYSLC3*>(p);
                }
            }
            return s_api;
        }

        RE::Actor* GetCoopActor(int a_pid)
        {
            auto* api = GetApiCached();
            if (!api || !api->IsSessionActive()) return nullptr;
            const auto h = ALYSLC_API::FindPlayerByPID(api, a_pid);
            if (auto ptr = h.get()) return ptr.get();
            if (a_pid == 0) return RE::PlayerCharacter::GetSingleton();
            return nullptr;
        }

        void AcquireSkeeOnce();

        bool IsCotrForm(const RE::TESForm* a_form)
        {
            if (!a_form) return false;
            auto containsCI = [](const char* hay, const char* needle) -> bool {
                if (!hay || !*hay || !needle || !*needle) return false;
                std::string h(hay);
                std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return h.find(needle) != std::string::npos;
            };
            if (auto* f = a_form->GetFile(0)) {
                const char* fn = f->GetFilename().data();
                if (containsCI(fn, "cor_allrace") || containsCI(fn, "cotr") || containsCI(fn, "cor_")) {
                    return true;
                }
            }
            if (const char* ed = a_form->GetFormEditorID(); ed && *ed) {
                if (containsCI(ed, "00dz") || containsCI(ed, "cotr") || containsCI(ed, "cor_")) {
                    return true;
                }
            }
            return false;
        }

        bool RunConsoleCmdOnActor(RE::Actor* a_actor, const char* a_cmd)
        {
            if (!a_actor || !a_cmd || !*a_cmd) return false;
            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
            auto* script = factory ? factory->Create() : nullptr;
            if (!script) return false;
            script->SetCommand(a_cmd);
            script->CompileAndRun(a_actor);
            delete script;
            return true;
        }

        void EraseSkeeActorAppearance(RE::Actor* a_actor)
        {
            if (!a_actor) return;
            AcquireSkeeOnce();
            if (g_skeeOverlay && g_skeeOverlay->HasOverlays(reinterpret_cast<Skee::TESObjectREFR*>(a_actor))) {
                g_skeeOverlay->EraseOverlays(reinterpret_cast<Skee::TESObjectREFR*>(a_actor), false);
            }
            RunConsoleCmdOnActor(a_actor, "skee erase sculpt");
            RunConsoleCmdOnActor(a_actor, "skee erase overlays");
            RunConsoleCmdOnActor(a_actor, "skee erase transforms");
            RunConsoleCmdOnActor(a_actor, "skee erase bodymorph");
            if (g_skeeUpdateMgr) {
                const auto fid = a_actor->GetFormID();
                g_skeeUpdateMgr->AddBodyUpdate(fid);
                g_skeeUpdateMgr->AddTransformUpdate(fid);
                g_skeeUpdateMgr->AddOverlayUpdate(fid);
                g_skeeUpdateMgr->AddSkinOverrideUpdate(fid);
                g_skeeUpdateMgr->Flush();
            }
        }

        // Preserve worn clothing / armor across SwitchRace, Body Type switches, and Preset loads
        struct WornArmorEntry
        {
            RE::TESBoundObject* obj{ nullptr };
        };

        std::vector<WornArmorEntry> CaptureWornArmor(RE::Actor* a_actor)
        {
            std::vector<WornArmorEntry> worn;
            if (!a_actor) return worn;
            auto inv = a_actor->GetInventory([](RE::TESBoundObject& o) { return o.Is(RE::FormType::Armor); });
            for (const auto& [obj, data] : inv) {
                if (obj && data.first > 0 && data.second && data.second->IsWorn()) {
                    worn.push_back({ obj });
                }
            }
            return worn;
        }

        RE::ExtraDataList* FindFirstExtraList(RE::Actor* a_actor, RE::TESBoundObject* a_obj)
        {
            if (!a_actor || !a_obj) return nullptr;
            auto inv = a_actor->GetInventory([&](RE::TESBoundObject& o) { return &o == a_obj; });
            auto it = inv.find(a_obj);
            if (it == inv.end() || !it->second.second || !it->second.second->extraLists) return nullptr;
            for (auto* xl : *it->second.second->extraLists) {
                if (xl) return xl;
            }
            return nullptr;
        }

        void RestoreWornArmor(RE::Actor* a_actor, const std::vector<WornArmorEntry>& a_worn)
        {
            if (!a_actor || a_worn.empty()) return;
            auto* em = RE::ActorEquipManager::GetSingleton();
            if (!em) return;
            for (const auto& w : a_worn) {
                if (!w.obj) continue;
                em->EquipObject(a_actor, w.obj, FindFirstExtraList(a_actor, w.obj), 1, nullptr, false, false, true, false);
            }
        }

        bool IsHeadPartValidFor(RE::BGSHeadPart* a_hp, RE::TESRace* a_race, bool a_female)
        {
            if (!a_hp || a_hp->IsExtraPart()) return false;
            if (!a_hp->flags.all(RE::BGSHeadPart::Flag::kPlayable)) return false;
            const bool raceIsCotr = IsCotrForm(a_race);
            const bool hpIsCotr   = IsCotrForm(a_hp);
            if (!raceIsCotr && hpIsCotr) return false;
            const bool hasM = a_hp->flags.all(RE::BGSHeadPart::Flag::kMale);
            const bool hasF = a_hp->flags.all(RE::BGSHeadPart::Flag::kFemale);
            if (hasM || hasF) {
                if (a_female && !hasF) return false;
                if (!a_female && !hasM) return false;
            }
            if (a_hp->validRaces && a_race) {
                if (!a_hp->validRaces->HasForm(a_race)) return false;
            }
            return true;
        }

        std::string BeautifyEditorOrName(std::string raw)
        {
            while (raw.size() > 3 && std::isdigit(static_cast<unsigned char>(raw[0])) &&
                   std::isdigit(static_cast<unsigned char>(raw[1])) && raw[2] == '_') {
                raw.erase(0, 3);
            }
            std::string out;
            out.reserve(raw.size() + 8);
            for (std::size_t i = 0; i < raw.size(); ++i) {
                const char c = raw[i];
                if (c == '_' || c == '-') {
                    if (!out.empty() && out.back() != ' ') out.push_back(' ');
                    continue;
                }
                if (i > 0 && !out.empty() && out.back() != ' ') {
                    const char prev = raw[i - 1];
                    const bool prevLower = std::islower(static_cast<unsigned char>(prev)) != 0;
                    const bool curUpper  = std::isupper(static_cast<unsigned char>(c)) != 0;
                    const bool curDigit  = std::isdigit(static_cast<unsigned char>(c)) != 0;
                    const bool prevAlpha = std::isalpha(static_cast<unsigned char>(prev)) != 0;
                    if ((prevLower && curUpper) || (prevAlpha && curDigit)) {
                        out.push_back(' ');
                    }
                }
                out.push_back(c);
            }
            return out;
        }

        std::string CleanPartName(const RE::TESForm* a_form, const char* a_fallback, int a_idx)
        {
            std::string raw;
            if (a_form) {
                if (const char* nm = a_form->GetName(); nm && *nm) raw = nm;
                else if (const char* ed = a_form->GetFormEditorID(); ed && *ed) raw = ed;
            }
            if (!raw.empty()) {
                return BeautifyEditorOrName(std::move(raw));
            }
            char b[48];
            std::snprintf(b, sizeof(b), "%s %d", a_fallback, a_idx + 1);
            return b;
        }

        std::string DescribeRGBColor(std::uint8_t r, std::uint8_t g, std::uint8_t b, const char* origName)
        {
            if (origName && *origName &&
                _stricmp(origName, "HairColor") != 0 &&
                _stricmp(origName, "Color") != 0) {
                return BeautifyEditorOrName(origName);
            }
            const int maxC = (std::max)({ static_cast<int>(r), static_cast<int>(g), static_cast<int>(b) });
            const int minC = (std::min)({ static_cast<int>(r), static_cast<int>(g), static_cast<int>(b) });
            const int sat  = maxC - minC;
            if (sat < 22) {
                if (maxC < 45)  return "Obsidian Black";
                if (maxC < 95)  return "Charcoal";
                if (maxC < 155) return "Steel Grey";
                if (maxC < 210) return "Silver";
                return "Snow White";
            }
            if (r >= g && r >= b) {
                if (g > 155 && b < 110) return "Golden Blonde";
                if (g > 125 && b > 85)  return "Honey Blonde";
                if (r > g * 2)          return (r > 165) ? "Crimson Red" : "Auburn";
                if (maxC < 95)          return "Dark Chestnut";
                return (r > 160) ? "Copper" : "Warm Brown";
            }
            if (g >= r && g >= b) return (g > 155) ? "Emerald" : "Forest Green";
            if (r > 130 && b > 140) return "Violet";
            return (b > 175) ? "Ice Blue" : "Sapphire";
        }

        int FindNearestTintColorIdx(std::uint8_t r, std::uint8_t g, std::uint8_t b)
        {
            int bestIdx = 0;
            int bestDist = 0x7FFFFFFF;
            for (int i = 0; i < static_cast<int>(kTintColors.size()); ++i) {
                const int dr = static_cast<int>(kTintColors[i].r) - r;
                const int dg = static_cast<int>(kTintColors[i].g) - g;
                const int db = static_cast<int>(kTintColors[i].b) - b;
                const int dist = dr * dr + dg * dg + db * db;
                if (dist < bestDist) {
                    bestDist = dist;
                    bestIdx = i;
                }
            }
            return bestIdx;
        }

        const TintRowBinding* FindTintBinding(RowKind rk)
        {
            for (const auto& tb : kTintBindings) {
                if (rk == tb.colorRow || rk == tb.alphaRow || rk == tb.styleRow) return &tb;
            }
            return nullptr;
        }

        // Exact vanilla / RaceMenu rows per tab (ZERO 3BA sliders!)
        const std::vector<RowKind>& RowsForTab(CreatorTab tab)
        {
            static const std::vector<RowKind> kTabRace = {
                RowKind::kRace, RowKind::kSex, RowKind::kPreset, RowKind::kVoice, RowKind::kConfirm
            };
            static const std::vector<RowKind> kTabBody = {
                RowKind::kSex, RowKind::kWeight, RowKind::kHeight, RowKind::kSkinTone
            };
            static const std::vector<RowKind> kTabHead = {
                RowKind::kComplexion, RowKind::kScars, RowKind::kDirtStyle, RowKind::kDirtColor, RowKind::kDirtAlpha
            };
            static const std::vector<RowKind> kTabFace = {
                RowKind::kMorphJawUpDown, RowKind::kMorphJawWidth, RowKind::kMorphJawForward,
                RowKind::kMorphCheekHeight, RowKind::kMorphCheekWidth,
                RowKind::kMorphChinWidth, RowKind::kMorphChinLength, RowKind::kMorphChinForward,
                RowKind::kLaughColor, RowKind::kLaughAlpha
            };
            static const std::vector<RowKind> kTabEyes = {
                RowKind::kEyes, RowKind::kEyeShape,
                RowKind::kMorphEyeHeight, RowKind::kMorphEyeSpacing, RowKind::kMorphEyeDepth
            };
            static const std::vector<RowKind> kTabBrow = {
                RowKind::kBrows, RowKind::kMorphBrowHeight, RowKind::kMorphBrowWidth, RowKind::kMorphBrowForward
            };
            static const std::vector<RowKind> kTabMouth = {
                RowKind::kMouthShape, RowKind::kMorphMouthHeight, RowKind::kMorphMouthForward
            };
            static const std::vector<RowKind> kTabNose = {
                RowKind::kNoseType, RowKind::kMorphNoseLength, RowKind::kMorphNoseHeight,
                RowKind::kNoseTintColor, RowKind::kNoseTintAlpha
            };
            static const std::vector<RowKind> kTabHair = {
                RowKind::kHair, RowKind::kHairColor, RowKind::kBeard
            };
            static const std::vector<RowKind> kTabMakeup = {
                RowKind::kLipColor, RowKind::kLipAlpha,
                RowKind::kCheekColor, RowKind::kCheekAlpha,
                RowKind::kLowerCheekColor, RowKind::kLowerCheekAlpha,
                RowKind::kEyelinerColor, RowKind::kEyelinerAlpha,
                RowKind::kEyeUpperColor, RowKind::kEyeUpperAlpha,
                RowKind::kEyeLowerColor, RowKind::kEyeLowerAlpha,
                RowKind::kClearMakeup
            };
            static const std::vector<RowKind> kTabFacePaint = {
                RowKind::kWarPaintStyle, RowKind::kWarPaintColor, RowKind::kWarPaintAlpha,
                RowKind::kDirtStyle, RowKind::kDirtColor, RowKind::kDirtAlpha,
                RowKind::kClearFacePaint
            };

            switch (tab) {
            case CreatorTab::kRace:      return kTabRace;
            case CreatorTab::kBody:      return kTabBody;
            case CreatorTab::kHead:      return kTabHead;
            case CreatorTab::kFace:      return kTabFace;
            case CreatorTab::kEyes:      return kTabEyes;
            case CreatorTab::kBrow:      return kTabBrow;
            case CreatorTab::kMouth:     return kTabMouth;
            case CreatorTab::kNose:      return kTabNose;
            case CreatorTab::kHair:      return kTabHair;
            case CreatorTab::kMakeup:    return kTabMakeup;
            case CreatorTab::kFacePaint: return kTabFacePaint;
            default:                     return kTabRace;
            }
        }

        // ---- Forward-declared Preset Parser & Matcher ----
        struct ParsedJSlotInfo
        {
            std::vector<RE::BGSHeadPart*> headParts;
            RE::BGSHeadPart*              facePart{ nullptr };
            RE::BGSTextureSet*            headTexture{ nullptr };
            RE::BGSColorForm*             hairColorForm{ nullptr };
            float                         weight{ -1.0f };
            bool                          isCotr{ false };
        };

        RE::TESForm* LookupFormIdentifierString(RE::TESDataHandler* a_dh, std::string_view a_ident)
        {
            if (!a_dh) return nullptr;
            const auto bar = a_ident.find('|');
            if (bar == std::string_view::npos) return nullptr;
            const std::string modName(a_ident.substr(0, bar));
            const std::string hexStr(a_ident.substr(bar + 1));
            char* endp = nullptr;
            const auto localId = static_cast<RE::FormID>(std::strtoul(hexStr.c_str(), &endp, 16));
            if (endp == hexStr.c_str()) return nullptr;
            return a_dh->LookupForm(localId, modName);
        }

        ParsedJSlotInfo ParseJSlotFile(const std::string& a_relPath)
        {
            ParsedJSlotInfo info{};
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) return info;

            std::filesystem::path fullPath = std::filesystem::path("Data") / a_relPath;
            std::ifstream f(fullPath, std::ios::binary);
            if (!f) {
                f.open(a_relPath, std::ios::binary);
                if (!f) return info;
            }
            std::string json((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

            if (auto ap = json.find("\"actor\""); ap != std::string::npos) {
                auto endActor = json.find('}', ap);
                if (endActor != std::string::npos) {
                    const std::string_view block(json.data() + ap, endActor - ap + 1);
                    if (auto wp = block.find("\"weight\""); wp != std::string_view::npos) {
                        if (auto col = block.find(':', wp); col != std::string_view::npos) {
                            info.weight = static_cast<float>(std::strtod(block.data() + col + 1, nullptr));
                        }
                    }
                    if (auto htp = block.find("\"headTexture\""); htp != std::string_view::npos) {
                        if (auto q1 = block.find('"', htp + 13); q1 != std::string::npos) {
                            if (auto q2 = block.find('"', q1 + 1); q2 != std::string::npos) {
                                if (auto* form = LookupFormIdentifierString(dh, block.substr(q1 + 1, q2 - q1 - 1))) {
                                    info.headTexture = form->As<RE::BGSTextureSet>();
                                    if (IsCotrForm(form)) info.isCotr = true;
                                }
                            }
                        }
                    }
                    if (auto hcp = block.find("\"hairColor\""); hcp != std::string::npos) {
                        if (auto col = block.find(':', hcp); col != std::string::npos) {
                            const std::uint32_t rgb = static_cast<std::uint32_t>(std::strtoul(block.data() + col + 1, nullptr, 10));
                            const std::uint8_t r = static_cast<std::uint8_t>((rgb >> 16) & 0xFF);
                            const std::uint8_t g = static_cast<std::uint8_t>((rgb >> 8)  & 0xFF);
                            const std::uint8_t b = static_cast<std::uint8_t>(rgb & 0xFF);
                            RE::BGSColorForm* best = nullptr;
                            int bestDist = 0x7FFFFFFF;
                            for (auto* cf : dh->GetFormArray<RE::BGSColorForm>()) {
                                if (!cf) continue;
                                const int dr = static_cast<int>(cf->color.red)   - r;
                                const int dg = static_cast<int>(cf->color.green) - g;
                                const int db = static_cast<int>(cf->color.blue)  - b;
                                const int dist = dr * dr + dg * dg + db * db;
                                if (dist < bestDist) {
                                    bestDist = dist;
                                    best = cf;
                                }
                            }
                            info.hairColorForm = best;
                        }
                    }
                }
            }

            if (auto hpPos = json.find("\"headParts\""); hpPos != std::string::npos) {
                const auto arrStart = json.find('[', hpPos);
                const auto arrEnd   = (arrStart != std::string::npos) ? json.find(']', arrStart) : std::string::npos;
                if (arrStart != std::string::npos && arrEnd != std::string::npos) {
                    const std::string_view arr(json.data() + arrStart, arrEnd - arrStart + 1);
                    std::size_t pos = 0;
                    while ((pos = arr.find('{', pos)) != std::string_view::npos) {
                        const auto close = arr.find('}', pos);
                        if (close == std::string_view::npos) break;
                        const std::string_view obj = arr.substr(pos, close - pos + 1);
                        if (auto fiPos = obj.find("\"formIdentifier\""); fiPos != std::string_view::npos) {
                            if (auto col = obj.find(':', fiPos + 16); col != std::string_view::npos) {
                                if (auto q1 = obj.find('"', col); q1 != std::string_view::npos) {
                                    if (auto q2 = obj.find('"', q1 + 1); q2 != std::string::npos) {
                                        if (auto* f = LookupFormIdentifierString(dh, obj.substr(q1 + 1, q2 - q1 - 1))) {
                                            if (auto* hp = f->As<RE::BGSHeadPart>()) {
                                                info.headParts.push_back(hp);
                                                if (IsCotrForm(hp)) info.isCotr = true;
                                                if (!info.facePart && hp->type.get() == RE::BGSHeadPart::HeadPartType::kFace) {
                                                    info.facePart = hp;
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        pos = close + 1;
                    }
                }
            }
            return info;
        }

        std::string DetectRaceTagFromString(const std::string& a_s)
        {
            std::string low = a_s;
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            struct TagRule { const char* k1; const char* k2; const char* label; };
            static constexpr TagRule kRules[] = {
                { "dunmer",   "dark elf", "Dark Elf" },
                { "altmer",   "high elf", "High Elf" },
                { "bosmer",   "wood elf", "Wood Elf" },
                { "orsimer",  "orc",      "Orc"      },
                { "nord",     "nord",     "Nord"     },
                { "breton",   "breton",   "Breton"   },
                { "imperial", "imperial", "Imperial" },
                { "redguard", "redguard", "Redguard" },
                { "khajiit",  "khajiit",  "Khajiit"  },
                { "argonian", "argonian", "Argonian" }
            };
            for (const auto& r : kRules) {
                if (low.find(r.k1) != std::string::npos || low.find(r.k2) != std::string::npos) {
                    return r.label;
                }
            }
            return "";
        }

        void PopulatePresetMetadataCached(RaceMenuPreset& io_rp)
        {
            if (io_rp.relPath.empty()) return;
            struct CachedMeta
            {
                bool                    hasSex{ false };
                bool                    female{ false };
                bool                    isCotr{ false };
                std::string             raceTag;
                std::vector<RE::FormID> validRaceIDs;
            };
            static std::unordered_map<std::string, CachedMeta> s_cache;

            std::string key = io_rp.relPath;
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

            auto it = s_cache.find(key);
            if (it == s_cache.end()) {
                CachedMeta m{};
                const ParsedJSlotInfo parsed = ParseJSlotFile(io_rp.relPath);
                RE::BGSHeadPart* refHP = parsed.facePart
                    ? parsed.facePart
                    : (parsed.headParts.empty() ? nullptr : parsed.headParts.front());

                if (refHP) {
                    const bool hasM = refHP->flags.all(RE::BGSHeadPart::Flag::kMale);
                    const bool hasF = refHP->flags.all(RE::BGSHeadPart::Flag::kFemale);
                    if (hasF && !hasM)      { m.hasSex = true; m.female = true;  }
                    else if (hasM && !hasF) { m.hasSex = true; m.female = false; }

                    if (refHP->validRaces) {
                        refHP->validRaces->ForEachForm([&](RE::TESForm* frm) {
                            if (auto* r = frm ? frm->As<RE::TESRace>() : nullptr) {
                                if (r->data.flags.all(RE::RACE_DATA::Flag::kPlayable)) {
                                    m.validRaceIDs.push_back(r->GetFormID());
                                }
                            }
                            return RE::BSContainer::ForEachResult::kContinue;
                        });
                    }
                }

                std::string lowRel = io_rp.relPath + " " + io_rp.stem;
                std::transform(lowRel.begin(), lowRel.end(), lowRel.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (!m.hasSex) {
                    if (lowRel.find("female") != std::string::npos)      { m.hasSex = true; m.female = true;  }
                    else if (lowRel.find("male") != std::string::npos)   { m.hasSex = true; m.female = false; }
                }

                m.isCotr  = parsed.isCotr || (lowRel.find("cotr") != std::string::npos);
                m.raceTag = DetectRaceTagFromString(lowRel);
                if (m.raceTag.empty() && m.validRaceIDs.size() <= 2 && !m.validRaceIDs.empty()) {
                    if (auto* r = RE::TESForm::LookupByID<RE::TESRace>(m.validRaceIDs.front()); r && r->GetName()) {
                        m.raceTag = r->GetName();
                    }
                }
                if (m.raceTag.empty()) m.raceTag = m.isCotr ? "COTR" : "Human";

                it = s_cache.emplace(std::move(key), std::move(m)).first;
            }

            io_rp.metaHasSex       = it->second.hasSex;
            io_rp.metaFemale       = it->second.female;
            io_rp.metaIsCotr       = it->second.isCotr;
            io_rp.metaRaceTag      = it->second.raceTag;
            io_rp.metaValidRaceIDs = it->second.validRaceIDs;
        }

        bool DoesPresetMatchCurrent(const RaceMenuPreset& a_rp, RE::FormID a_curRaceID, bool a_curRaceCotr, const char* a_curRaceName, bool a_curFemale)
        {
            if (a_rp.relPath.empty()) return true;
            if (a_rp.metaHasSex && a_rp.metaFemale != a_curFemale) return false;
            if (a_curRaceCotr != a_rp.metaIsCotr) return false;
            if (!a_rp.metaValidRaceIDs.empty() && a_curRaceID != 0) {
                bool found = false;
                for (auto fid : a_rp.metaValidRaceIDs) {
                    if (fid == a_curRaceID) { found = true; break; }
                }
                if (!found) return false;
            } else if (!a_rp.metaRaceTag.empty() &&
                       _stricmp(a_rp.metaRaceTag.c_str(), "Human") != 0 &&
                       _stricmp(a_rp.metaRaceTag.c_str(), "COTR") != 0 &&
                       a_curRaceName && *a_curRaceName) {
                std::string curTag = DetectRaceTagFromString(a_curRaceName);
                if (!curTag.empty() && _stricmp(curTag.c_str(), a_rp.metaRaceTag.c_str()) != 0) {
                    return false;
                }
            }
            return true;
        }

        std::string FormatPresetBadge(const RaceMenuPreset& a_rp)
        {
            if (a_rp.relPath.empty()) return "Active";
            std::string b = a_rp.metaHasSex ? (a_rp.metaFemale ? "Female" : "Male") : "Any Body";
            b += " | ";
            b += (a_rp.metaIsCotr ? "COTR" : "Vanilla");
            if (!a_rp.metaRaceTag.empty() &&
                _stricmp(a_rp.metaRaceTag.c_str(), "COTR") != 0 &&
                _stricmp(a_rp.metaRaceTag.c_str(), "Human") != 0) {
                b += " | ";
                b += a_rp.metaRaceTag;
            }
            return b;
        }

        void RefreshCatalogOnMainThread(int a_pid, RE::Actor* a_actor, PlayerCreatorState& st)
        {
            if (!a_actor) return;
            auto* npc = a_actor->GetActorBase();
            auto* dh  = RE::TESDataHandler::GetSingleton();
            if (!npc || !dh) return;

            auto* curRace = a_actor->GetRace();
            st.isFemale = npc->IsFemale();
            st.weight   = npc->weight;
            st.height   = std::clamp(npc->height > 0.1f ? npc->height : 1.0f, 0.75f, 1.25f);

            const int sx = st.isFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
            auto* frd = curRace ? curRace->faceRelatedData[sx] : nullptr;

            if (npc->faceData) {
                for (std::size_t i = 0; i < kMorphDefs.size(); ++i) {
                    const float mv = npc->faceData->morphs[kMorphDefs[i].morphIndex];
                    st.morphs[i] = std::isfinite(mv) ? std::clamp(mv, -1.0f, 1.0f) : 0.0f;
                }
                const int ePart = npc->faceData->parts[RE::TESNPC::FaceData::Parts::kEyes];
                const int mPart = npc->faceData->parts[RE::TESNPC::FaceData::Parts::kMouth];
                const int nPart = npc->faceData->parts[RE::TESNPC::FaceData::Parts::kNose];
                st.eyeShape   = (ePart >= 0) ? ePart : 0;
                st.mouthShape = (mPart >= 0) ? mPart : 0;
                st.noseType   = (nPart >= 0) ? nPart : 0;
            } else {
                st.morphs.fill(0.0f);
                st.eyeShape = st.mouthShape = st.noseType = 0;
            }

            st.cat = {};

            if (frd) {
                const int maxE = static_cast<int>(frd->numFlagsSet[RE::TESRace::FaceRelatedData::kEyes]);
                const int maxM = static_cast<int>(frd->numFlagsSet[RE::TESRace::FaceRelatedData::kLips]);
                const int maxN = static_cast<int>(frd->numFlagsSet[RE::TESRace::FaceRelatedData::kNose]);
                st.cat.eyeShapeCount   = (maxE > 0) ? std::clamp(maxE, 6, 36) : 16;
                st.cat.mouthShapeCount = (maxM > 0) ? std::clamp(maxM, 6, 36) : 16;
                st.cat.noseTypeCount   = (maxN > 0) ? std::clamp(maxN, 6, 40) : 20;
                st.eyeShape   = std::clamp(st.eyeShape,   0, st.cat.eyeShapeCount   - 1);
                st.mouthShape = std::clamp(st.mouthShape, 0, st.cat.mouthShapeCount - 1);
                st.noseType   = std::clamp(st.noseType,   0, st.cat.noseTypeCount   - 1);
            }

            // 1. Playable Races (Vanilla first, COR_AllRace / COTR clearly tagged)
            struct RaceSortEntry
            {
                RE::FormID  formID;
                std::string name;
                bool        isCotr;
            };
            std::vector<RaceSortEntry> raceList;
            for (auto* r : dh->GetFormArray<RE::TESRace>()) {
                if (!r || !r->data.flags.all(RE::RACE_DATA::Flag::kPlayable)) continue;
                const char* nm = r->GetName();
                if (!nm || !*nm) continue;
                const bool cotr = IsCotrForm(r);
                std::string label = nm;
                if (cotr && label.find("COTR") == std::string::npos) {
                    label += " (COTR)";
                }
                raceList.push_back({ r->GetFormID(), std::move(label), cotr });
            }
            std::sort(raceList.begin(), raceList.end(), [](const RaceSortEntry& a, const RaceSortEntry& b) {
                if (a.isCotr != b.isCotr) return !a.isCotr;
                return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
            });
            const RE::FormID curRaceID = curRace ? curRace->GetFormID() : 0;
            st.raceIdx = 0;
            for (std::size_t i = 0; i < raceList.size(); ++i) {
                if (raceList[i].formID == curRaceID) st.raceIdx = static_cast<int>(i);
                st.cat.races.push_back({ raceList[i].formID, std::move(raceList[i].name) });
            }

            // 2. Real RaceMenu .jslot Presets (parsed once via cache for Modal Picker!)
            auto toLowerStr = [](std::string s) {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };
            auto trimStr = [](std::string s) {
                auto isSp = [](unsigned char c) { return std::isspace(c) || c == '_' || c == '-'; };
                while (!s.empty() && isSp(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
                while (!s.empty() && isSp(static_cast<unsigned char>(s.back())))  s.pop_back();
                return s;
            };
            auto findNextUnusedOro = [&](const std::vector<RaceMenuPreset>& existing, int& nextNum) -> std::string {
                for (;;) {
                    char cand[32];
                    std::snprintf(cand, sizeof(cand), "Oroborous %d", nextNum++);
                    bool used = false;
                    for (const auto& e : existing) {
                        if (_stricmp(e.displayName.c_str(), cand) == 0) { used = true; break; }
                    }
                    if (!used) return std::string(cand);
                }
            };
            auto normalizePresetName = [&](const std::string& rawStem, int& nextOroNum, const std::vector<RaceMenuPreset>& existing) -> std::string {
                std::string s = rawStem;
                const std::string low = toLowerStr(s);
                if (low.find("oroborous") == 0) {
                    std::string tail = trimStr(s.substr(9));
                    if (!tail.empty()) return "Oroborous " + tail;
                }
                if (low.find("prisoner_alyslc") != std::string::npos ||
                    low.find("charselect_") != std::string::npos ||
                    low == "preset" || low == "aaaaaa" || low == "yerz" ||
                    low.find("player") == 0) {
                    return findNextUnusedOro(existing, nextOroNum);
                }
                std::replace(s.begin(), s.end(), '_', ' ');
                s = trimStr(s);

                static constexpr const char* kPrefixes[] = {
                    "Monkey - ", "Monkey ", "Cotr ", "COtR ", "BG3 ",
                    "F Altmer - ", "M Altmer - ", "F Argonian - ", "M Argonian - ",
                    "F Bosmer - ", "M Bosmer - ", "F Breton - ", "M Breton - ",
                    "F Dunmer - ", "M Dunmer - ", "F Imperial - ", "M Imperial - ",
                    "F Khajiit - ", "M Khajiit - ", "F Nord - ", "M Nord - ",
                    "F Orsimer - ", "M Orsimer - ", "F Redguard - ", "M Redguard - ",
                    "Female ", "Male "
                };
                for (bool changed = true; changed; ) {
                    changed = false;
                    const std::string sl = toLowerStr(s);
                    for (const char* pfx : kPrefixes) {
                        const std::string pl = toLowerStr(pfx);
                        if (sl.size() > pl.size() && sl.compare(0, pl.size(), pl) == 0) {
                            s = trimStr(s.substr(pl.size()));
                            changed = true;
                            break;
                        }
                    }
                }
                {
                    const std::string sl = toLowerStr(s);
                    if (auto pos = sl.find(" by "); pos != std::string::npos && pos > 1) {
                        s = trimStr(s.substr(0, pos));
                    }
                }
                static constexpr const char* kSuffixes[] = {
                    " - cotr female", " cotr female", " - cotr male", " cotr male",
                    " - final", " final", " preset",
                    " - altmer", " - argonian", " - bosmer", " - breton", " - dunmer",
                    " - imperial", " - khajiit", " - nord", " - orsimer", " - redguard",
                    " altmer", " argonian", " bosmer", " breton", " dunmer",
                    " imperial", " khajiit", " nord", " orsimer", " redguard",
                    " female", " male", " cotr"
                };
                for (bool changed = true; changed; ) {
                    changed = false;
                    const std::string sl = toLowerStr(s);
                    for (const char* sfx : kSuffixes) {
                        const std::string sfxL = toLowerStr(sfx);
                        if (sl.size() > sfxL.size() &&
                            sl.compare(sl.size() - sfxL.size(), sfxL.size(), sfxL) == 0) {
                            s = trimStr(s.substr(0, s.size() - sfxL.size()));
                            changed = true;
                            break;
                        }
                    }
                }
                if (s.empty()) {
                    return findNextUnusedOro(existing, nextOroNum);
                }
                s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
                return s;
            };

            std::set<std::string> seenPresetPaths;
            std::vector<RaceMenuPreset> discovered;
            int nextOroNum = 1;

            auto findTintForPreset = [](const std::filesystem::path& jslotPath, const std::string& stem) -> std::string {
                std::error_code ec;
                const std::filesystem::path expDds = std::filesystem::path("Data\\Textures\\CharGen\\Exported") / (stem + ".dds");
                if (std::filesystem::exists(expDds, ec)) {
                    return std::string("Textures\\CharGen\\Exported\\") + stem + ".dds";
                }
                const std::filesystem::path cgDds = std::filesystem::path("Data\\SKSE\\Plugins\\CharGen") / (stem + ".dds");
                if (std::filesystem::exists(cgDds, ec)) {
                    return std::string("SKSE\\Plugins\\CharGen\\") + stem + ".dds";
                }
                const std::filesystem::path siblingDds = jslotPath.parent_path() / (stem + ".dds");
                if (std::filesystem::exists(siblingDds, ec)) {
                    std::string r = siblingDds.string();
                    if (r.size() > 5 && _strnicmp(r.c_str(), "Data\\", 5) == 0) r.erase(0, 5);
                    return r;
                }
                return "";
            };

            const std::filesystem::path scanRoots[2] = {
                "Data\\SKSE\\Plugins\\CharGen\\Exported",
                "Data\\SKSE\\Plugins\\CharGen\\Presets"
            };
            for (const auto& root : scanRoots) {
                std::error_code ec;
                if (!std::filesystem::exists(root, ec)) continue;
                for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
                     it != end && !ec; it.increment(ec)) {
                    if (!it->is_regular_file(ec)) continue;
                    const auto& p = it->path();
                    if (_stricmp(p.extension().string().c_str(), ".jslot") != 0) continue;
                    const std::string stem = p.stem().string();
                    if (_strnicmp(stem.c_str(), "_oro_tmp_", 9) == 0) continue;
                    const auto sz = it->file_size(ec);
                    if (ec || sz < 32) continue;

                    std::string rel = p.string();
                    std::replace(rel.begin(), rel.end(), '/', '\\');
                    if (rel.size() > 5 && _strnicmp(rel.c_str(), "Data\\", 5) == 0) rel.erase(0, 5);
                    const std::string key = toLowerStr(rel);
                    if (!seenPresetPaths.insert(key).second) continue;

                    RaceMenuPreset rp{};
                    rp.stem        = stem;
                    rp.relPath     = rel;
                    rp.tintRelPath = findTintForPreset(p, stem);
                    rp.displayName = normalizePresetName(stem, nextOroNum, discovered);
                    PopulatePresetMetadataCached(rp);
                    discovered.push_back(std::move(rp));
                }
            }

            std::sort(discovered.begin(), discovered.end(), [&](const RaceMenuPreset& a, const RaceMenuPreset& b) {
                const bool aOro = (_strnicmp(a.displayName.c_str(), "Oroborous ", 10) == 0);
                const bool bOro = (_strnicmp(b.displayName.c_str(), "Oroborous ", 10) == 0);
                if (aOro != bOro) return aOro;
                if (aOro && bOro) {
                    const int na = std::atoi(a.displayName.c_str() + 10);
                    const int nb = std::atoi(b.displayName.c_str() + 10);
                    if (na != nb) return na < nb;
                }
                return _stricmp(a.displayName.c_str(), b.displayName.c_str()) < 0;
            });
            st.cat.presets = std::move(discovered);

            // 3. Playable Voice Types matching sex
            auto* curVoice = npc->voiceType;
            if (!curVoice && curRace) curVoice = curRace->defaultVoiceTypes[sx];
            st.voiceIdx = 0;
            for (auto* vt : dh->GetFormArray<RE::BGSVoiceType>()) {
                if (!vt) continue;
                if (!vt->data.flags.all(RE::VOICE_TYPE_DATA::Flag::kAllowDefaultDialogue)) continue;
                const bool vtFemale = vt->data.flags.all(RE::VOICE_TYPE_DATA::Flag::kFemale);
                if (vtFemale != st.isFemale) continue;
                if (vt == curVoice) st.voiceIdx = static_cast<int>(st.cat.voices.size());
                st.cat.voices.push_back({ vt->GetFormID(), CleanPartName(vt, "Voice", static_cast<int>(st.cat.voices.size())) });
                if (st.cat.voices.size() >= 36) break;
            }

            // 4. Playable HeadParts for race & sex
            auto* curHair  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kHair);
            auto* curEyes  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kEyes);
            auto* curBrows = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kEyebrows);
            auto* curBeard = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kFacialHair);
            auto* curScar  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kScar);

            st.cat.beards.push_back({ 0, "None" });
            st.cat.scars.push_back({ 0, "None" });
            st.hairIdx = st.eyesIdx = st.browsIdx = st.beardIdx = st.scarIdx = 0;

            for (auto* hp : dh->GetFormArray<RE::BGSHeadPart>()) {
                if (!IsHeadPartValidFor(hp, curRace, st.isFemale)) continue;
                switch (hp->type.get()) {
                case RE::BGSHeadPart::HeadPartType::kHair:
                    if (hp == curHair) st.hairIdx = static_cast<int>(st.cat.hairs.size());
                    st.cat.hairs.push_back({ hp->GetFormID(), CleanPartName(hp, "Hair", static_cast<int>(st.cat.hairs.size())) });
                    break;
                case RE::BGSHeadPart::HeadPartType::kEyes:
                    if (hp == curEyes) st.eyesIdx = static_cast<int>(st.cat.eyes.size());
                    st.cat.eyes.push_back({ hp->GetFormID(), CleanPartName(hp, "Eyes", static_cast<int>(st.cat.eyes.size())) });
                    break;
                case RE::BGSHeadPart::HeadPartType::kEyebrows:
                    if (hp == curBrows) st.browsIdx = static_cast<int>(st.cat.brows.size());
                    st.cat.brows.push_back({ hp->GetFormID(), CleanPartName(hp, "Brows", static_cast<int>(st.cat.brows.size())) });
                    break;
                case RE::BGSHeadPart::HeadPartType::kFacialHair:
                    if (hp == curBeard) st.beardIdx = static_cast<int>(st.cat.beards.size());
                    st.cat.beards.push_back({ hp->GetFormID(), CleanPartName(hp, "Beard", static_cast<int>(st.cat.beards.size())) });
                    break;
                case RE::BGSHeadPart::HeadPartType::kScar:
                    if (hp == curScar) st.scarIdx = static_cast<int>(st.cat.scars.size());
                    st.cat.scars.push_back({ hp->GetFormID(), CleanPartName(hp, "Scar", static_cast<int>(st.cat.scars.size())) });
                    break;
                default: break;
                }
            }

            // 5. Playable Hair Colors (with true RGB swatches)
            auto* curCol = (npc->headRelatedData && npc->headRelatedData->hairColor) ? npc->headRelatedData->hairColor : nullptr;
            st.hairColorIdx = 0;
            for (auto* cf : dh->GetFormArray<RE::BGSColorForm>()) {
                if (!cf || !cf->IsPlayable()) continue;
                if (cf == curCol) st.hairColorIdx = static_cast<int>(st.cat.hairColors.size());
                NamedForm nf{};
                nf.formID = cf->GetFormID();
                nf.r = cf->color.red; nf.g = cf->color.green; nf.b = cf->color.blue;
                nf.hasColor = true;
                nf.name = DescribeRGBColor(nf.r, nf.g, nf.b, cf->GetName());
                st.cat.hairColors.push_back(std::move(nf));
            }

            // 6. Face Complexions
            st.cat.complexions.push_back({ 0, "Race Default" });
            st.complexionIdx = 0;
            if (frd && frd->faceDetailsTextureSets) {
                auto* curFD = npc->headRelatedData ? npc->headRelatedData->faceDetails : nullptr;
                int cidx = 0;
                for (auto* ts : *frd->faceDetailsTextureSets) {
                    if (!ts) continue;
                    ++cidx;
                    if (ts == curFD) st.complexionIdx = static_cast<int>(st.cat.complexions.size());
                    char cb[48];
                    std::snprintf(cb, sizeof(cb), "Complexion %d", cidx);
                    st.cat.complexions.push_back({ ts->GetFormID(), cb });
                }
            }

            // 7. Tint Masks (War Paint, Dirt, Makeup, Nose Tint, Laugh Lines) from frd->tintMasks
            for (int b = 0; b < static_cast<int>(TintBucket::kCount); ++b) {
                st.cat.tintAssets[b].clear();
                if (kTintSpecs[b].hasNoneOption) {
                    st.cat.tintAssets[b].push_back({ 0, "None", "", nullptr });
                }
                st.tints[b] = TintSlotState{};
            }
            if (frd && frd->tintMasks) {
                for (auto* ta : *frd->tintMasks) {
                    if (!ta) continue;
                    const auto stEnum = ta->texture.skinTone.get();
                    if (stEnum == SkinToneEnum::kSkinTone || stEnum == SkinToneEnum::kNone) continue;
                    for (int b = 0; b < static_cast<int>(TintBucket::kCount); ++b) {
                        if (kTintSpecs[b].skinTone != stEnum) continue;
                        const char* rawTex = ta->texture.file.textureName.c_str();
                        std::string label;
                        if (rawTex && *rawTex) {
                            std::filesystem::path tp(rawTex);
                            label = BeautifyEditorOrName(tp.stem().string());
                        }
                        if (label.empty()) {
                            char tb[32];
                            std::snprintf(tb, sizeof(tb), "Style %zu", st.cat.tintAssets[b].size() + 1);
                            label = tb;
                        }
                        st.cat.tintAssets[b].push_back({
                            ta->texture.index,
                            std::move(label),
                            rawTex ? std::string(rawTex) : std::string(),
                            &ta->texture.file
                        });
                        break;
                    }
                }
            }

            // Initialize active tint UI state from npc->tintLayers (or PlayerCharacter tintList)
            if (npc->tintLayers) {
                for (auto* lyr : *npc->tintLayers) {
                    if (!lyr || lyr->interpolationValue == 0) continue;
                    for (int b = 0; b < static_cast<int>(TintBucket::kCount); ++b) {
                        for (std::size_t si = 0; si < st.cat.tintAssets[b].size(); ++si) {
                            const auto& entry = st.cat.tintAssets[b][si];
                            if (entry.tintIndex == lyr->tintIndex && entry.texPtr != nullptr) {
                                st.tints[b].styleIdx = static_cast<int>(si);
                                st.tints[b].alpha    = std::clamp(lyr->GetInterpolationValue(), 0.0f, 1.0f);
                                st.tints[b].colorIdx = FindNearestTintColorIdx(lyr->tintColor.red, lyr->tintColor.green, lyr->tintColor.blue);
                            }
                        }
                    }
                }
            }

            st.catalogDirty = false;
            logger::info("[OroborousCC] P{} catalog loaded: {} races, {} presets, {} hairs, {} paint, {} dirt",
                a_pid + 1, st.cat.races.size(), st.cat.presets.size(), st.cat.hairs.size(),
                st.cat.tintAssets[static_cast<int>(TintBucket::kWarPaint)].size(),
                st.cat.tintAssets[static_cast<int>(TintBucket::kDirt)].size());
        }

        template <class Pred>
        void RemoveHeadPartsInPlace(RE::TESNPC* a_npc, Pred&& a_shouldRemove)
        {
            if (!a_npc || !a_npc->headParts || a_npc->numHeadParts <= 0) return;
            int write = 0;
            for (int i = 0; i < static_cast<int>(a_npc->numHeadParts); ++i) {
                auto* hp = a_npc->headParts[i];
                if (!hp || a_shouldRemove(hp)) continue;
                a_npc->headParts[write++] = hp;
            }
            for (int i = write; i < static_cast<int>(a_npc->numHeadParts); ++i) {
                a_npc->headParts[i] = nullptr;
            }
            a_npc->numHeadParts = static_cast<std::int8_t>(write);
        }

        RE::BGSHeadPart* FindBestHeadPartFor(
            RE::TESDataHandler* a_dh, RE::TESRace* a_race, bool a_female,
            RE::BGSHeadPart::HeadPartType a_type, bool a_requirePlayable, bool a_wantCotr)
        {
            const bool strictlyCotr = (a_type == RE::BGSHeadPart::HeadPartType::kFace ||
                                       a_type == RE::BGSHeadPart::HeadPartType::kMisc);
            auto sexAndRaceOk = [&](RE::BGSHeadPart* hp) -> bool {
                if (!hp || hp->IsExtraPart() || hp->type.get() != a_type) return false;
                if (!a_wantCotr && IsCotrForm(hp)) return false;
                if (a_wantCotr && strictlyCotr && !IsCotrForm(hp)) return false;
                const bool hasM = hp->flags.all(RE::BGSHeadPart::Flag::kMale);
                const bool hasF = hp->flags.all(RE::BGSHeadPart::Flag::kFemale);
                if (hasM || hasF) {
                    if (a_female && !hasF) return false;
                    if (!a_female && !hasM) return false;
                }
                if (hp->validRaces && a_race && !hp->validRaces->HasForm(a_race)) return false;
                return true;
            };

            if (a_race) {
                const auto sex = a_female ? RE::SEX::kFemale : RE::SEX::kMale;
                if (auto* hp = a_race->GetHeadPartByType(a_type, sex)) {
                    if (sexAndRaceOk(hp)) return hp;
                }
            }
            if (!a_dh) return nullptr;
            RE::BGSHeadPart* fallbackExplicitSex = nullptr;
            RE::BGSHeadPart* fallbackAny         = nullptr;
            for (auto* hp : a_dh->GetFormArray<RE::BGSHeadPart>()) {
                if (!sexAndRaceOk(hp)) continue;
                if (a_requirePlayable && !hp->flags.all(RE::BGSHeadPart::Flag::kPlayable)) continue;
                const bool hasM = hp->flags.all(RE::BGSHeadPart::Flag::kMale);
                const bool hasF = hp->flags.all(RE::BGSHeadPart::Flag::kFemale);
                const bool explicitSex = a_female ? (hasF && !hasM) : (hasM && !hasF);
                const bool cotrMatch   = (IsCotrForm(hp) == a_wantCotr);
                if (cotrMatch && explicitSex) return hp;
                if (cotrMatch && !fallbackExplicitSex) fallbackExplicitSex = hp;
                if (explicitSex && !fallbackExplicitSex) fallbackExplicitSex = hp;
                if (!fallbackAny) fallbackAny = hp;
            }
            return fallbackExplicitSex ? fallbackExplicitSex : fallbackAny;
        }

        void ClearNpcFaceAndHeadParts(RE::Actor* a_actor, RE::TESNPC* a_npc)
        {
            if (!a_npc) return;
            a_npc->faceNPC = nullptr;
            if (a_npc->headParts && a_npc->numHeadParts > 0) {
                for (int i = 0; i < static_cast<int>(a_npc->numHeadParts); ++i) {
                    a_npc->headParts[i] = nullptr;
                }
                a_npc->numHeadParts = 0;
            }
            if (a_npc->faceData) {
                std::fill(std::begin(a_npc->faceData->morphs), std::end(a_npc->faceData->morphs), 0.0f);
                std::fill(std::begin(a_npc->faceData->parts),  std::end(a_npc->faceData->parts),  0);
            }
            if (a_npc->tintLayers) {
                a_npc->tintLayers->clear();
            }
            if (auto* pc = RE::PlayerCharacter::GetSingleton(); a_actor == pc) {
                if (auto* tlist = pc->GetTintList()) {
                    for (auto* tm : *tlist) {
                        if (tm && tm->type.get() != RE::TintMask::Type::kSkinTone) {
                            tm->alpha = 0.0f;
                        }
                    }
                }
            }
            if (a_npc->headRelatedData) {
                a_npc->headRelatedData->faceDetails = nullptr;
            }
        }

        void ApplySexAndRaceHeadParts(RE::Actor* a_actor, RE::TESNPC* a_npc, RE::TESRace* a_race, bool a_female)
        {
            if (!a_npc) return;
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) return;

            if (a_actor) {
                EraseSkeeActorAppearance(a_actor);
            }
            ClearNpcFaceAndHeadParts(a_actor, a_npc);

            const bool wantCotr = IsCotrForm(a_race);
            const int sx = a_female ? RE::SEXES::kFemale : RE::SEXES::kMale;
            auto* frd = a_race ? a_race->faceRelatedData[sx] : nullptr;

            RE::TESNPC* preset = nullptr;
            if (frd && frd->presetNPCs) {
                for (auto* p : *frd->presetNPCs) {
                    if (p && p->IsFemale() == a_female) {
                        preset = p;
                        break;
                    }
                }
            }
            if (!preset) {
                for (auto* other : dh->GetFormArray<RE::TESNPC>()) {
                    if (!other || !other->IsPreset()) continue;
                    if (a_race && other->GetRace() != a_race) continue;
                    if (other->IsFemale() == a_female) {
                        preset = other;
                        break;
                    }
                }
            }

            if (preset) {
                if (preset->headParts && preset->numHeadParts > 0) {
                    for (int i = 0; i < preset->numHeadParts; ++i) {
                        auto* hp = preset->headParts[i];
                        if (!hp || hp->IsExtraPart()) continue;
                        if (a_female && hp->type.get() == RE::BGSHeadPart::HeadPartType::kFacialHair) continue;
                        if (!wantCotr && IsCotrForm(hp)) continue;
                        a_npc->ChangeHeadPart(hp);
                    }
                }
                if (preset->headRelatedData && preset->headRelatedData->faceDetails) {
                    a_npc->SetFaceTexture(preset->headRelatedData->faceDetails);
                }
                if (preset->headRelatedData && preset->headRelatedData->hairColor) {
                    a_npc->SetHairColor(preset->headRelatedData->hairColor);
                }
                if (preset->faceData && a_npc->faceData) {
                    *a_npc->faceData = *preset->faceData;
                }
                a_npc->bodyTintColor = preset->bodyTintColor;
            }

            struct SlotSpec { RE::BGSHeadPart::HeadPartType type; bool requirePlayable; };
            static constexpr std::array<SlotSpec, 5> kCoreSlots = {{
                { RE::BGSHeadPart::HeadPartType::kFace,     false },
                { RE::BGSHeadPart::HeadPartType::kMisc,     false },
                { RE::BGSHeadPart::HeadPartType::kEyes,     true  },
                { RE::BGSHeadPart::HeadPartType::kEyebrows, true  },
                { RE::BGSHeadPart::HeadPartType::kHair,     true  }
            }};
            for (const auto& sl : kCoreSlots) {
                auto* cur = a_npc->GetHeadPartByType(sl.type);
                bool ok = false;
                if (cur) {
                    const bool hasM = cur->flags.all(RE::BGSHeadPart::Flag::kMale);
                    const bool hasF = cur->flags.all(RE::BGSHeadPart::Flag::kFemale);
                    const bool sexOk = !(hasM || hasF) || (a_female ? hasF : hasM);
                    const bool raceOk = !cur->validRaces || !a_race || cur->validRaces->HasForm(a_race);
                    const bool cotrOk = wantCotr ? true : !IsCotrForm(cur);
                    ok = sexOk && raceOk && cotrOk;
                }
                if (!ok) {
                    if (auto* rep = FindBestHeadPartFor(dh, a_race, a_female, sl.type, sl.requirePlayable, wantCotr)) {
                        a_npc->ChangeHeadPart(rep);
                    }
                }
            }

            if (frd) {
                if (frd->defaultFaceDetailsTextureSet && (!a_npc->headRelatedData || !a_npc->headRelatedData->faceDetails)) {
                    a_npc->SetFaceTexture(frd->defaultFaceDetailsTextureSet);
                }
                if (frd->defaultHairColor && (!a_npc->headRelatedData || !a_npc->headRelatedData->hairColor)) {
                    a_npc->SetHairColor(frd->defaultHairColor);
                }
            }
            if (a_race && a_race->defaultVoiceTypes[sx]) {
                a_npc->voiceType = a_race->defaultVoiceTypes[sx];
            }
        }

        void ApplyTintBucketToActor(
            RE::Actor* a_actor,
            RE::TESNPC* a_npc,
            TintBucket a_bucket,
            const std::vector<TintAssetEntry>& a_bucketAssets,
            int a_styleIdx,
            const SkinPreset& a_color,
            float a_alpha)
        {
            if (!a_actor || !a_npc) return;
            const auto& spec = kTintSpecs[static_cast<int>(a_bucket)];

            const TintAssetEntry* chosen = nullptr;
            if (a_styleIdx >= 0 && a_styleIdx < static_cast<int>(a_bucketAssets.size()) && a_alpha > 0.005f) {
                if (a_bucketAssets[a_styleIdx].texPtr != nullptr) {
                    chosen = &a_bucketAssets[a_styleIdx];
                }
            }

            // 1. Ensure npc->tintLayers exists cleanly via Skyrim's MemoryManager allocator
            if (!a_npc->tintLayers && chosen) {
                if (auto* arr = RE::calloc<RE::BSTArray<RE::TESNPC::Layer*>>(1)) {
                    std::construct_at(arr);
                    a_npc->tintLayers = arr;
                }
            }
            if (a_npc->tintLayers) {
                for (auto* lyr : *a_npc->tintLayers) {
                    if (!lyr) continue;
                    for (const auto& entry : a_bucketAssets) {
                        if (entry.texPtr && lyr->tintIndex == entry.tintIndex) {
                            lyr->interpolationValue = 0;
                        }
                    }
                }
                if (chosen) {
                    RE::TESNPC::Layer* target = nullptr;
                    for (auto* lyr : *a_npc->tintLayers) {
                        if (lyr && lyr->tintIndex == chosen->tintIndex) {
                            target = lyr;
                            break;
                        }
                    }
                    if (!target) {
                        target = RE::calloc<RE::TESNPC::Layer>(1);
                        if (target) {
                            a_npc->tintLayers->push_back(target);
                        }
                    }
                    if (target) {
                        target->tintColor.red   = a_color.r;
                        target->tintColor.green = a_color.g;
                        target->tintColor.blue  = a_color.b;
                        target->tintColor.alpha = 255;
                        target->tintIndex       = chosen->tintIndex;
                        target->preset          = 0xFFFF;
                        target->interpolationValue = static_cast<std::uint16_t>(std::clamp(std::lround(a_alpha * 100.0f), 0L, 100L));
                    }
                }
            }

            // 2. Also update PlayerCharacter::GetTintList() live masks for P1!
            if (auto* pc = RE::PlayerCharacter::GetSingleton(); a_actor == pc) {
                if (auto* tlist = pc->GetTintList()) {
                    for (auto* tm : *tlist) {
                        if (!tm || tm->type.get() != spec.maskType) continue;
                        bool match = false;
                        if (chosen) {
                            if (tm->texture == chosen->texPtr) {
                                match = true;
                            } else if (tm->texture && !chosen->texPath.empty() &&
                                       _stricmp(tm->texture->textureName.c_str(), chosen->texPath.c_str()) == 0) {
                                match = true;
                            }
                        }
                        if (match) {
                            tm->color.red   = a_color.r;
                            tm->color.green = a_color.g;
                            tm->color.blue  = a_color.b;
                            tm->color.alpha = 255;
                            tm->alpha       = std::clamp(a_alpha, 0.0f, 1.0f);
                        } else {
                            tm->alpha = 0.0f;
                        }
                    }
                }
            }
        }

        void AcquireSkeeOnce()
        {
            if (g_skeeQueried.exchange(true, std::memory_order_acq_rel)) return;
            auto* msgIntfc = SKSE::GetMessagingInterface();
            if (!msgIntfc) return;
            Skee::InterfaceExchangeMessage msg{};
            if (msgIntfc->Dispatch(Skee::InterfaceExchangeMessage::kMessage_ExchangeInterface, &msg, sizeof(msg), "SKEE") && msg.interfaceMap) {
                g_skeePreset    = static_cast<Skee::IPresetInterface*>   (msg.interfaceMap->QueryInterface("Preset"));
                g_skeeOverlay   = static_cast<Skee::IOverlayInterface*>  (msg.interfaceMap->QueryInterface("Overlay"));
                g_skeeUpdateMgr = static_cast<Skee::IActorUpdateManager*>(msg.interfaceMap->QueryInterface("ActorUpdateManager"));
            }
            logger::info("[OroborousCC] SKEE interfaces: Preset={} Overlay={} ActorUpdateMgr={}",
                g_skeePreset != nullptr, g_skeeOverlay != nullptr, g_skeeUpdateMgr != nullptr);
        }

        RE::TESRace* PickTargetRaceForPreset(
            RE::BGSHeadPart* a_faceHP, bool a_wantCotr, const std::string& a_stemHint, RE::TESRace* a_curRace)
        {
            auto* dh = RE::TESDataHandler::GetSingleton();
            if (!dh) return a_curRace;

            auto matchesCurrentNeeds = [&](RE::TESRace* r, bool checkValidRaces) -> bool {
                if (!r || !r->data.flags.all(RE::RACE_DATA::Flag::kPlayable)) return false;
                if (IsCotrForm(r) != a_wantCotr) return false;
                if (checkValidRaces && a_faceHP && a_faceHP->validRaces && !a_faceHP->validRaces->HasForm(r)) return false;
                return true;
            };

            if (matchesCurrentNeeds(a_curRace, true)) return a_curRace;

            std::string lowHint = a_stemHint;
            std::transform(lowHint.begin(), lowHint.end(), lowHint.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            const char* curNm = (a_curRace && a_curRace->GetName()) ? a_curRace->GetName() : "";

            for (int pass = 0; pass < 2; ++pass) {
                const bool checkValid = (pass == 0);
                RE::TESRace* firstPlayable = nullptr;
                RE::TESRace* hintMatch     = nullptr;
                RE::TESRace* curNameMatch  = nullptr;

                for (auto* r : dh->GetFormArray<RE::TESRace>()) {
                    if (!matchesCurrentNeeds(r, checkValid)) continue;
                    if (!firstPlayable) firstPlayable = r;

                    std::string rName = r->GetName() ? r->GetName() : "";
                    std::string rEd   = r->GetFormEditorID() ? r->GetFormEditorID() : "";
                    std::string rLow  = rName + " " + rEd;
                    std::transform(rLow.begin(), rLow.end(), rLow.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

                    static constexpr std::pair<const char*, const char*> kRaceKeys[] = {
                        { "bosmer",   "wood" },
                        { "altmer",   "high" },
                        { "dunmer",   "dark" },
                        { "orsimer",  "orc"  },
                        { "nord",     "nord" },
                        { "breton",   "breton" },
                        { "imperial", "imperial" },
                        { "redguard", "redguard" },
                        { "khajiit",  "khajiit" },
                        { "argonian", "argonian" }
                    };
                    for (const auto& [k1, k2] : kRaceKeys) {
                        if ((lowHint.find(k1) != std::string::npos || lowHint.find(k2) != std::string::npos) &&
                            (rLow.find(k1)    != std::string::npos || rLow.find(k2)    != std::string::npos)) {
                            hintMatch = r;
                            break;
                        }
                    }
                    if (hintMatch) break;
                    if (!curNameMatch && curNm[0] && r->GetName() && _stricmp(r->GetName(), curNm) == 0) {
                        curNameMatch = r;
                    }
                }
                if (hintMatch)     return hintMatch;
                if (curNameMatch)  return curNameMatch;
                if (firstPlayable) return firstPlayable;
            }
            return a_curRace;
        }

        void MarkNpcAppearanceDirty(RE::TESNPC* a_npc)
        {
            if (!a_npc) return;
            a_npc->AddChange(
                RE::TESNPC::ChangeFlags::kBaseData |
                RE::TESNPC::ChangeFlags::kGender |
                RE::TESNPC::ChangeFlags::kRace |
                RE::TESNPC::ChangeFlags::kFace);
        }

        void ApplyMutationOnMainThread(const MutateReq& req)
        {
            auto* actor = GetCoopActor(req.pid);
            if (!actor) return;
            auto* npc = actor->GetActorBase();
            if (!npc) return;

            if (req.openFullRaceMenu && req.pid == 0) {
                {
                    std::scoped_lock lk(g_ccMtx);
                    g_cc[0].open = false;
                    g_open0.store(false, std::memory_order_relaxed);
                }
                OroborousLobby::Get().AllowVanillaRaceMenuOnce();
                if (auto* uiq = RE::UIMessageQueue::GetSingleton()) {
                    uiq->AddMessage(RE::RaceSexMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                }
                return;
            }

            bool needReset3D = false;
            std::vector<WornArmorEntry> savedWorn;
            bool needRestoreWorn = false;

            if (!req.randomize && req.kind == RowKind::kRace) {
                RE::FormID raceID = 0;
                std::string raceName;
                bool isFemale = false;
                bool stepped = false;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    const int count = static_cast<int>(st.cat.races.size());
                    if (count > 0) {
                        st.raceIdx = (st.raceIdx + req.delta + count * 4) % count;
                        stepped = true;
                        raceID = st.cat.races[st.raceIdx].formID;
                        raceName = st.cat.races[st.raceIdx].name;
                        isFemale = st.isFemale;
                        st.selectedPresetRelPath.clear();
                        st.catalogDirty = true;
                        st.toast = std::string("Race: ") + raceName;
                        st.toastUntil = g_ccTime + 2.0;
                    }
                }
                if (stepped) {
                    if (auto* race = RE::TESForm::LookupByID<RE::TESRace>(raceID)) {
                        savedWorn = CaptureWornArmor(actor);
                        needRestoreWorn = !savedWorn.empty();
                        actor->SwitchRace(race, req.pid == 0);
                        ApplySexAndRaceHeadParts(actor, npc, race, isFemale);
                        if (req.pid != 0) {
                            SplitSlimUI::Get().NormalizeCoopPlayerAttributes(actor, true);
                        }
                        needReset3D = true;
                    }
                }
            } else if (!req.randomize && req.kind == RowKind::kSex) {
                bool isFemale = false;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    st.isFemale = !st.isFemale;
                    isFemale = st.isFemale;
                    st.selectedPresetRelPath.clear();
                    st.catalogDirty = true;
                    st.toast = isFemale ? "Body Type: Female" : "Body Type: Male";
                    st.toastUntil = g_ccTime + 2.0;
                }
                savedWorn = CaptureWornArmor(actor);
                needRestoreWorn = !savedWorn.empty();
                if (isFemale) npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                else          npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                ApplySexAndRaceHeadParts(actor, npc, actor->GetRace(), isFemale);
                needReset3D = true;
            } else if (!req.randomize && req.kind == RowKind::kPreset && !req.presetRelPath.empty()) {
                RaceMenuPreset pre{};
                bool foundPreset = false;
                bool curFemale = false;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    curFemale = st.isFemale;
                    for (const auto& cand : st.cat.presets) {
                        if (!cand.relPath.empty() && _stricmp(cand.relPath.c_str(), req.presetRelPath.c_str()) == 0) {
                            pre = cand;
                            foundPreset = true;
                            st.selectedPresetRelPath = pre.relPath;
                            break;
                        }
                    }
                }

                if (foundPreset) {
                    AcquireSkeeOnce();
                    savedWorn = CaptureWornArmor(actor);
                    needRestoreWorn = !savedWorn.empty();

                    const ParsedJSlotInfo parsed = ParseJSlotFile(pre.relPath);
                    RE::BGSHeadPart* refHP = parsed.facePart
                        ? parsed.facePart
                        : (parsed.headParts.empty() ? nullptr : parsed.headParts.front());

                    bool targetFemale = pre.metaHasSex ? pre.metaFemale : curFemale;
                    if (!pre.metaHasSex && refHP) {
                        const bool hasM = refHP->flags.all(RE::BGSHeadPart::Flag::kMale);
                        const bool hasF = refHP->flags.all(RE::BGSHeadPart::Flag::kFemale);
                        if (hasF && !hasM)      targetFemale = true;
                        else if (hasM && !hasF) targetFemale = false;
                    }

                    const bool presetIsCotr = parsed.isCotr || pre.metaIsCotr;
                    RE::TESRace* oldRace = actor->GetRace();
                    RE::TESRace* targetRace = PickTargetRaceForPreset(refHP, presetIsCotr, pre.stem, oldRace);
                    const bool switchedRace = (targetRace && targetRace != oldRace);
                    if (switchedRace) {
                        actor->SwitchRace(targetRace, req.pid == 0);
                    }

                    if (targetFemale) npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                    else              npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);

                    EraseSkeeActorAppearance(actor);
                    ClearNpcFaceAndHeadParts(actor, npc);

                    const std::string tmpName = (req.pid == 0) ? "_oro_tmp_p1" : "_oro_tmp_p2";
                    const std::filesystem::path tmpJslot = std::filesystem::path("Data\\SKSE\\Plugins\\CharGen\\Exported") / (tmpName + ".jslot");
                    const std::filesystem::path tmpDds   = std::filesystem::path("Data\\Textures\\CharGen\\Exported") / (tmpName + ".dds");

                    std::error_code ec;
                    std::filesystem::path srcJslot = std::filesystem::path("Data") / pre.relPath;
                    if (!std::filesystem::exists(srcJslot, ec)) srcJslot = pre.relPath;

                    bool stagedJslot = false;
                    if (std::filesystem::exists(srcJslot, ec)) {
                        std::filesystem::create_directories(tmpJslot.parent_path(), ec);
                        stagedJslot = std::filesystem::copy_file(srcJslot, tmpJslot, std::filesystem::copy_options::overwrite_existing, ec);
                    }
                    bool stagedDds = false;
                    if (!pre.tintRelPath.empty()) {
                        std::filesystem::path srcDds = std::filesystem::path("Data") / pre.tintRelPath;
                        if (!std::filesystem::exists(srcDds, ec)) srcDds = pre.tintRelPath;
                        if (std::filesystem::exists(srcDds, ec)) {
                            std::filesystem::create_directories(tmpDds.parent_path(), ec);
                            stagedDds = std::filesystem::copy_file(srcDds, tmpDds, std::filesystem::copy_options::overwrite_existing, ec);
                        }
                    }

                    bool consoleSent = false;
                    if (stagedJslot) {
                        const std::string cmd = "skee preset-load " + tmpName;
                        consoleSent = RunConsoleCmdOnActor(actor, cmd.c_str());
                    }
                    if (stagedJslot) std::filesystem::remove(tmpJslot, ec);
                    if (stagedDds)   std::filesystem::remove(tmpDds, ec);

                    if (parsed.weight >= 0.0f) {
                        const float w = std::clamp(parsed.weight, 0.0f, 100.0f);
                        npc->weight = w;
                        char wcmd[64];
                        std::snprintf(wcmd, sizeof(wcmd), "setnpcweight %.0f", w);
                        RunConsoleCmdOnActor(actor, wcmd);
                    }

                    const int loadedHeadParts = static_cast<int>(npc->numHeadParts);
                    if (loadedHeadParts <= 0) {
                        for (auto* hp : parsed.headParts) {
                            if (hp && !hp->IsExtraPart()) npc->ChangeHeadPart(hp);
                        }
                        if (parsed.hairColorForm) npc->SetHairColor(parsed.hairColorForm);
                        if (parsed.headTexture)   npc->SetFaceTexture(parsed.headTexture);

                        auto* dh = RE::TESDataHandler::GetSingleton();
                        auto* finalRace = actor->GetRace();
                        struct SlotSpec { RE::BGSHeadPart::HeadPartType type; bool requirePlayable; };
                        static constexpr std::array<SlotSpec, 5> kCoreSlots = {{
                            { RE::BGSHeadPart::HeadPartType::kFace,     false },
                            { RE::BGSHeadPart::HeadPartType::kMisc,     false },
                            { RE::BGSHeadPart::HeadPartType::kEyes,     true  },
                            { RE::BGSHeadPart::HeadPartType::kEyebrows, true  },
                            { RE::BGSHeadPart::HeadPartType::kHair,     true  }
                        }};
                        for (const auto& sl : kCoreSlots) {
                            if (!npc->GetHeadPartByType(sl.type)) {
                                if (auto* rep = FindBestHeadPartFor(dh, finalRace, targetFemale, sl.type, sl.requirePlayable, presetIsCotr)) {
                                    npc->ChangeHeadPart(rep);
                                }
                            }
                        }
                    }

                    if (auto* finalRace = actor->GetRace()) {
                        const int sx = targetFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
                        if (!npc->voiceType ||
                            npc->voiceType->data.flags.all(RE::VOICE_TYPE_DATA::Flag::kFemale) != targetFemale) {
                            if (finalRace->defaultVoiceTypes[sx]) {
                                npc->voiceType = finalRace->defaultVoiceTypes[sx];
                            }
                        }
                    }

                    if (req.pid != 0 && switchedRace) {
                        SplitSlimUI::Get().NormalizeCoopPlayerAttributes(actor, true);
                    }

                    if (g_skeeUpdateMgr) {
                        const auto fid = actor->GetFormID();
                        g_skeeUpdateMgr->AddBodyUpdate(fid);
                        g_skeeUpdateMgr->AddTransformUpdate(fid);
                        g_skeeUpdateMgr->AddOverlayUpdate(fid);
                        g_skeeUpdateMgr->AddSkinOverrideUpdate(fid);
                        g_skeeUpdateMgr->Flush();
                    }

                    {
                        std::scoped_lock lk(g_ccMtx);
                        auto& st = g_cc[req.pid];
                        st.isFemale = targetFemale;
                        st.weight = npc->weight;
                        if (auto* finalRace = actor->GetRace()) {
                            const auto fid = finalRace->GetFormID();
                            for (std::size_t ri = 0; ri < st.cat.races.size(); ++ri) {
                                if (st.cat.races[ri].formID == fid) {
                                    st.raceIdx = static_cast<int>(ri);
                                    break;
                                }
                            }
                        }
                        st.catalogDirty = true;
                        st.toast = std::string("Applied Preset: ") + pre.displayName;
                        st.toastUntil = g_ccTime + 2.2;
                    }

                    needReset3D = true;
                    logger::info("[OroborousCC] P{} Applied Preset '{}' (consoleSent={} parts={} race='{}' cotr={} female={})",
                        req.pid + 1, pre.relPath, consoleSent, loadedHeadParts,
                        (actor->GetRace() && actor->GetRace()->GetName()) ? actor->GetRace()->GetName() : "?",
                        presetIsCotr, targetFemale);
                }
            } else {
                std::string toast;
                bool applySkinSync = false;
                SkinPreset syncSkinColor{};

                int applyTintBucket = -1;
                std::vector<TintAssetEntry> applyTintAssets;
                int applyTintStyle = 0;
                SkinPreset applyTintColor{};
                float applyTintAlpha = 0.0f;

                bool clearMakeupNow = false;
                bool clearPaintNow  = false;
                std::array<std::vector<TintAssetEntry>, static_cast<int>(TintBucket::kCount)> allAssetsCopy{};

                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    auto stepIdx = [&](int& idx, int count, int d) -> bool {
                        if (count <= 0) return false;
                        idx = (idx + d + count * 4) % count;
                        return true;
                    };

                    if (req.randomize) {
                        static std::uint32_t s_rng = 0x9E3779B9u;
                        auto nextRand = [&](int count) -> int {
                            s_rng ^= s_rng << 13; s_rng ^= s_rng >> 17; s_rng ^= s_rng << 5;
                            return (count > 0) ? static_cast<int>(s_rng % static_cast<std::uint32_t>(count)) : 0;
                        };
                        if (!st.cat.hairs.empty()) {
                            st.hairIdx = nextRand(static_cast<int>(st.cat.hairs.size()));
                            if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.hairs[st.hairIdx].formID)) npc->ChangeHeadPart(hp);
                        }
                        if (!st.cat.hairColors.empty()) {
                            st.hairColorIdx = nextRand(static_cast<int>(st.cat.hairColors.size()));
                            if (auto* cf = RE::TESForm::LookupByID<RE::BGSColorForm>(st.cat.hairColors[st.hairColorIdx].formID)) npc->SetHairColor(cf);
                        }
                        if (!st.cat.eyes.empty()) {
                            st.eyesIdx = nextRand(static_cast<int>(st.cat.eyes.size()));
                            if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.eyes[st.eyesIdx].formID)) npc->ChangeHeadPart(hp);
                        }
                        if (!st.cat.brows.empty()) {
                            st.browsIdx = nextRand(static_cast<int>(st.cat.brows.size()));
                            if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.brows[st.browsIdx].formID)) npc->ChangeHeadPart(hp);
                        }
                        if (st.cat.beards.size() > 1 && !st.isFemale) {
                            st.beardIdx = nextRand(static_cast<int>(st.cat.beards.size()));
                            if (st.cat.beards[st.beardIdx].formID != 0) {
                                if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.beards[st.beardIdx].formID)) npc->ChangeHeadPart(hp);
                            }
                        }
                        st.skinIdx = nextRand(static_cast<int>(kSkinPresets.size()));
                        syncSkinColor = kSkinPresets[st.skinIdx];
                        applySkinSync = true;
                        needReset3D = true;
                        toast = "Randomized Look!";
                    } else if (req.kind == RowKind::kClearMakeup) {
                        static constexpr TintBucket kMk[] = {
                            TintBucket::kLips, TintBucket::kCheek, TintBucket::kLowerCheek,
                            TintBucket::kEyeliner, TintBucket::kEyeUpper, TintBucket::kEyeLower
                        };
                        for (auto b : kMk) {
                            st.tints[static_cast<int>(b)].alpha = 0.0f;
                        }
                        allAssetsCopy = st.cat.tintAssets;
                        clearMakeupNow = true;
                        needReset3D = true;
                        toast = "Cleared Makeup";
                    } else if (req.kind == RowKind::kClearFacePaint) {
                        for (auto b : { TintBucket::kWarPaint, TintBucket::kDirt }) {
                            const int bi = static_cast<int>(b);
                            st.tints[bi].styleIdx = 0;
                            st.tints[bi].alpha = 0.0f;
                        }
                        allAssetsCopy = st.cat.tintAssets;
                        clearPaintNow = true;
                        needReset3D = true;
                        toast = "Cleared Face Paint & Dirt";
                    } else if (const auto* tb = FindTintBinding(req.kind)) {
                        const int bi = static_cast<int>(tb->bucket);
                        const auto& assets = st.cat.tintAssets[bi];
                        auto& ts = st.tints[bi];
                        const int d = req.delta;
                        if (assets.size() <= (kTintSpecs[bi].hasNoneOption ? 1u : 0u)) {
                            toast = "No overlays available for this race";
                        } else {
                            if (req.kind == tb->styleRow && tb->styleRow != tb->colorRow) {
                                stepIdx(ts.styleIdx, static_cast<int>(assets.size()), d);
                                if (ts.styleIdx == 0 && kTintSpecs[bi].hasNoneOption) {
                                    ts.alpha = 0.0f;
                                } else if (ts.alpha < 0.05f) {
                                    ts.alpha = 0.75f;
                                }
                            } else if (req.kind == tb->colorRow) {
                                stepIdx(ts.colorIdx, static_cast<int>(kTintColors.size()), d);
                                if (ts.styleIdx == 0 && kTintSpecs[bi].hasNoneOption && assets.size() > 1) {
                                    ts.styleIdx = 1;
                                }
                                if (ts.alpha < 0.05f) ts.alpha = 0.65f;
                            } else {
                                ts.alpha = std::clamp(ts.alpha + static_cast<float>(d) * 0.10f, 0.0f, 1.0f);
                                if (ts.alpha > 0.01f && ts.styleIdx == 0 && kTintSpecs[bi].hasNoneOption && assets.size() > 1) {
                                    ts.styleIdx = 1;
                                }
                            }
                            applyTintBucket = bi;
                            applyTintAssets = assets;
                            applyTintStyle  = std::clamp(ts.styleIdx, 0, static_cast<int>(assets.size()) - 1);
                            applyTintColor  = kTintColors[std::clamp(ts.colorIdx, 0, static_cast<int>(kTintColors.size()) - 1)];
                            applyTintAlpha  = ts.alpha;
                            needReset3D = true;
                        }
                    } else {
                        const int d = req.delta;
                        switch (req.kind) {
                        case RowKind::kWeight:
                            st.weight = std::clamp(st.weight + static_cast<float>(d) * 5.0f, 0.0f, 100.0f);
                            npc->weight = st.weight;
                            needReset3D = true;
                            break;
                        case RowKind::kHeight:
                            st.height = std::clamp(st.height + static_cast<float>(d) * 0.02f, 0.84f, 1.16f);
                            npc->height = st.height;
                            actor->SetScale(st.height);
                            break;
                        case RowKind::kVoice:
                            if (stepIdx(st.voiceIdx, static_cast<int>(st.cat.voices.size()), d)) {
                                if (auto* vt = RE::TESForm::LookupByID<RE::BGSVoiceType>(st.cat.voices[st.voiceIdx].formID)) {
                                    npc->voiceType = vt;
                                    MarkNpcAppearanceDirty(npc);
                                    toast = std::string("Voice: ") + st.cat.voices[st.voiceIdx].name;
                                }
                            }
                            break;
                        case RowKind::kHair:
                            if (stepIdx(st.hairIdx, static_cast<int>(st.cat.hairs.size()), d)) {
                                if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.hairs[st.hairIdx].formID)) {
                                    npc->ChangeHeadPart(hp);
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kHairColor:
                            if (stepIdx(st.hairColorIdx, static_cast<int>(st.cat.hairColors.size()), d)) {
                                if (auto* cf = RE::TESForm::LookupByID<RE::BGSColorForm>(st.cat.hairColors[st.hairColorIdx].formID)) {
                                    npc->SetHairColor(cf);
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kEyes:
                            if (stepIdx(st.eyesIdx, static_cast<int>(st.cat.eyes.size()), d)) {
                                if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.eyes[st.eyesIdx].formID)) {
                                    npc->ChangeHeadPart(hp);
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kEyeShape:
                            if (stepIdx(st.eyeShape, st.cat.eyeShapeCount, d) && npc->faceData) {
                                npc->faceData->parts[RE::TESNPC::FaceData::Parts::kEyes] = st.eyeShape;
                                needReset3D = true;
                            }
                            break;
                        case RowKind::kBrows:
                            if (stepIdx(st.browsIdx, static_cast<int>(st.cat.brows.size()), d)) {
                                if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.brows[st.browsIdx].formID)) {
                                    npc->ChangeHeadPart(hp);
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kMouthShape:
                            if (stepIdx(st.mouthShape, st.cat.mouthShapeCount, d) && npc->faceData) {
                                npc->faceData->parts[RE::TESNPC::FaceData::Parts::kMouth] = st.mouthShape;
                                needReset3D = true;
                            }
                            break;
                        case RowKind::kNoseType:
                            if (stepIdx(st.noseType, st.cat.noseTypeCount, d) && npc->faceData) {
                                npc->faceData->parts[RE::TESNPC::FaceData::Parts::kNose] = st.noseType;
                                needReset3D = true;
                            }
                            break;
                        case RowKind::kBeard:
                            if (stepIdx(st.beardIdx, static_cast<int>(st.cat.beards.size()), d)) {
                                const auto fid = st.cat.beards[st.beardIdx].formID;
                                if (fid != 0) {
                                    if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(fid)) {
                                        npc->ChangeHeadPart(hp);
                                        needReset3D = true;
                                    }
                                } else {
                                    RemoveHeadPartsInPlace(npc, [](RE::BGSHeadPart* hp) {
                                        return hp->type.get() == RE::BGSHeadPart::HeadPartType::kFacialHair;
                                    });
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kScars:
                            if (stepIdx(st.scarIdx, static_cast<int>(st.cat.scars.size()), d)) {
                                const auto fid = st.cat.scars[st.scarIdx].formID;
                                if (fid != 0) {
                                    if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(fid)) {
                                        npc->ChangeHeadPart(hp);
                                        needReset3D = true;
                                    }
                                } else {
                                    RemoveHeadPartsInPlace(npc, [](RE::BGSHeadPart* hp) {
                                        return hp->type.get() == RE::BGSHeadPart::HeadPartType::kScar;
                                    });
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kSkinTone:
                            if (stepIdx(st.skinIdx, static_cast<int>(kSkinPresets.size()), d)) {
                                syncSkinColor = kSkinPresets[st.skinIdx];
                                applySkinSync = true;
                                needReset3D = true;
                            }
                            break;
                        case RowKind::kComplexion:
                            if (stepIdx(st.complexionIdx, static_cast<int>(st.cat.complexions.size()), d)) {
                                const auto fid = st.cat.complexions[st.complexionIdx].formID;
                                if (auto* ts = (fid != 0) ? RE::TESForm::LookupByID<RE::BGSTextureSet>(fid) : nullptr) {
                                    npc->SetFaceTexture(ts);
                                    needReset3D = true;
                                }
                            }
                            break;
                        default: {
                            for (std::size_t mi = 0; mi < kMorphDefs.size(); ++mi) {
                                if (kMorphDefs[mi].row == req.kind && npc->faceData) {
                                    st.morphs[mi] = std::clamp(st.morphs[mi] + static_cast<float>(d) * 0.12f, -1.0f, 1.0f);
                                    npc->faceData->morphs[kMorphDefs[mi].morphIndex] = st.morphs[mi];
                                    needReset3D = true;
                                    break;
                                }
                            }
                            break;
                        }
                        }
                    }

                    if (!toast.empty()) {
                        st.toast = toast;
                        st.toastUntil = g_ccTime + 2.0;
                    }
                }

                // Engine calls strictly OUTSIDE g_ccMtx!
                if (applySkinSync) {
                    npc->bodyTintColor.red   = syncSkinColor.r;
                    npc->bodyTintColor.green = syncSkinColor.g;
                    npc->bodyTintColor.blue  = syncSkinColor.b;
                    npc->bodyTintColor.alpha = 255;
                    if (auto* pc = RE::PlayerCharacter::GetSingleton(); actor == pc) {
                        if (auto* tlist = pc->GetTintList()) {
                            for (auto* tm : *tlist) {
                                if (tm && tm->type.get() == RE::TintMask::Type::kSkinTone) {
                                    tm->color.red   = syncSkinColor.r;
                                    tm->color.green = syncSkinColor.g;
                                    tm->color.blue  = syncSkinColor.b;
                                    tm->color.alpha = 255;
                                    tm->alpha       = 1.0f;
                                }
                            }
                        }
                    }
                }
                if (clearMakeupNow) {
                    static constexpr TintBucket kMk[] = {
                        TintBucket::kLips, TintBucket::kCheek, TintBucket::kLowerCheek,
                        TintBucket::kEyeliner, TintBucket::kEyeUpper, TintBucket::kEyeLower
                    };
                    for (auto b : kMk) {
                        ApplyTintBucketToActor(actor, npc, b, allAssetsCopy[static_cast<int>(b)], 0, kTintColors[0], 0.0f);
                    }
                }
                if (clearPaintNow) {
                    for (auto b : { TintBucket::kWarPaint, TintBucket::kDirt }) {
                        ApplyTintBucketToActor(actor, npc, b, allAssetsCopy[static_cast<int>(b)], 0, kTintColors[0], 0.0f);
                    }
                }
                if (applyTintBucket >= 0) {
                    ApplyTintBucketToActor(actor, npc, static_cast<TintBucket>(applyTintBucket),
                        applyTintAssets, applyTintStyle, applyTintColor, applyTintAlpha);
                }
            }

            if (needReset3D) {
                MarkNpcAppearanceDirty(npc);
                actor->DoReset3D(true);
                actor->Update3DModel();
                actor->UpdateHairColor();
                actor->UpdateSkinColor();
                if (needRestoreWorn) {
                    RestoreWornArmor(actor, savedWorn);
                }
            }
        }

        void DrawSliderBar(ImDrawList* dl, float x, float y, float w, float h,
                           float norm01, ImU32 accent, const char* txt)
        {
            dl->AddRectFilled({ x, y }, { x + w, y + h }, IM_COL32(16, 22, 20, 225), 3.0f);
            dl->AddRect      ({ x, y }, { x + w, y + h }, kBorder, 3.0f, 0, 1.0f);
            const float f = std::clamp(norm01, 0.0f, 1.0f);
            if (f > 0.01f) {
                dl->AddRectFilled({ x + 2.0f, y + 2.0f }, { x + 2.0f + (w - 4.0f) * f, y + h - 2.0f },
                    (accent & 0x00FFFFFFu) | 0x99000000u, 2.0f);
            }
            const float kx = x + 3.0f + (w - 6.0f) * f;
            dl->AddRectFilled({ kx - 3.0f, y + 1.0f }, { kx + 3.0f, y + h - 1.0f }, accent, 2.0f);
            if (txt && *txt) {
                const auto tsz = ImGui::CalcTextSize(txt);
                dl->AddText({ x + (w - tsz.x) * 0.5f, y + (h - tsz.y) * 0.5f }, kText, txt);
            }
        }

        std::vector<int> BuildPresetModalIndices(const PlayerCreatorState& st)
        {
            const RE::FormID curRaceID = (st.raceIdx >= 0 && st.raceIdx < static_cast<int>(st.cat.races.size()))
                ? st.cat.races[st.raceIdx].formID : 0;
            const char* curRaceName = (st.raceIdx >= 0 && st.raceIdx < static_cast<int>(st.cat.races.size()))
                ? st.cat.races[st.raceIdx].name.c_str() : "";
            const bool curCotr = curRaceName && (std::string(curRaceName).find("COTR") != std::string::npos);

            std::vector<int> out;
            for (int i = 0; i < static_cast<int>(st.cat.presets.size()); ++i) {
                if (!st.presetFilterMatchOnly ||
                    DoesPresetMatchCurrent(st.cat.presets[i], curRaceID, curCotr, curRaceName, st.isFemale)) {
                    out.push_back(i);
                }
            }
            return out;
        }

        void DrawPresetModal(ImDrawList* dl, float px, float py, float pw, float ph,
                             int pid, PlayerCreatorState& st, ImU32 accent, ImU32 accentDim, ImU32 rowSel)
        {
            const RE::FormID curRaceID = (st.raceIdx >= 0 && st.raceIdx < static_cast<int>(st.cat.races.size()))
                ? st.cat.races[st.raceIdx].formID : 0;
            const char* curRaceName = (st.raceIdx >= 0 && st.raceIdx < static_cast<int>(st.cat.races.size()))
                ? st.cat.races[st.raceIdx].name.c_str() : "Nord";
            const bool curCotr = curRaceName && (std::string(curRaceName).find("COTR") != std::string::npos);

            const auto indices = BuildPresetModalIndices(st);
            const int total = static_cast<int>(indices.size());
            st.presetModalSel = (total > 0) ? std::clamp(st.presetModalSel, 0, total - 1) : 0;

            dl->PushClipRect({ px - 1.0f, py - 1.0f }, { px + pw + 1.0f, py + ph + 1.0f }, true);
            dl->AddRectFilled({ px, py }, { px + pw, py + ph }, kBg, 7.0f);
            dl->AddRect      ({ px, py }, { px + pw, py + ph }, accent, 7.0f, 0, 2.0f);

            const float hdrH = 72.0f;
            dl->AddRectFilled({ px + 1.0f, py + 1.0f }, { px + pw - 1.0f, py + hdrH }, kHeader, 6.0f);
            dl->AddLine({ px, py + hdrH }, { px + pw, py + hdrH }, kBorder, 1.1f);

            char hTxt[64];
            std::snprintf(hTxt, sizeof(hTxt), "P%d SELECT PRESET", pid + 1);
            dl->AddText({ px + 14.0f, py + 8.0f }, accent, hTxt);

            char subTxt[128];
            std::snprintf(subTxt, sizeof(subTxt), "Current: %s  |  %s", curRaceName, st.isFemale ? "Female" : "Male");
            dl->AddText({ px + 14.0f, py + 36.0f }, kMuted, subTxt);

            // Filter banner bar
            const float fBarY = py + hdrH + 6.0f;
            const float fBarH = 30.0f;
            dl->AddRectFilled({ px + 12.0f, fBarY }, { px + pw - 12.0f, fBarY + fBarH }, IM_COL32(20, 28, 25, 225), 4.0f);
            dl->AddRect      ({ px + 12.0f, fBarY }, { px + pw - 12.0f, fBarY + fBarH }, kBorder, 4.0f, 0, 1.0f);
            char fLbl[96];
            std::snprintf(fLbl, sizeof(fLbl), "Filter: %s (%d)   [X] Toggle All / Match",
                st.presetFilterMatchOnly ? "MATCHING RACE & BODY" : "ALL PRESETS", total);
            dl->AddText({ px + 22.0f, fBarY + 5.0f }, accent, fLbl);

            // Footer
            const float footH = 66.0f;
            const float footY = py + ph - footH;
            dl->AddLine({ px, footY }, { px + pw, footY }, kBorder, 1.1f);
            dl->AddText({ px + 14.0f, footY + 8.0f }, accent, "[A] Apply Preset   [X] Filter Match/All");
            dl->AddText({ px + 14.0f, footY + 34.0f }, kMuted, "[D-Pad] Browse (No Live Change)   [B] Cancel");

            // Preset Rows
            const float listTop = fBarY + fBarH + 8.0f;
            const float listBot = footY - 8.0f;
            const float rowH = 44.0f;
            const int maxVis = (std::max)(1, static_cast<int>((listBot - listTop) / rowH));
            int first = 0;
            if (st.presetModalSel >= maxVis / 2) {
                first = (std::min)(st.presetModalSel - maxVis / 2, (std::max)(0, total - maxVis));
            }

            dl->PushClipRect({ px + 8.0f, listTop }, { px + pw - 12.0f, listBot }, true);
            if (total == 0) {
                dl->AddText({ px + 22.0f, listTop + 20.0f }, kWarnCol, "No presets match this Race & Body Type.");
                dl->AddText({ px + 22.0f, listTop + 48.0f }, kMuted,   "Press [X] to view all presets or change Race/Body first.");
            } else {
                float ry = listTop;
                for (int vi = first; vi < total && ry + 6.0f < listBot; ++vi) {
                    const auto& pr = st.cat.presets[indices[vi]];
                    const bool sel = (vi == st.presetModalSel);
                    const bool matches = DoesPresetMatchCurrent(pr, curRaceID, curCotr, curRaceName, st.isFemale);
                    const bool isCurApplied = !st.selectedPresetRelPath.empty() &&
                                              _stricmp(pr.relPath.c_str(), st.selectedPresetRelPath.c_str()) == 0;

                    if (sel) {
                        dl->AddRectFilled({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, rowSel, 4.0f);
                        dl->AddRect      ({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, accent, 4.0f, 0, 1.4f);
                    } else if ((vi & 1) == 1) {
                        dl->AddRectFilled({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, kRowAlt, 3.0f);
                    }

                    std::string nm = pr.displayName;
                    if (isCurApplied) nm += " *";
                    if (nm.size() > 22) nm = nm.substr(0, 20) + "..";
                    dl->AddText({ px + 18.0f, ry + 8.0f }, sel ? accent : kText, nm.c_str());

                    const std::string badge = FormatPresetBadge(pr);
                    const auto bsz = ImGui::CalcTextSize(badge.c_str());
                    dl->AddText({ px + pw - 24.0f - bsz.x, ry + 8.0f },
                        matches ? accentDim : kWarnCol, badge.c_str());

                    ry += rowH;
                }
            }
            dl->PopClipRect();

            if (total > maxVis) {
                const float trackH = listBot - listTop;
                const float thumbH = (std::max)(26.0f, trackH * (static_cast<float>(maxVis) / static_cast<float>(total)));
                const float frac = static_cast<float>(first) / static_cast<float>((std::max)(1, total - maxVis));
                const float ty0 = listTop + (trackH - thumbH) * frac;
                dl->AddRectFilled({ px + pw - 9.0f, listTop }, { px + pw - 5.0f, listBot }, IM_COL32(255, 255, 255, 24), 2.0f);
                dl->AddRectFilled({ px + pw - 9.0f, ty0 }, { px + pw - 5.0f, ty0 + thumbH }, accent, 2.0f);
            }

            dl->PopClipRect();
        }

        void DrawHalfCreator(ImDrawList* dl, float halfX, float halfW, float screenH, int pid, PlayerCreatorState& st, float dt)
        {
            if (!st.open) return;

            if (std::fabs(st.stickRX) > 0.16f) st.orbitYaw   += st.stickRX * 2.1f * dt;
            if (std::fabs(st.stickRY) > 0.16f) st.orbitPitch  = std::clamp(st.orbitPitch - st.stickRY * 1.1f * dt, -0.35f, 0.55f);

            const ImU32 accent    = PlayerAccent(pid);
            const ImU32 accentDim = PlayerAccentDim(pid);
            const ImU32 rowSel    = PlayerRowSel(pid);

            // Occupy LEFT ~51% of this player's half-screen below lowered HUD resource bars + Quick-Flask!
            const float px = halfX + 20.0f;
            const float py = 212.0f;
            const float pw = std::clamp(halfW * 0.51f, 360.0f, 580.0f);
            const float ph = (std::max)(340.0f, (std::min)(screenH - py - 24.0f, screenH * 0.76f));

            if (st.presetModalOpen) {
                DrawPresetModal(dl, px, py, pw, ph, pid, st, accent, accentDim, rowSel);
                return;
            }

            dl->PushClipRect({ px - 1.0f, py - 1.0f }, { px + pw + 1.0f, py + ph + 1.0f }, true);
            dl->AddRectFilled({ px, py }, { px + pw, py + ph }, kBg, 7.0f);
            dl->AddRect      ({ px, py }, { px + pw, py + ph }, accentDim, 7.0f, 0, 1.8f);

            // 1. Header Strip
            const float hdrH = 62.0f;
            dl->AddRectFilled({ px + 1.0f, py + 1.0f }, { px + pw - 1.0f, py + hdrH }, kHeader, 6.0f);
            dl->AddLine({ px, py + hdrH }, { px + pw, py + hdrH }, kBorder, 1.1f);

            char hTxt[64];
            std::snprintf(hTxt, sizeof(hTxt), "P%d CHARACTER CREATOR", pid + 1);
            dl->AddText({ px + 14.0f, py + 8.0f }, accent, hTxt);
            dl->AddText({ px + 14.0f, py + 34.0f }, kMuted,
                st.closeUpZoom ? "Cam: Face Close-Up  [L3/R3] Zoom" : "Cam: Full Body  [L3/R3] Zoom");

            // 2. Smooth Horizontal Scrolling Vanilla/RaceMenu Category Tab Strip (LT / RT)
            const float tabY = py + hdrH + 4.0f;
            const float tabH = 34.0f;
            const float stripX0 = px + 26.0f;
            const float stripX1 = px + pw - 26.0f;
            const float stripW  = (std::max)(120.0f, stripX1 - stripX0);

            constexpr int kTabCnt = static_cast<int>(CreatorTab::kCount);
            std::array<float, kTabCnt> tabW{}, tabRelX{};
            float cursor = 0.0f;
            for (int t = 0; t < kTabCnt; ++t) {
                const auto tsz = ImGui::CalcTextSize(kTabNames[t]);
                tabW[t]    = (std::max)(66.0f, tsz.x + 22.0f);
                tabRelX[t] = cursor;
                cursor    += tabW[t] + 6.0f;
            }
            const float totalStripW = (cursor > 6.0f) ? (cursor - 6.0f) : 0.0f;
            const float maxScroll   = (std::max)(0.0f, totalStripW - stripW);
            const int   actTab      = std::clamp(static_cast<int>(st.tab), 0, kTabCnt - 1);
            const float targetScroll = std::clamp(tabRelX[actTab] + tabW[actTab] * 0.5f - stripW * 0.5f, 0.0f, maxScroll);
            st.tabScrollX += (targetScroll - st.tabScrollX) * (std::min)(1.0f, dt * 14.0f);
            st.tabScrollX  = std::clamp(st.tabScrollX, 0.0f, maxScroll);

            if (st.tabScrollX > 2.0f) {
                dl->AddText({ px + 10.0f, tabY + 7.0f }, accent, "<");
            }
            if (st.tabScrollX < maxScroll - 2.0f) {
                dl->AddText({ px + pw - 19.0f, tabY + 7.0f }, accent, ">");
            }

            dl->PushClipRect({ stripX0, tabY - 2.0f }, { stripX1, tabY + tabH + 2.0f }, true);
            for (int t = 0; t < kTabCnt; ++t) {
                const bool act = (t == actTab);
                const float tx0 = stripX0 + tabRelX[t] - st.tabScrollX;
                const float tx1 = tx0 + tabW[t];
                if (tx1 < stripX0 || tx0 > stripX1) continue;
                dl->AddRectFilled({ tx0, tabY }, { tx1, tabY + tabH },
                    act ? rowSel : IM_COL32(18, 24, 22, 200), 4.0f);
                dl->AddRect({ tx0, tabY }, { tx1, tabY + tabH },
                    act ? accent : kBorder, 4.0f, 0, act ? 1.5f : 1.0f);
                const auto tsz = ImGui::CalcTextSize(kTabNames[t]);
                dl->AddText({ tx0 + (tabW[t] - tsz.x) * 0.5f, tabY + (tabH - tsz.y) * 0.5f },
                    act ? accent : kMuted, kTabNames[t]);
            }
            dl->PopClipRect();

            // 3. Persistent Bottom Footer Action Bar
            const float footH = 74.0f;
            const float footY = py + ph - footH;
            dl->AddLine({ px, footY }, { px + pw, footY }, kBorder, 1.1f);
            dl->AddText({ px + 14.0f, footY + 8.0f }, accent,
                "[LT/RT] Scroll Tabs   [< / >] Adjust   [RS] Rotate");
            dl->AddText({ px + 14.0f, footY + 38.0f }, kMuted,
                (pid == 0) ? "[X] Random   [Y] Full RaceMenu   [Start/B] Done" : "[X] Randomize   [Start/B] Done");

            // 4. Active Tab Rows
            const auto& rows = RowsForTab(st.tab);
            const int totalRows = static_cast<int>(rows.size());
            st.selRow = (totalRows > 0) ? std::clamp(st.selRow, 0, totalRows - 1) : 0;

            const float listTop = tabY + tabH + 8.0f;
            const float listBot = footY - 8.0f;
            const float rowH = 44.0f;
            const int maxVis = (std::max)(1, static_cast<int>((listBot - listTop) / rowH));
            int first = 0;
            if (st.selRow >= maxVis / 2) {
                first = (std::min)(st.selRow - maxVis / 2, (std::max)(0, totalRows - maxVis));
            }

            auto labelForRow = [](RowKind rk) -> const char* {
                switch (rk) {
                case RowKind::kRace:            return "Race";
                case RowKind::kSex:             return "Body Type";
                case RowKind::kPreset:          return "Presets";
                case RowKind::kVoice:           return "Voice Type";
                case RowKind::kConfirm:         return "Finish";
                case RowKind::kWeight:          return "Weight";
                case RowKind::kHeight:          return "Height";
                case RowKind::kSkinTone:        return "Skin Tone";
                case RowKind::kComplexion:      return "Complexion";
                case RowKind::kScars:           return "Scars";
                case RowKind::kEyes:            return "Eye Color / Style";
                case RowKind::kEyeShape:        return "Eye Shape";
                case RowKind::kBrows:           return "Brow Type";
                case RowKind::kMouthShape:      return "Mouth Shape";
                case RowKind::kNoseType:        return "Nose Type";
                case RowKind::kHair:            return "Hair Style";
                case RowKind::kHairColor:       return "Hair Color";
                case RowKind::kBeard:           return "Facial Hair";
                case RowKind::kWarPaintStyle:   return "War Paint";
                case RowKind::kWarPaintColor:   return "War Paint Color";
                case RowKind::kWarPaintAlpha:   return "War Paint Opacity";
                case RowKind::kDirtStyle:       return "Dirt Style";
                case RowKind::kDirtColor:       return "Dirt Color";
                case RowKind::kDirtAlpha:       return "Dirt Opacity";
                case RowKind::kLipColor:        return "Lip Color";
                case RowKind::kLipAlpha:        return "Lip Opacity";
                case RowKind::kCheekColor:      return "Cheek Color";
                case RowKind::kCheekAlpha:      return "Cheek Opacity";
                case RowKind::kLowerCheekColor: return "Lower Cheek Color";
                case RowKind::kLowerCheekAlpha: return "Lower Cheek Opacity";
                case RowKind::kEyelinerColor:   return "Eyeliner Color";
                case RowKind::kEyelinerAlpha:   return "Eyeliner Opacity";
                case RowKind::kEyeUpperColor:   return "Eye Shadow (Upper)";
                case RowKind::kEyeUpperAlpha:   return "Upper Shadow Opacity";
                case RowKind::kEyeLowerColor:   return "Eye Shadow (Lower)";
                case RowKind::kEyeLowerAlpha:   return "Lower Shadow Opacity";
                case RowKind::kNoseTintColor:   return "Nose Tint Color";
                case RowKind::kNoseTintAlpha:   return "Nose Tint Opacity";
                case RowKind::kLaughColor:      return "Laugh Lines Color";
                case RowKind::kLaughAlpha:      return "Laugh Lines Opacity";
                case RowKind::kClearMakeup:     return "Reset Makeup";
                case RowKind::kClearFacePaint:  return "Reset Face Paint";
                default:
                    for (const auto& md : kMorphDefs) {
                        if (md.row == rk) return md.label;
                    }
                    return "";
                }
            };

            auto isSliderRow = [](RowKind rk, float& outNorm, char* outBuf, std::size_t bufSz, const PlayerCreatorState& s) -> bool {
                if (rk == RowKind::kWeight) {
                    outNorm = s.weight / 100.0f;
                    std::snprintf(outBuf, bufSz, "%.0f / 100", s.weight);
                    return true;
                }
                if (rk == RowKind::kHeight) {
                    outNorm = (s.height - 0.84f) / 0.32f;
                    std::snprintf(outBuf, bufSz, "%.2fx", s.height);
                    return true;
                }
                for (std::size_t mi = 0; mi < kMorphDefs.size(); ++mi) {
                    if (kMorphDefs[mi].row == rk) {
                        outNorm = (s.morphs[mi] + 1.0f) * 0.5f;
                        std::snprintf(outBuf, bufSz, "%+.2f", s.morphs[mi]);
                        return true;
                    }
                }
                if (const auto* tb = FindTintBinding(rk); tb && rk == tb->alphaRow) {
                    const float a = s.tints[static_cast<int>(tb->bucket)].alpha;
                    outNorm = a;
                    std::snprintf(outBuf, bufSz, "%.0f%%", a * 100.0f);
                    return true;
                }
                return false;
            };

            dl->PushClipRect({ px + 8.0f, listTop }, { px + pw - 12.0f, listBot }, true);
            float ry = listTop;
            for (int r = first; r < totalRows && ry + 6.0f < listBot; ++r) {
                const RowKind rk = rows[r];
                const bool sel = (r == st.selRow);
                const bool isActionRow = (rk == RowKind::kConfirm || rk == RowKind::kPreset ||
                                          rk == RowKind::kClearMakeup || rk == RowKind::kClearFacePaint);

                if (sel) {
                    dl->AddRectFilled({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, rowSel, 4.0f);
                    dl->AddRect      ({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, accent, 4.0f, 0, 1.4f);
                } else if ((r & 1) == 1) {
                    dl->AddRectFilled({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, kRowAlt, 3.0f);
                }

                dl->AddText({ px + 18.0f, ry + 8.0f },
                    (rk == RowKind::kConfirm) ? accent : (sel ? accent : kMuted), labelForRow(rk));

                const float rightEdge = px + pw - 22.0f;
                const float sliderW   = pw * 0.42f;
                const float sliderX   = rightEdge - sliderW;

                float norm01 = 0.0f;
                char sBuf[32]{};
                if (isSliderRow(rk, norm01, sBuf, sizeof(sBuf), st)) {
                    DrawSliderBar(dl, sliderX, ry + 7.0f, sliderW, rowH - 16.0f, norm01, accent, sBuf);
                } else {
                    std::string val;
                    bool showSwatch = false;
                    ImU32 swatchCol = IM_COL32(255, 255, 255, 255);
                    auto idxVal = [](const std::vector<NamedForm>& v, int idx, const char* def) -> std::string {
                        if (v.empty()) return def;
                        return v[std::clamp(idx, 0, static_cast<int>(v.size()) - 1)].name;
                    };

                    if (const auto* tb = FindTintBinding(rk)) {
                        const int bi = static_cast<int>(tb->bucket);
                        const auto& assets = st.cat.tintAssets[bi];
                        const auto& ts = st.tints[bi];
                        if (rk == tb->styleRow && tb->styleRow != tb->colorRow) {
                            if (assets.empty()) val = "None";
                            else {
                                const int si = std::clamp(ts.styleIdx, 0, static_cast<int>(assets.size()) - 1);
                                val = assets[si].name;
                                if (assets.size() > 1 && si > 0) {
                                    char c[20];
                                    std::snprintf(c, sizeof(c), " (%d/%zu)", si, assets.size() - 1);
                                    if (val.size() > 14) val = val.substr(0, 14) + "..";
                                    val += c;
                                }
                            }
                        } else if (rk == tb->colorRow) {
                            const auto& col = kTintColors[std::clamp(ts.colorIdx, 0, static_cast<int>(kTintColors.size()) - 1)];
                            val = col.name;
                            showSwatch = true;
                            swatchCol = IM_COL32(col.r, col.g, col.b, 255);
                        }
                    } else {
                        switch (rk) {
                        case RowKind::kRace:      val = idxVal(st.cat.races, st.raceIdx, "Nord"); break;
                        case RowKind::kSex:       val = st.isFemale ? "Female" : "Male"; break;
                        case RowKind::kPreset: {
                            char pbuf[48];
                            if (!st.selectedPresetRelPath.empty()) {
                                std::snprintf(pbuf, sizeof(pbuf), "[A] Browse (%zu)", st.cat.presets.size());
                            } else {
                                std::snprintf(pbuf, sizeof(pbuf), "[A] Choose Preset (%zu)", st.cat.presets.size());
                            }
                            val = pbuf;
                            break;
                        }
                        case RowKind::kVoice:     val = idxVal(st.cat.voices, st.voiceIdx, "Default"); break;
                        case RowKind::kConfirm:   val = "[A] CONFIRM & PLAY"; break;
                        case RowKind::kClearMakeup:    val = "[A] Clear All Makeup"; break;
                        case RowKind::kClearFacePaint: val = "[A] Clear All Paint";  break;
                        case RowKind::kHair: {
                            val = idxVal(st.cat.hairs, st.hairIdx, "Default");
                            if (!st.cat.hairs.empty()) {
                                char c[24]; std::snprintf(c, sizeof(c), " (%d/%zu)", st.hairIdx + 1, st.cat.hairs.size());
                                if (val.size() > 14) val = val.substr(0, 14) + "..";
                                val += c;
                            }
                            break;
                        }
                        case RowKind::kHairColor:
                            if (!st.cat.hairColors.empty()) {
                                const auto& hc = st.cat.hairColors[std::clamp(st.hairColorIdx, 0, static_cast<int>(st.cat.hairColors.size()) - 1)];
                                val = hc.name;
                                showSwatch = true;
                                swatchCol = IM_COL32(hc.r, hc.g, hc.b, 255);
                            } else {
                                val = "Default";
                            }
                            break;
                        case RowKind::kBrows:      val = idxVal(st.cat.brows, st.browsIdx, "Default"); break;
                        case RowKind::kBeard:      val = idxVal(st.cat.beards, st.beardIdx, "None"); break;
                        case RowKind::kScars:      val = idxVal(st.cat.scars, st.scarIdx, "None"); break;
                        case RowKind::kEyes:       val = idxVal(st.cat.eyes, st.eyesIdx, "Default"); break;
                        case RowKind::kEyeShape: {
                            char b[24]; std::snprintf(b, sizeof(b), "Shape %d / %d", st.eyeShape + 1, st.cat.eyeShapeCount);
                            val = b; break;
                        }
                        case RowKind::kMouthShape: {
                            char b[24]; std::snprintf(b, sizeof(b), "Shape %d / %d", st.mouthShape + 1, st.cat.mouthShapeCount);
                            val = b; break;
                        }
                        case RowKind::kNoseType: {
                            char b[24]; std::snprintf(b, sizeof(b), "Type %d / %d", st.noseType + 1, st.cat.noseTypeCount);
                            val = b; break;
                        }
                        case RowKind::kSkinTone: {
                            const auto& sp = kSkinPresets[std::clamp(st.skinIdx, 0, static_cast<int>(kSkinPresets.size()) - 1)];
                            val = sp.name;
                            showSwatch = true;
                            swatchCol = IM_COL32(sp.r, sp.g, sp.b, 255);
                            break;
                        }
                        case RowKind::kComplexion: val = idxVal(st.cat.complexions, st.complexionIdx, "Default"); break;
                        default: break;
                        }
                    }

                    if (val.size() > 24) val = val.substr(0, 22) + "..";
                    if (!isActionRow && sel) val = "< " + val + " >";
                    const auto vsz = ImGui::CalcTextSize(val.c_str());
                    dl->AddText({ rightEdge - vsz.x, ry + 8.0f },
                        (rk == RowKind::kConfirm) ? accent : (sel ? kText : kMuted), val.c_str());

                    if (showSwatch) {
                        const float swSz = rowH - 18.0f;
                        const float sx = rightEdge - vsz.x - swSz - 10.0f;
                        const float sy = ry + 7.5f;
                        dl->AddRectFilled({ sx, sy }, { sx + swSz, sy + swSz }, swatchCol, 3.0f);
                        dl->AddRect      ({ sx, sy }, { sx + swSz, sy + swSz }, kText, 3.0f, 0, 1.0f);
                    }
                }
                ry += rowH;
            }
            dl->PopClipRect();

            if (totalRows > maxVis) {
                const float trackH = listBot - listTop;
                const float thumbH = (std::max)(26.0f, trackH * (static_cast<float>(maxVis) / static_cast<float>(totalRows)));
                const float frac = static_cast<float>(first) / static_cast<float>((std::max)(1, totalRows - maxVis));
                const float ty0 = listTop + (trackH - thumbH) * frac;
                dl->AddRectFilled({ px + pw - 9.0f, listTop }, { px + pw - 5.0f, listBot }, IM_COL32(255, 255, 255, 24), 2.0f);
                dl->AddRectFilled({ px + pw - 9.0f, ty0 }, { px + pw - 5.0f, ty0 + thumbH }, accent, 2.0f);
            }

            if (!st.toast.empty() && g_ccTime < st.toastUntil) {
                const auto tsz = ImGui::CalcTextSize(st.toast.c_str());
                dl->AddRectFilled({ px + 14.0f, listBot - tsz.y - 12.0f },
                    { px + 34.0f + tsz.x, listBot - 2.0f }, IM_COL32(10, 16, 14, 240), 4.0f);
                dl->AddRect({ px + 14.0f, listBot - tsz.y - 12.0f },
                    { px + 34.0f + tsz.x, listBot - 2.0f }, accent, 4.0f, 0, 1.2f);
                dl->AddText({ px + 24.0f, listBot - tsz.y - 7.0f }, accent, st.toast.c_str());
            }

            dl->PopClipRect();
        }
    }

    OroborousCharCreator& OroborousCharCreator::Get()
    {
        static OroborousCharCreator inst;
        return inst;
    }

    void OroborousCharCreator::AcquireSkeeInterfaces()
    {
        AcquireSkeeOnce();
    }

    void OroborousCharCreator::OpenForBoth()
    {
        std::scoped_lock lk(g_ccMtx);
        for (int i = 0; i < 2; ++i) {
            g_cc[i].open = true;
            g_cc[i].tab = CreatorTab::kRace;
            g_cc[i].selRow = 0;
            g_cc[i].tabScrollX = 0.0f;
            g_cc[i].presetModalOpen = false;
            g_cc[i].orbitYaw = 0.0f;
            g_cc[i].orbitPitch = 0.06f;
            g_cc[i].closeUpZoom = true;
            g_cc[i].catalogDirty = true;
        }
        g_open0.store(true, std::memory_order_relaxed);
        g_open1.store(true, std::memory_order_relaxed);
    }

    void OroborousCharCreator::ToggleForPlayer(int a_pid)
    {
        if (a_pid < 0 || a_pid > 1) return;
        std::scoped_lock lk(g_ccMtx);
        auto& st = g_cc[a_pid];
        st.open = !st.open;
        st.presetModalOpen = false;
        if (st.open) {
            st.tab = CreatorTab::kRace;
            st.selRow = 0;
            st.tabScrollX = 0.0f;
            st.orbitYaw = 0.0f;
            st.orbitPitch = 0.06f;
            st.catalogDirty = true;
        }
        (a_pid == 0 ? g_open0 : g_open1).store(st.open, std::memory_order_relaxed);
    }

    void OroborousCharCreator::CloseAll()
    {
        std::scoped_lock lk(g_ccMtx);
        for (int i = 0; i < 2; ++i) {
            g_cc[i].open = false;
            g_cc[i].presetModalOpen = false;
        }
        g_open0.store(false, std::memory_order_relaxed);
        g_open1.store(false, std::memory_order_relaxed);
    }

    bool OroborousCharCreator::IsOpenForPlayer(int a_pid) const
    {
        if (a_pid == 0) return g_open0.load(std::memory_order_relaxed);
        if (a_pid == 1) return g_open1.load(std::memory_order_relaxed);
        return false;
    }

    bool OroborousCharCreator::IsAnyOpen() const
    {
        return g_open0.load(std::memory_order_relaxed) || g_open1.load(std::memory_order_relaxed);
    }

    bool OroborousCharCreator::ProcessPadInput(int a_pid, PadSnapshot& a_ioPad, bool a_splitActive)
    {
        if (a_pid < 0 || a_pid > 1) return false;
        std::scoped_lock lk(g_ccMtx);
        auto& st = g_cc[a_pid];

        const std::uint16_t cur  = a_ioPad.buttons;
        const std::uint16_t edge = static_cast<std::uint16_t>(cur & ~st.prevButtons);
        st.prevButtons = cur;

        const bool ltNow = a_ioPad.leftTrigger > 120;
        const bool rtNow = a_ioPad.rightTrigger > 120;
        const bool ltEdge = ltNow && !st.prevLT;
        const bool rtEdge = rtNow && !st.prevRT;
        st.prevLT = ltNow;
        st.prevRT = rtNow;

        if (!a_splitActive) {
            if (st.open) {
                st.open = false;
                st.presetModalOpen = false;
                (a_pid == 0 ? g_open0 : g_open1).store(false, std::memory_order_relaxed);
            }
            return false;
        }

        // Shortcut: Hold LB + tap Back opens/closes THIS player's Character Creator anytime
        if (!st.open) {
            if ((cur & kPadLB) && (edge & kPadBack)) {
                st.open = true;
                st.tab = CreatorTab::kRace;
                st.selRow = 0;
                st.tabScrollX = 0.0f;
                st.presetModalOpen = false;
                st.orbitYaw = 0.0f;
                st.orbitPitch = 0.06f;
                st.catalogDirty = true;
                (a_pid == 0 ? g_open0 : g_open1).store(true, std::memory_order_relaxed);
                a_ioPad.buttons &= static_cast<std::uint16_t>(~(kPadLB | kPadBack));
                return true;
            }
            return false;
        }

        const double now = NowSec();
        const std::uint16_t dirMask = static_cast<std::uint16_t>(cur & (kPadUp | kPadDown | kPadLeft | kPadRight));
        std::uint16_t stepDir = static_cast<std::uint16_t>(edge & (kPadUp | kPadDown | kPadLeft | kPadRight));
        if (dirMask != st.heldDir) {
            st.heldDir = dirMask;
            st.nextRepeat = now + 0.28;
        } else if (dirMask != 0 && now >= st.nextRepeat) {
            stepDir = dirMask;
            st.nextRepeat = now + 0.085;
        }

        const float lx = static_cast<float>(a_ioPad.thumbLX) / 32767.0f;
        const float ly = static_cast<float>(a_ioPad.thumbLY) / 32767.0f;
        const bool lsU = (ly >  0.58f), lsD = (ly < -0.58f), lsL = (lx < -0.58f), lsR = (lx >  0.58f);
        if (lsU && !st.lsLatchU) stepDir |= kPadUp;
        if (lsD && !st.lsLatchD) stepDir |= kPadDown;
        if (lsL && !st.lsLatchL) stepDir |= kPadLeft;
        if (lsR && !st.lsLatchR) stepDir |= kPadRight;
        st.lsLatchU = lsU; st.lsLatchD = lsD; st.lsLatchL = lsL; st.lsLatchR = lsR;

        // Right Stick orbits preview camera around THIS player's character
        st.stickRX = static_cast<float>(a_ioPad.thumbRX) / 32767.0f;
        st.stickRY = static_cast<float>(a_ioPad.thumbRY) / 32767.0f;

        if (edge & (kPadL3 | kPadR3)) {
            st.closeUpZoom = !st.closeUpZoom;
        }

        // ---- Separate Presets Modal Navigation (Apply ONLY on [A], ZERO live mutations on browse!) ----
        if (st.presetModalOpen) {
            auto indices = BuildPresetModalIndices(st);
            int total = static_cast<int>(indices.size());
            if (total > 0) {
                if (stepDir & kPadUp)   st.presetModalSel = (st.presetModalSel + total - 1) % total;
                if (stepDir & kPadDown) st.presetModalSel = (st.presetModalSel + 1) % total;
                st.presetModalSel = std::clamp(st.presetModalSel, 0, total - 1);
            } else {
                st.presetModalSel = 0;
            }

            if (edge & kPadX) {
                st.presetFilterMatchOnly = !st.presetFilterMatchOnly;
                indices = BuildPresetModalIndices(st);
                st.presetModalSel = 0;
            } else if ((edge & kPadA) && !indices.empty()) {
                const auto& chosen = st.cat.presets[indices[st.presetModalSel]];
                if (!chosen.relPath.empty()) {
                    std::scoped_lock mlk(g_mutMtx);
                    g_muts.push_back({ a_pid, RowKind::kPreset, 0, false, false, chosen.relPath });
                }
                st.presetModalOpen = false;
            } else if (edge & (kPadB | kPadStart)) {
                st.presetModalOpen = false;
            }

            a_ioPad.buttons = 0;
            a_ioPad.leftTrigger = 0;
            a_ioPad.rightTrigger = 0;
            a_ioPad.thumbLX = 0;
            a_ioPad.thumbLY = 0;
            a_ioPad.thumbRX = 0;
            a_ioPad.thumbRY = 0;
            return true;
        }

        // Tab cycling via LT / RT or LB / RB across 11 scrolling RaceMenu tabs
        if (ltEdge || (edge & kPadLB)) {
            st.tab = static_cast<CreatorTab>((static_cast<int>(st.tab) + static_cast<int>(CreatorTab::kCount) - 1) % static_cast<int>(CreatorTab::kCount));
            st.selRow = 0;
        } else if (rtEdge || (edge & kPadRB)) {
            st.tab = static_cast<CreatorTab>((static_cast<int>(st.tab) + 1) % static_cast<int>(CreatorTab::kCount));
            st.selRow = 0;
        }

        const auto& rows = RowsForTab(st.tab);
        const int totalRows = static_cast<int>(rows.size());
        if (totalRows > 0) {
            if (stepDir & kPadUp)   st.selRow = (st.selRow + totalRows - 1) % totalRows;
            if (stepDir & kPadDown) st.selRow = (st.selRow + 1) % totalRows;
            st.selRow = std::clamp(st.selRow, 0, totalRows - 1);

            const RowKind rowK = rows[st.selRow];
            const bool noLeftRight = (rowK == RowKind::kConfirm || rowK == RowKind::kPreset ||
                                      rowK == RowKind::kClearMakeup || rowK == RowKind::kClearFacePaint);
            if (!noLeftRight) {
                if (stepDir & kPadLeft) {
                    std::scoped_lock mlk(g_mutMtx);
                    g_muts.push_back({ a_pid, rowK, -1, false, false, {} });
                } else if (stepDir & kPadRight) {
                    std::scoped_lock mlk(g_mutMtx);
                    g_muts.push_back({ a_pid, rowK, +1, false, false, {} });
                }
            }

            if (edge & kPadA) {
                if (rowK == RowKind::kPreset) {
                    st.presetFilterMatchOnly = true;
                    const auto matched = BuildPresetModalIndices(st);
                    if (matched.empty()) {
                        st.presetFilterMatchOnly = false;
                    }
                    st.presetModalSel = 0;
                    st.presetModalOpen = true;
                } else if (rowK == RowKind::kClearMakeup || rowK == RowKind::kClearFacePaint) {
                    std::scoped_lock mlk(g_mutMtx);
                    g_muts.push_back({ a_pid, rowK, 0, false, false, {} });
                } else if (rowK == RowKind::kConfirm) {
                    st.open = false;
                    (a_pid == 0 ? g_open0 : g_open1).store(false, std::memory_order_relaxed);
                }
            }
        }

        if (edge & (kPadB | kPadStart)) {
            st.open = false;
            (a_pid == 0 ? g_open0 : g_open1).store(false, std::memory_order_relaxed);
        } else if (edge & kPadX) {
            std::scoped_lock mlk(g_mutMtx);
            g_muts.push_back({ a_pid, RowKind::kRace, 0, false, true, {} });
        } else if (a_pid == 0 && (edge & kPadY)) {
            std::scoped_lock mlk(g_mutMtx);
            g_muts.push_back({ 0, RowKind::kConfirm, 0, true, false, {} });
        }

        a_ioPad.buttons = 0;
        a_ioPad.leftTrigger = 0;
        a_ioPad.rightTrigger = 0;
        a_ioPad.thumbLX = 0;
        a_ioPad.thumbLY = 0;
        a_ioPad.thumbRX = 0;
        a_ioPad.thumbRY = 0;
        return true;
    }

    CharCreatorCamPose OroborousCharCreator::GetCameraPose(int a_pid) const
    {
        CharCreatorCamPose p{};
        if (a_pid < 0 || a_pid > 1) return p;
        std::scoped_lock lk(g_ccMtx);
        const auto& st = g_cc[a_pid];
        if (!st.open) return p;
        p.active         = true;
        p.yawOffsetRad   = st.orbitYaw;
        p.pitchRad       = st.orbitPitch;
        p.distance       = st.closeUpZoom ? 92.0f : 210.0f;
        p.heightOffset   = st.closeUpZoom ? 124.0f : 96.0f;
        p.shoulderOffset = st.closeUpZoom ? -18.0f : -36.0f;
        return p;
    }

    void OroborousCharCreator::TickMainThreadAndRender(
        ImDrawList* a_dl,
        float       a_halfW,
        float       a_screenH,
        bool        a_swapSides,
        float       a_dt)
    {
        g_ccTime += a_dt;

        std::vector<MutateReq> batch;
        {
            std::scoped_lock mlk(g_mutMtx);
            if (!g_muts.empty()) batch.swap(g_muts);
        }
        if (!batch.empty()) {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([batch = std::move(batch)]() {
                    for (const auto& r : batch) ApplyMutationOnMainThread(r);
                });
            }
        }

        for (int pid = 0; pid < 2; ++pid) {
            bool dirty = false;
            {
                std::scoped_lock lk(g_ccMtx);
                dirty = g_cc[pid].open && g_cc[pid].catalogDirty;
            }
            if (dirty) {
                if (auto* actor = GetCoopActor(pid)) {
                    std::scoped_lock lk(g_ccMtx);
                    if (g_cc[pid].open && g_cc[pid].catalogDirty) {
                        RefreshCatalogOnMainThread(pid, actor, g_cc[pid]);
                    }
                }
            }
        }

        const int leftPID  = a_swapSides ? 0 : 1;
        const int rightPID = a_swapSides ? 1 : 0;

        std::scoped_lock lk(g_ccMtx);
        if (g_cc[leftPID].open)  DrawHalfCreator(a_dl, 0.0f,    a_halfW, a_screenH, leftPID,  g_cc[leftPID],  a_dt);
        if (g_cc[rightPID].open) DrawHalfCreator(a_dl, a_halfW, a_halfW, a_screenH, rightPID, g_cc[rightPID], a_dt);
    }
}
