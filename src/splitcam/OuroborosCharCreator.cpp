#include "PCH.h"

#include "splitcam/OuroborosCharCreator.h"
#include "splitcam/OuroborosLobby.h"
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

        // Exact vanilla / RaceMenu tab order + COTR EXTRAS tab (STRICTLY NO 3BA / CBBE body sliders!)
        enum class CreatorTab : int
        {
            kRace       = 0,
            kBody       = 1,
            kHead       = 2,
            kFace       = 3,
            kEyes       = 4,
            kBrow       = 5,
            kMouth      = 6,
            kNose       = 7,
            kHair       = 8,
            kMakeup     = 9,
            kFacePaint  = 10,
            kCotrExtras = 11,
            kCount      = 12
        };

        constexpr std::array<const char*, static_cast<int>(CreatorTab::kCount)> kTabNames = {{
            "RACE", "BODY", "HEAD", "FACE", "EYES", "BROW",
            "MOUTH", "NOSE", "HAIR", "MAKEUP", "FACE PAINT", "COTR EXTRAS"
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
            kResetCharacter,
            kVoice,
            kConfirm,

            // BODY tab (vanilla only — NO 3BA!)
            kWeight,
            kHeight,
            kSkinTone,
            kToggleOutfit,

            // HEAD / EYES / BROW / MOUTH / NOSE / HAIR headparts & face part indices
            kFacePart,
            kMouthPart,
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

            // COTR Extras: SKEE Face Overlays (Details/Freckles, Koralina Makeup, Senua/Obi Warpaint)
            kCotrDetailsStyle,
            kCotrDetailsColor,
            kCotrDetailsAlpha,
            kCotrMakeupStyle,
            kCotrMakeupColor,
            kCotrMakeupAlpha,
            kCotrWarpaintStyle,
            kCotrWarpaintColor,
            kCotrWarpaintAlpha,
            kClearCotrOverlays,

            // COTR Overhaul (Trixter.ini) Extended Sculpt Morphs
            kCotrPersonality,
            kCotrPersonalityWeight,
            kCotrElfEar,
            kCotrEarSize,
            kCotrEarHeight,
            kCotrSharpTeeth,
            kCotrOrcTeeth,
            kResetCotrMorphs,

            // Actions / Internal
            kClearMakeup,
            kClearFacePaint,
            kRestoreOutfitIfHidden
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

        enum class CotrOverlaySlot : int
        {
            kDetails  = 0, // Face [Ovl0] - Koralina's Face Details for COtR
            kMakeup   = 1, // Face [Ovl1] - Koralina's COtR Makeup for Female
            kWarpaint = 2, // Face [Ovl2] - Senua's / Obi's Warpaint for COtR
            kCount    = 3
        };

        struct CotrOverlayAsset
        {
            std::string name;
            std::string texPath; // "textures\\..." relative to Data directory
        };

        struct CotrOverlaySlotState
        {
            int   styleIdx{ 0 };
            int   colorIdx{ 3 }; // War White default so natural colors show immediately
            float alpha{ 0.0f };
        };

        struct CotrMorphOption
        {
            std::string morphKey;
            std::string displayName;
        };

        struct WornArmorEntry
        {
            RE::TESBoundObject* obj{ nullptr };
        };

        struct SnapshotLayer
        {
            RE::Color     tintColor{};
            std::uint16_t tintIndex{ 0 };
            std::uint16_t preset{ 0xFFFF };
            std::uint16_t interpolationValue{ 0 };
        };

        struct SnapshotPlayerTintMask
        {
            RE::TintMask::Type type{ RE::TintMask::Type::kFrekles };
            RE::Color          color{};
            float              alpha{ 0.0f };
            std::string        texPath;
        };

        struct InitialCharSnapshot
        {
            bool                        captured{ false };
            RE::FormID                  raceFormID{ 0 };
            bool                        isFemale{ false };
            float                       weight{ 50.0f };
            float                       height{ 1.0f };
            RE::FormID                  voiceFormID{ 0 };
            RE::FormID                  hairColorFormID{ 0 };
            RE::FormID                  faceDetailsFormID{ 0 };
            RE::Color                   bodyTintColor{};
            std::vector<RE::FormID>     headPartFormIDs;
            bool                        hasFaceData{ false };
            std::array<float, RE::TESNPC::FaceData::Morphs::kTotal>     faceMorphs{};
            std::array<std::int32_t, RE::TESNPC::FaceData::Parts::kTotal> faceParts{};
            std::vector<SnapshotLayer>          tintLayers;
            std::vector<SnapshotPlayerTintMask> playerTintMasks;
        };

        struct CatalogSnap
        {
            std::vector<NamedForm>      races;
            std::vector<RaceMenuPreset> presets;
            std::vector<NamedForm>      voices;
            std::vector<NamedForm>      faceParts;
            std::vector<NamedForm>      mouthParts;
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
            std::array<std::vector<CotrOverlayAsset>, static_cast<int>(CotrOverlaySlot::kCount)> cotrOverlays{};
            std::vector<CotrMorphOption> cotrPersonalities;
        };

        // ---- ABI-compatible SKEE (RaceMenu skee64.dll) interfaces (matches IPluginInterface.h) ----
        namespace Skee
        {
            class TESObjectREFR;
            class NiAVObject;
            class TESObjectARMO;
            class TESObjectARMA;
            class NiNode;
            class NiTransform;
            class TESForm;
            class BaseExtraList;
            class BGSTextureSet;
            class Actor;
            class BSGeometry;
            class NiSkinPartition;
            class NiBinaryExtraData;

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

            class IAddonAttachmentInterface
            {
            public:
                virtual void OnAttach(TESObjectREFR* refr, TESObjectARMO* armor, TESObjectARMA* addon, NiAVObject* object, bool isFirstPerson, NiNode* skeleton, NiNode* root) = 0;
            };

            class IBodyMorphInterface : public IPluginInterface
            {
            public:
                class MorphKeyVisitor { public: virtual void Visit(const char*, float) = 0; };
                class StringVisitor { public: virtual void Visit(const char*) = 0; };
                class ActorVisitor { public: virtual void Visit(TESObjectREFR*) = 0; };
                class MorphValueVisitor { public: virtual void Visit(TESObjectREFR*, const char*, const char*, float) = 0; };
                class MorphVisitor { public: virtual void Visit(TESObjectREFR*, const char*) = 0; };

                virtual void SetMorph(TESObjectREFR* actor, const char* morphName, const char* morphKey, float relative) = 0;
                virtual float GetMorph(TESObjectREFR* actor, const char* morphName, const char* morphKey) = 0;
                virtual void ClearMorph(TESObjectREFR* actor, const char* morphName, const char* morphKey) = 0;
                virtual float GetBodyMorphs(TESObjectREFR* actor, const char* morphName) = 0;
                virtual void ClearBodyMorphNames(TESObjectREFR* actor, const char* morphName) = 0;
                virtual void VisitMorphs(TESObjectREFR* actor, MorphVisitor& visitor) = 0;
                virtual void VisitKeys(TESObjectREFR* actor, const char* name, MorphKeyVisitor& visitor) = 0;
                virtual void VisitMorphValues(TESObjectREFR* actor, MorphValueVisitor& visitor) = 0;
                virtual void ClearMorphs(TESObjectREFR* actor) = 0;
                virtual void ApplyVertexDiff(TESObjectREFR* refr, NiAVObject* rootNode, bool erase = false) = 0;
                virtual void ApplyBodyMorphs(TESObjectREFR* refr, bool deferUpdate = true) = 0;
                virtual void UpdateModelWeight(TESObjectREFR* refr, bool immediate = false) = 0;
                virtual void SetCacheLimit(std::uint64_t limit) = 0;
                virtual bool HasMorphs(TESObjectREFR* actor) = 0;
                virtual std::uint32_t EvaluateBodyMorphs(TESObjectREFR* actor) = 0;
                virtual bool HasBodyMorph(TESObjectREFR* actor, const char* morphName, const char* morphKey) = 0;
                virtual bool HasBodyMorphName(TESObjectREFR* actor, const char* morphName) = 0;
                virtual bool HasBodyMorphKey(TESObjectREFR* actor, const char* morphKey) = 0;
                virtual void ClearBodyMorphKeys(TESObjectREFR* actor, const char* morphKey) = 0;
                virtual void VisitStrings(StringVisitor& visitor) = 0;
                virtual void VisitActors(ActorVisitor& visitor) = 0;
                virtual std::uint64_t ClearMorphCache() = 0;
                using MorphShapeCallback = void (*)(TESObjectREFR* refr, NiAVObject* rootNode, BSGeometry* geometry, NiSkinPartition* skinPartition, NiBinaryExtraData* unmodifiedVertexBuffer);
                virtual void AddMorphShapeCallback(MorphShapeCallback cb, std::uint64_t order = 0) = 0;
            };

            class INiTransformInterface : public IPluginInterface
            {
            public:
                struct Position { float x, y, z; };
                struct Rotation { float heading, attitude, bank; };
                class NodeVisitor
                {
                public:
                    virtual bool VisitPosition(const char* node, const char* key, Position& position) = 0;
                    virtual bool VisitRotation(const char* node, const char* key, Rotation& rotation) = 0;
                    virtual bool VisitScale(const char* node, const char* key, float scale) = 0;
                    virtual bool VisitScaleMode(const char* node, const char* key, std::uint32_t scaleMode) = 0;
                };

                virtual bool HasNodeTransformPosition(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool HasNodeTransformRotation(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool HasNodeTransformScale(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool HasNodeTransformScaleMode(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual void AddNodeTransformPosition(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Position& position) = 0;
                virtual void AddNodeTransformRotation(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Rotation& rotation) = 0;
                virtual void AddNodeTransformScale(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, float scale) = 0;
                virtual void AddNodeTransformScaleMode(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, std::uint32_t scaleMode) = 0;
                virtual Position GetNodeTransformPosition(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual Rotation GetNodeTransformRotation(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual float GetNodeTransformScale(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual std::uint32_t GetNodeTransformScaleMode(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool RemoveNodeTransformPosition(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool RemoveNodeTransformRotation(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool RemoveNodeTransformScale(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool RemoveNodeTransformScaleMode(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual bool RemoveNodeTransform(TESObjectREFR* refr, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
                virtual void RemoveAllReferenceTransforms(TESObjectREFR* refr) = 0;
                virtual bool GetOverrideNodeTransform(TESObjectREFR* refr, bool firstPerson, bool isFemale, const char* node, const char* name, std::uint16_t key, NiTransform* result) = 0;
                virtual void UpdateNodeAllTransforms(TESObjectREFR* ref) = 0;
                virtual void VisitNodes(TESObjectREFR* refr, bool firstPerson, bool isFemale, NodeVisitor& visitor) = 0;
                virtual void UpdateNodeTransforms(TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node) = 0;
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
                virtual void AddInterface(IAddonAttachmentInterface* observer) = 0;
                virtual void RemoveInterface(IAddonAttachmentInterface* observer) = 0;
                using FlushCallback = void (*)(std::uint32_t* formId, std::uint32_t length);
                virtual bool RegisterFlushCallback(const char* key, FlushCallback cb) = 0;
                virtual bool UnregisterFlushCallback(const char* key) = 0;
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
                virtual void RevertHeadOverlays(TESObjectREFR* reference, bool resetDiffuse, bool defer = true) = 0;
                virtual void RevertHeadOverlay(TESObjectREFR* reference, const char* nodeName, std::uint32_t partType, std::uint32_t shaderType, bool resetDiffuse, bool defer = true) = 0;
                enum class OverlayType { Normal, Spell };
                enum class OverlayLocation { Body, Hand, Feet, Face };
                virtual std::uint32_t GetOverlayCount(OverlayType type, OverlayLocation location) = 0;
                virtual const char* GetOverlayFormat(OverlayType type, OverlayLocation location) = 0;
                using OverlayInstallCallback = void (*)(TESObjectREFR* ref, NiAVObject* node);
                virtual bool RegisterInstallCallback(const char* key, OverlayInstallCallback cb) = 0;
                virtual bool UnregisterInstallCallback(const char* key) = 0;
            };

            class IOverrideInterface : public IPluginInterface
            {
            public:
                class GetVariant
                {
                public:
                    virtual void Int(const std::int32_t i) = 0;
                    virtual void Float(const float f) = 0;
                    virtual void String(const char* str) = 0;
                    virtual void Bool(const bool b) = 0;
                    virtual void TextureSet(const BGSTextureSet* textureSet) = 0;
                };

                class SetVariant
                {
                public:
                    enum class Type { None, Int, Float, String, Bool, TextureSet };
                    virtual Type GetType() { return Type::None; }
                    virtual std::int32_t Int() { return 0; }
                    virtual float Float() { return 0.0f; }
                    virtual const char* String() { return nullptr; }
                    virtual bool Bool() { return false; }
                    virtual BGSTextureSet* TextureSet() { return nullptr; }
                };

                virtual bool HasArmorAddonNode(TESObjectREFR* refr, bool firstPerson, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, bool debug) = 0;
                virtual bool HasArmorOverride(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, std::uint16_t key, std::uint8_t index) = 0;
                virtual void AddArmorOverride(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, std::uint16_t key, std::uint8_t index, SetVariant& value) = 0;
                virtual bool GetArmorOverride(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, std::uint16_t key, std::uint8_t index, GetVariant& visitor) = 0;
                virtual void RemoveArmorOverride(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, std::uint16_t key, std::uint8_t index) = 0;
                virtual void SetArmorProperties(TESObjectREFR* refr, bool immediate) = 0;
                virtual void SetArmorProperty(TESObjectREFR* refr, bool firstPerson, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, std::uint16_t key, std::uint8_t index, SetVariant& value, bool immediate) = 0;
                virtual bool GetArmorProperty(TESObjectREFR* refr, bool firstPerson, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;
                virtual void ApplyArmorOverrides(TESObjectREFR* refr, TESObjectARMO* armor, TESObjectARMA* addon, NiAVObject* object, bool immediate) = 0;
                virtual void RemoveAllArmorOverrides() = 0;
                virtual void RemoveAllArmorOverridesByReference(TESObjectREFR* reference) = 0;
                virtual void RemoveAllArmorOverridesByArmor(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor) = 0;
                virtual void RemoveAllArmorOverridesByAddon(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor, TESObjectARMA* addon) = 0;
                virtual void RemoveAllArmorOverridesByNode(TESObjectREFR* refr, bool isFemale, TESObjectARMO* armor, TESObjectARMA* addon, const char* nodeName) = 0;

                virtual bool HasNodeOverride(TESObjectREFR* refr, bool isFemale, const char* nodeName, std::uint16_t key, std::uint8_t index) = 0;
                virtual void AddNodeOverride(TESObjectREFR* refr, bool isFemale, const char* nodeName, std::uint16_t key, std::uint8_t index, SetVariant& value) = 0;
                virtual bool GetNodeOverride(TESObjectREFR* refr, bool isFemale, const char* nodeName, std::uint16_t key, std::uint8_t index, GetVariant& visitor) = 0;
                virtual void RemoveNodeOverride(TESObjectREFR* refr, bool isFemale, const char* nodeName, std::uint16_t key, std::uint8_t index) = 0;
                virtual void SetNodeProperties(TESObjectREFR* refr, bool immediate) = 0;
                virtual void SetNodeProperty(TESObjectREFR* refr, bool firstPerson, const char* nodeName, std::uint16_t key, std::uint8_t index, SetVariant& value, bool immediate) = 0;
                virtual bool GetNodeProperty(TESObjectREFR* refr, bool firstPerson, const char* nodeName, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;
                virtual void ApplyNodeOverrides(TESObjectREFR* refr, NiAVObject* object, bool immediate) = 0;
                virtual void RemoveAllNodeOverrides() = 0;
                virtual void RemoveAllNodeOverridesByReference(TESObjectREFR* reference) = 0;
                virtual void RemoveAllNodeOverridesByNode(TESObjectREFR* refr, bool isFemale, const char* nodeName) = 0;

                virtual bool HasSkinOverride(TESObjectREFR* refr, bool isFemale, bool firstPerson, std::uint32_t slotMask, std::uint16_t key, std::uint8_t index) = 0;
                virtual void AddSkinOverride(TESObjectREFR* refr, bool isFemale, bool firstPerson, std::uint32_t slotMask, std::uint16_t key, std::uint8_t index, SetVariant& value) = 0;
                virtual bool GetSkinOverride(TESObjectREFR* refr, bool isFemale, bool firstPerson, std::uint32_t slotMask, std::uint16_t key, std::uint8_t index, GetVariant& visitor) = 0;
                virtual void RemoveSkinOverride(TESObjectREFR* refr, bool isFemale, bool firstPerson, std::uint32_t slotMask, std::uint16_t key, std::uint8_t index) = 0;
                virtual void SetSkinProperties(TESObjectREFR* refr, bool immediate) = 0;
                virtual void SetSkinProperty(TESObjectREFR* refr, bool firstPerson, std::uint32_t slotMask, std::uint16_t key, std::uint8_t index, SetVariant& value, bool immediate) = 0;
                virtual bool GetSkinProperty(TESObjectREFR* refr, bool firstPerson, std::uint32_t slotMask, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;
                virtual void ApplySkinOverrides(TESObjectREFR* refr, bool firstPerson, TESObjectARMO* armor, TESObjectARMA* addon, std::uint32_t slotMask, NiAVObject* object, bool immediate) = 0;
                virtual void RemoveAllSkinOverrides() = 0;
                virtual void RemoveAllSkinOverridesByReference(TESObjectREFR* reference) = 0;
                virtual void RemoveAllSkinOverridesBySlot(TESObjectREFR* refr, bool isFemale, bool firstPerson, std::uint32_t slotMask) = 0;
            };

            struct SkeeIntVariant final : IOverrideInterface::SetVariant
            {
                std::int32_t val;
                explicit SkeeIntVariant(std::int32_t v) : val(v) {}
                Type GetType() override { return Type::Int; }
                std::int32_t Int() override { return val; }
            };
            struct SkeeFloatVariant final : IOverrideInterface::SetVariant
            {
                float val;
                explicit SkeeFloatVariant(float v) : val(v) {}
                Type GetType() override { return Type::Float; }
                float Float() override { return val; }
            };
            struct SkeeStringVariant final : IOverrideInterface::SetVariant
            {
                const char* val;
                explicit SkeeStringVariant(const char* v) : val(v) {}
                Type GetType() override { return Type::String; }
                const char* String() override { return val; }
            };
        }

        Skee::IBodyMorphInterface*   g_skeeBodyMorph = nullptr;
        Skee::INiTransformInterface* g_skeeTransform = nullptr;
        Skee::IOverrideInterface*    g_skeeOverride  = nullptr;
        Skee::IOverlayInterface*     g_skeeOverlay   = nullptr;
        Skee::IActorUpdateManager*   g_skeeUpdateMgr = nullptr;
        std::atomic<bool>            g_skeeQueried{ false };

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

            // Outfit Preview toggle (unequips/restores armor cleanly so body weight/shape changes are unobstructed)
            bool          outfitHiddenForPreview{ false };
            std::vector<WornArmorEntry> hiddenOutfit;

            // Initial character snapshot for "Reset Character"
            InitialCharSnapshot initSnap{};

            // Current values & indices
            int           raceIdx{ 0 };
            bool          isFemale{ false };
            float         weight{ 50.0f };
            float         height{ 1.00f };
            int           voiceIdx{ 0 };
            int           facePartIdx{ 0 };
            int           mouthPartIdx{ 0 };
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
            std::array<float, kMorphDefs.size()>                            morphs{};
            std::array<TintSlotState, static_cast<int>(TintBucket::kCount)> tints{};
            std::array<CotrOverlaySlotState, static_cast<int>(CotrOverlaySlot::kCount)> cotrOvl{};

            // COTR Overhaul (Trixter.ini) extended morphs
            int           cotrPersonalityIdx{ 0 };
            float         cotrPersonalityWeight{ 1.0f };
            float         cotrElfEar{ 0.0f };
            float         cotrEarSize{ 0.0f };
            float         cotrEarHeight{ 0.0f };
            float         cotrSharpTeeth{ 0.0f };
            float         cotrOrcTeeth{ 0.0f };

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
            auto* skRef = reinterpret_cast<Skee::TESObjectREFR*>(a_actor);
            if (g_skeeOverride) {
                g_skeeOverride->RemoveAllArmorOverridesByReference(skRef);
                g_skeeOverride->RemoveAllNodeOverridesByReference(skRef);
                g_skeeOverride->RemoveAllSkinOverridesByReference(skRef);
            }
            if (g_skeeBodyMorph) {
                g_skeeBodyMorph->ClearMorphs(skRef);
            }
            if (g_skeeTransform) {
                g_skeeTransform->RemoveAllReferenceTransforms(skRef);
            }
            if (g_skeeOverlay && g_skeeOverlay->HasOverlays(skRef)) {
                g_skeeOverlay->EraseOverlays(skRef, false);
            }
            RunConsoleCmdOnActor(a_actor, "skee erase sculpt");
            if (!g_skeeOverlay)   RunConsoleCmdOnActor(a_actor, "skee erase overlays");
            if (!g_skeeTransform) RunConsoleCmdOnActor(a_actor, "skee erase transforms");
            if (!g_skeeBodyMorph) RunConsoleCmdOnActor(a_actor, "skee erase bodymorph");
            if (g_skeeUpdateMgr) {
                const auto fid = a_actor->GetFormID();
                g_skeeUpdateMgr->AddBodyUpdate(fid);
                g_skeeUpdateMgr->AddTransformUpdate(fid);
                g_skeeUpdateMgr->AddOverlayUpdate(fid);
                g_skeeUpdateMgr->AddNodeOverrideUpdate(fid);
                g_skeeUpdateMgr->AddSkinOverrideUpdate(fid);
                g_skeeUpdateMgr->Flush();
            }
        }

        void FlushSkeeAfter3DReset(RE::Actor* a_actor)
        {
            if (!a_actor) return;
            AcquireSkeeOnce();
            auto* skRef = reinterpret_cast<Skee::TESObjectREFR*>(a_actor);
            if (g_skeeBodyMorph) {
                g_skeeBodyMorph->ApplyBodyMorphs(skRef, false);
                g_skeeBodyMorph->UpdateModelWeight(skRef, true);
            }
            if (g_skeeTransform) {
                g_skeeTransform->UpdateNodeAllTransforms(skRef);
            }
            if (g_skeeOverride) {
                g_skeeOverride->SetNodeProperties(skRef, true);
                g_skeeOverride->SetSkinProperties(skRef, true);
            }
            if (g_skeeUpdateMgr) {
                const auto fid = a_actor->GetFormID();
                g_skeeUpdateMgr->AddBodyUpdate(fid);
                g_skeeUpdateMgr->AddTransformUpdate(fid);
                g_skeeUpdateMgr->AddOverlayUpdate(fid);
                g_skeeUpdateMgr->AddNodeOverrideUpdate(fid);
                g_skeeUpdateMgr->AddSkinOverrideUpdate(fid);
                g_skeeUpdateMgr->Flush();
            }
        }

        void ApplyActorWeight(RE::Actor* a_actor, RE::TESNPC* a_npc, float a_weight)
        {
            if (!a_actor || !a_npc) return;
            AcquireSkeeOnce();
            const float w = std::clamp(a_weight, 0.0f, 100.0f);
            a_npc->weight = w;
            char wcmd[64];
            std::snprintf(wcmd, sizeof(wcmd), "setnpcweight %.0f", w);
            RunConsoleCmdOnActor(a_actor, wcmd);
            if (g_skeeBodyMorph) {
                auto* skRef = reinterpret_cast<Skee::TESObjectREFR*>(a_actor);
                g_skeeBodyMorph->UpdateModelWeight(skRef, true);
                g_skeeBodyMorph->ApplyBodyMorphs(skRef, false);
            }
            if (auto* face = a_actor->GetFaceNode()) {
                a_npc->UpdateNeck(face);
            }
        }

        void ApplySkinToneToActor(RE::Actor* a_actor, RE::TESNPC* a_npc, std::uint8_t a_r, std::uint8_t a_g, std::uint8_t a_b)
        {
            if (!a_actor || !a_npc) return;
            a_npc->bodyTintColor.red   = a_r;
            a_npc->bodyTintColor.green = a_g;
            a_npc->bodyTintColor.blue  = a_b;
            a_npc->bodyTintColor.alpha = 255;

            auto* race = a_actor->GetRace();
            const int sx = a_npc->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale;
            auto* frd = race ? race->faceRelatedData[sx] : nullptr;

            // Find the race's SkinTone tintIndex (0 on vanilla, 1 on COTR, etc.)
            std::uint16_t skinTintIdx = 0;
            bool foundSkinIdx = false;
            if (frd && frd->tintMasks) {
                for (auto* ta : *frd->tintMasks) {
                    if (ta && ta->texture.skinTone.get() == SkinToneEnum::kSkinTone) {
                        skinTintIdx = ta->texture.index;
                        foundSkinIdx = true;
                        break;
                    }
                }
            }

            if (foundSkinIdx) {
                if (!a_npc->tintLayers) {
                    if (auto* arr = RE::calloc<RE::BSTArray<RE::TESNPC::Layer*>>(1)) {
                        std::construct_at(arr);
                        a_npc->tintLayers = arr;
                    }
                }
                if (a_npc->tintLayers) {
                    RE::TESNPC::Layer* target = nullptr;
                    for (auto* lyr : *a_npc->tintLayers) {
                        if (lyr && lyr->tintIndex == skinTintIdx) {
                            target = lyr;
                            break;
                        }
                    }
                    if (!target) {
                        target = RE::calloc<RE::TESNPC::Layer>(1);
                        if (target) a_npc->tintLayers->push_back(target);
                    }
                    if (target) {
                        target->tintColor.red      = a_r;
                        target->tintColor.green    = a_g;
                        target->tintColor.blue     = a_b;
                        target->tintColor.alpha    = 255;
                        target->tintIndex          = skinTintIdx;
                        target->preset             = 0xFFFF;
                        target->interpolationValue = 100;
                    }
                }
            }

            if (auto* pc = RE::PlayerCharacter::GetSingleton(); a_actor == pc) {
                if (auto* tlist = pc->GetTintList()) {
                    for (auto* tm : *tlist) {
                        if (tm && tm->type.get() == RE::TintMask::Type::kSkinTone) {
                            tm->color.red   = a_r;
                            tm->color.green = a_g;
                            tm->color.blue  = a_b;
                            tm->color.alpha = 255;
                            tm->alpha       = 1.0f;
                        }
                    }
                }
            }
        }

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

        void UnequipWornArmor(RE::Actor* a_actor, const std::vector<WornArmorEntry>& a_worn)
        {
            if (!a_actor || a_worn.empty()) return;
            auto* em = RE::ActorEquipManager::GetSingleton();
            if (!em) return;
            for (const auto& w : a_worn) {
                if (!w.obj) continue;
                em->UnequipObject(a_actor, w.obj, FindFirstExtraList(a_actor, w.obj), 1, nullptr, false, false, false, true, nullptr);
            }
        }

        void RestoreWornArmor(RE::Actor* a_actor, const std::vector<WornArmorEntry>& a_worn)
        {
            if (!a_actor || a_worn.empty()) return;
            auto* em = RE::ActorEquipManager::GetSingleton();
            if (!em) return;
            for (const auto& w : a_worn) {
                if (!w.obj) continue;
                em->EquipObject(a_actor, w.obj, FindFirstExtraList(a_actor, w.obj), 1, nullptr, false, false, false, true);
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
            // Strip COTR prefixes like "00DZ_", "00DZB_", "00DZW_", etc.
            if (raw.size() > 5 && raw.compare(0, 4, "00DZ") == 0) {
                if (auto us = raw.find('_'); us != std::string::npos && us <= 6) {
                    raw.erase(0, us + 1);
                }
            }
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

        struct CotrOvlRowBinding
        {
            RowKind         styleRow;
            RowKind         colorRow;
            RowKind         alphaRow;
            CotrOverlaySlot slot;
            const char*     nodeName;
        };

        constexpr std::array<CotrOvlRowBinding, 3> kCotrOvlBindings = {{
            { RowKind::kCotrDetailsStyle,  RowKind::kCotrDetailsColor,  RowKind::kCotrDetailsAlpha,  CotrOverlaySlot::kDetails,  "Face [Ovl0]" },
            { RowKind::kCotrMakeupStyle,   RowKind::kCotrMakeupColor,   RowKind::kCotrMakeupAlpha,   CotrOverlaySlot::kMakeup,   "Face [Ovl1]" },
            { RowKind::kCotrWarpaintStyle, RowKind::kCotrWarpaintColor, RowKind::kCotrWarpaintAlpha, CotrOverlaySlot::kWarpaint, "Face [Ovl2]" }
        }};

        const CotrOvlRowBinding* FindCotrOvlBinding(RowKind rk)
        {
            for (const auto& cb : kCotrOvlBindings) {
                if (rk == cb.styleRow || rk == cb.colorRow || rk == cb.alphaRow) return &cb;
            }
            return nullptr;
        }

        // Exact vanilla / RaceMenu rows per tab + COTR EXTRAS tab (ZERO 3BA sliders!)
        const std::vector<RowKind>& RowsForTab(CreatorTab tab)
        {
            static const std::vector<RowKind> kTabRace = {
                RowKind::kRace, RowKind::kSex, RowKind::kPreset, RowKind::kResetCharacter, RowKind::kVoice, RowKind::kConfirm
            };
            static const std::vector<RowKind> kTabBody = {
                RowKind::kSex, RowKind::kWeight, RowKind::kHeight, RowKind::kSkinTone, RowKind::kToggleOutfit
            };
            static const std::vector<RowKind> kTabHead = {
                RowKind::kFacePart, RowKind::kComplexion, RowKind::kScars, RowKind::kDirtStyle, RowKind::kDirtColor, RowKind::kDirtAlpha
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
                RowKind::kMouthPart, RowKind::kMouthShape, RowKind::kMorphMouthHeight, RowKind::kMorphMouthForward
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
            static const std::vector<RowKind> kTabCotrExtras = {
                RowKind::kFacePart, RowKind::kComplexion, RowKind::kMouthPart,
                RowKind::kCotrPersonality, RowKind::kCotrPersonalityWeight,
                RowKind::kCotrElfEar, RowKind::kCotrEarSize, RowKind::kCotrEarHeight,
                RowKind::kCotrSharpTeeth, RowKind::kCotrOrcTeeth, RowKind::kResetCotrMorphs,
                RowKind::kCotrDetailsStyle, RowKind::kCotrDetailsColor, RowKind::kCotrDetailsAlpha,
                RowKind::kCotrMakeupStyle, RowKind::kCotrMakeupColor, RowKind::kCotrMakeupAlpha,
                RowKind::kCotrWarpaintStyle, RowKind::kCotrWarpaintColor, RowKind::kCotrWarpaintAlpha,
                RowKind::kClearCotrOverlays
            };

            switch (tab) {
            case CreatorTab::kRace:       return kTabRace;
            case CreatorTab::kBody:       return kTabBody;
            case CreatorTab::kHead:       return kTabHead;
            case CreatorTab::kFace:       return kTabFace;
            case CreatorTab::kEyes:       return kTabEyes;
            case CreatorTab::kBrow:       return kTabBrow;
            case CreatorTab::kMouth:      return kTabMouth;
            case CreatorTab::kNose:       return kTabNose;
            case CreatorTab::kHair:       return kTabHair;
            case CreatorTab::kMakeup:     return kTabMakeup;
            case CreatorTab::kFacePaint:  return kTabFacePaint;
            case CreatorTab::kCotrExtras: return kTabCotrExtras;
            default:                      return kTabRace;
            }
        }

        // ---- Preset Parser, Sanitizer, & Matcher ----
        struct JSlotTint
        {
            std::string   texBaseName;
            std::string   texPath;
            std::uint8_t  r{ 0 }, g{ 0 }, b{ 0 };
            float         alpha{ 0.0f };
        };

        struct ParsedJSlotInfo
        {
            std::vector<RE::BGSHeadPart*> headParts;
            RE::BGSHeadPart*              facePart{ nullptr };
            RE::BGSTextureSet*            headTexture{ nullptr };
            RE::BGSColorForm*             hairColorForm{ nullptr };
            float                         weight{ -1.0f };
            bool                          isCotr{ false };
            bool                          hasSkinTone{ false };
            std::uint8_t                  skinR{ 210 }, skinG{ 174 }, skinB{ 144 };
            std::vector<JSlotTint>        tints;
            std::string                   rawJson;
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

        std::string UnescapeJsonString(std::string_view sv)
        {
            std::string out;
            out.reserve(sv.size());
            for (std::size_t i = 0; i < sv.size(); ++i) {
                if (sv[i] == '\\' && i + 1 < sv.size()) {
                    const char nx = sv[i + 1];
                    if (nx == '\\' || nx == '/' || nx == '"') {
                        out.push_back(nx);
                        ++i;
                        continue;
                    }
                }
                out.push_back(sv[i]);
            }
            return out;
        }

        std::string FileBaseNameLower(std::string_view p)
        {
            const auto slash1 = p.find_last_of('\\');
            const auto slash2 = p.find_last_of('/');
            std::size_t start = 0;
            if (slash1 != std::string_view::npos && slash2 != std::string_view::npos) start = (std::max)(slash1, slash2) + 1;
            else if (slash1 != std::string_view::npos) start = slash1 + 1;
            else if (slash2 != std::string_view::npos) start = slash2 + 1;
            std::string b(p.substr(start));
            std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return b;
        }

        std::size_t FindMatchingBracket(const std::string& s, std::size_t openPos, char openCh, char closeCh)
        {
            if (openPos >= s.size() || s[openPos] != openCh) return std::string::npos;
            int depth = 0;
            bool inStr = false;
            for (std::size_t i = openPos; i < s.size(); ++i) {
                const char c = s[i];
                if (inStr) {
                    if (c == '\\') { ++i; continue; }
                    if (c == '"') inStr = false;
                    continue;
                }
                if (c == '"') { inStr = true; continue; }
                if (c == openCh) ++depth;
                else if (c == closeCh) {
                    if (--depth == 0) return i;
                }
            }
            return std::string::npos;
        }

        void ReplaceJsonArrayField(std::string& io_json, std::string_view a_key, std::string_view a_newArray)
        {
            const std::string pat = "\"" + std::string(a_key) + "\"";
            std::size_t pos = 0;
            while ((pos = io_json.find(pat, pos)) != std::string::npos) {
                const auto col = io_json.find(':', pos + pat.size());
                if (col == std::string::npos) break;
                std::size_t ws = col + 1;
                while (ws < io_json.size() && std::isspace(static_cast<unsigned char>(io_json[ws]))) ++ws;
                if (ws < io_json.size() && io_json[ws] == '[') {
                    const auto endArr = FindMatchingBracket(io_json, ws, '[', ']');
                    if (endArr != std::string::npos) {
                        io_json.replace(ws, endArr - ws + 1, a_newArray);
                        pos = ws + a_newArray.size();
                        continue;
                    }
                }
                pos += pat.size();
            }
        }

        std::string SanitizeJSlotForSkeeLoad(std::string a_json, bool a_stripFaceTextures, bool a_stripTintInfo)
        {
            if (a_stripFaceTextures) {
                ReplaceJsonArrayField(a_json, "faceTextures", "[]");
            }
            if (a_stripTintInfo) {
                ReplaceJsonArrayField(a_json, "tintInfo", "[]");
            }
            return a_json;
        }

        std::string InjectCustomMorphsIntoJSlotJson(
            std::string a_json,
            const std::vector<std::pair<std::string, float>>& a_activeMorphs,
            const std::vector<std::string>& a_managedKeys)
        {
            auto isManaged = [&](std::string_view name) {
                for (const auto& mk : a_managedKeys) {
                    if (name.size() == mk.size() && _strnicmp(name.data(), mk.c_str(), mk.size()) == 0) return true;
                }
                return false;
            };

            const auto mPos = a_json.find("\"morphs\"");
            if (mPos == std::string::npos) return a_json;
            const auto cPos = a_json.find("\"custom\"", mPos);
            if (cPos == std::string::npos) return a_json;
            const auto arrStart = a_json.find('[', cPos);
            if (arrStart == std::string::npos) return a_json;
            const auto arrEnd = FindMatchingBracket(a_json, arrStart, '[', ']');
            if (arrEnd == std::string::npos) return a_json;

            std::vector<std::pair<std::string, float>> merged;
            std::string_view arr(a_json.data() + arrStart, arrEnd - arrStart + 1);
            std::size_t p = 0;
            while ((p = arr.find('{', p)) != std::string_view::npos) {
                const auto cl = arr.find('}', p);
                if (cl == std::string_view::npos) break;
                const std::string_view obj = arr.substr(p, cl - p + 1);
                std::string mName;
                float mVal = 0.0f;
                if (auto np = obj.find("\"name\""); np != std::string_view::npos) {
                    if (auto q1 = obj.find('"', np + 6); q1 != std::string_view::npos) {
                        if (auto q2 = obj.find('"', q1 + 1); q2 != std::string_view::npos) {
                            mName = UnescapeJsonString(obj.substr(q1 + 1, q2 - q1 - 1));
                        }
                    }
                }
                if (auto vp = obj.find("\"value\""); vp != std::string_view::npos) {
                    if (auto col = obj.find(':', vp + 7); col != std::string_view::npos) {
                        mVal = static_cast<float>(std::strtod(obj.data() + col + 1, nullptr));
                    }
                }
                if (!mName.empty() && !isManaged(mName)) {
                    merged.emplace_back(std::move(mName), mVal);
                }
                p = cl + 1;
            }
            for (const auto& [k, v] : a_activeMorphs) {
                if (std::fabs(v) > 0.001f) {
                    merged.emplace_back(k, v);
                }
            }

            std::string repl = "[";
            for (std::size_t i = 0; i < merged.size(); ++i) {
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%s{\"name\":\"%s\",\"value\":%.6f}",
                    (i > 0) ? "," : "", merged[i].first.c_str(), merged[i].second);
                repl += buf;
            }
            repl += "]";
            a_json.replace(arrStart, arrEnd - arrStart + 1, repl);
            return a_json;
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
            info.rawJson = json;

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
                const auto arrEnd   = (arrStart != std::string::npos) ? FindMatchingBracket(json, arrStart, '[', ']') : std::string::npos;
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

            if (auto tiPos = json.find("\"tintInfo\""); tiPos != std::string::npos) {
                const auto arrStart = json.find('[', tiPos);
                const auto arrEnd   = (arrStart != std::string::npos) ? FindMatchingBracket(json, arrStart, '[', ']') : std::string::npos;
                if (arrStart != std::string::npos && arrEnd != std::string::npos) {
                    const std::string_view arr(json.data() + arrStart, arrEnd - arrStart + 1);
                    std::size_t pos = 0;
                    while ((pos = arr.find('{', pos)) != std::string_view::npos) {
                        const auto close = arr.find('}', pos);
                        if (close == std::string_view::npos) break;
                        const std::string_view obj = arr.substr(pos, close - pos + 1);
                        std::uint32_t argb = 0;
                        std::string texPath;
                        if (auto cp = obj.find("\"color\""); cp != std::string_view::npos) {
                            if (auto col = obj.find(':', cp + 7); col != std::string_view::npos) {
                                argb = static_cast<std::uint32_t>(std::strtoul(obj.data() + col + 1, nullptr, 10));
                            }
                        }
                        if (auto tp = obj.find("\"texture\""); tp != std::string_view::npos) {
                            if (auto q1 = obj.find('"', tp + 9); q1 != std::string_view::npos) {
                                if (auto q2 = obj.find('"', q1 + 1); q2 != std::string_view::npos) {
                                    texPath = UnescapeJsonString(obj.substr(q1 + 1, q2 - q1 - 1));
                                }
                            }
                        }
                        const std::uint8_t a = static_cast<std::uint8_t>((argb >> 24) & 0xFF);
                        const std::uint8_t r = static_cast<std::uint8_t>((argb >> 16) & 0xFF);
                        const std::uint8_t g = static_cast<std::uint8_t>((argb >> 8)  & 0xFF);
                        const std::uint8_t b = static_cast<std::uint8_t>(argb & 0xFF);
                        if (a > 0 && !texPath.empty()) {
                            const std::string base = FileBaseNameLower(texPath);
                            if (base == "skintone.dds") {
                                info.hasSkinTone = true;
                                info.skinR = r; info.skinG = g; info.skinB = b;
                            } else {
                                JSlotTint jt{};
                                jt.texBaseName = base;
                                jt.texPath     = std::move(texPath);
                                jt.r = r; jt.g = g; jt.b = b;
                                jt.alpha = static_cast<float>(a) / 255.0f;
                                info.tints.push_back(std::move(jt));
                            }
                        }
                        pos = close + 1;
                    }
                }
            }
            return info;
        }

        const std::vector<CotrMorphOption>& GetTrixterPersonalitiesCached(bool a_female)
        {
            static std::vector<CotrMorphOption> s_male;
            static std::vector<CotrMorphOption> s_female;
            static bool s_loaded = false;
            if (!s_loaded) {
                s_loaded = true;
                s_male.push_back({ "", "None" });
                s_female.push_back({ "", "None" });

                std::unordered_map<std::string, std::string> labels;
                {
                    std::ifstream tf("Data\\interface\\translations\\racemenu_english.txt", std::ios::binary);
                    std::string line;
                    while (std::getline(tf, line)) {
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (line.size() > 6 && line.compare(0, 6, "$PERS_") == 0) {
                            const auto tab = line.find('\t');
                            if (tab != std::string::npos) {
                                std::string k = line.substr(1, tab - 1);
                                std::string v = line.substr(tab + 1);
                                while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
                                if (!v.empty()) labels[k] = v;
                            }
                        }
                    }
                }

                std::ifstream ini("Data\\meshes\\actors\\character\\facegenmorphs\\racemenu.esp\\sliders\\Trixter.ini", std::ios::binary);
                std::string line;
                int section = -1;
                while (std::getline(ini, line)) {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    std::string trimmed = line;
                    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front()))) trimmed.erase(trimmed.begin());
                    if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') continue;
                    if (trimmed[0] == '[') {
                        if (_strnicmp(trimmed.c_str(), "[Male]", 6) == 0) section = 0;
                        else if (_strnicmp(trimmed.c_str(), "[Female]", 8) == 0) section = 1;
                        else section = -1;
                        continue;
                    }
                    if (section < 0) continue;
                    if (trimmed.compare(0, 5, "PERS_") == 0) {
                        const auto eq = trimmed.find('=');
                        if (eq != std::string::npos) {
                            std::string key = trimmed.substr(0, eq);
                            while (!key.empty() && std::isspace(static_cast<unsigned char>(key.back()))) key.pop_back();
                            std::string disp = labels.count(key) ? labels[key] : BeautifyEditorOrName(key.substr(5));
                            auto& dst = (section == 0) ? s_male : s_female;
                            bool dup = false;
                            for (const auto& ex : dst) {
                                if (_stricmp(ex.morphKey.c_str(), key.c_str()) == 0) { dup = true; break; }
                            }
                            if (!dup) dst.push_back({ std::move(key), std::move(disp) });
                        }
                    }
                }
            }
            return a_female ? s_female : s_male;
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
            }
            if (!a_rp.metaRaceTag.empty() &&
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

        void CaptureInitialSnapshot(RE::Actor* a_actor, RE::TESNPC* a_npc, PlayerCreatorState& st)
        {
            if (!a_actor || !a_npc || st.initSnap.captured) return;
            InitialCharSnapshot snap{};
            snap.captured          = true;
            snap.raceFormID        = a_actor->GetRace() ? a_actor->GetRace()->GetFormID() : 0;
            snap.isFemale          = a_npc->IsFemale();
            snap.weight            = a_npc->weight;
            snap.height            = std::clamp(a_npc->height > 0.1f ? a_npc->height : 1.0f, 0.75f, 1.25f);
            snap.voiceFormID       = a_npc->voiceType ? a_npc->voiceType->GetFormID() : 0;
            snap.hairColorFormID   = (a_npc->headRelatedData && a_npc->headRelatedData->hairColor) ? a_npc->headRelatedData->hairColor->GetFormID() : 0;
            snap.faceDetailsFormID = (a_npc->headRelatedData && a_npc->headRelatedData->faceDetails) ? a_npc->headRelatedData->faceDetails->GetFormID() : 0;
            snap.bodyTintColor     = a_npc->bodyTintColor;

            if (a_npc->headParts && a_npc->numHeadParts > 0) {
                for (int i = 0; i < static_cast<int>(a_npc->numHeadParts); ++i) {
                    if (auto* hp = a_npc->headParts[i]) {
                        snap.headPartFormIDs.push_back(hp->GetFormID());
                    }
                }
            }
            if (a_npc->faceData) {
                snap.hasFaceData = true;
                for (std::size_t i = 0; i < RE::TESNPC::FaceData::Morphs::kTotal; ++i) {
                    snap.faceMorphs[i] = a_npc->faceData->morphs[i];
                }
                for (std::size_t i = 0; i < RE::TESNPC::FaceData::Parts::kTotal; ++i) {
                    snap.faceParts[i] = a_npc->faceData->parts[i];
                }
            }
            if (a_npc->tintLayers) {
                for (auto* lyr : *a_npc->tintLayers) {
                    if (!lyr) continue;
                    snap.tintLayers.push_back({ lyr->tintColor, lyr->tintIndex, lyr->preset, lyr->interpolationValue });
                }
            }
            if (auto* pc = RE::PlayerCharacter::GetSingleton(); a_actor == pc) {
                if (auto* tlist = pc->GetTintList()) {
                    for (auto* tm : *tlist) {
                        if (!tm) continue;
                        SnapshotPlayerTintMask sm{};
                        sm.type    = tm->type.get();
                        sm.color   = tm->color;
                        sm.alpha   = tm->alpha;
                        sm.texPath = (tm->texture && !tm->texture->textureName.empty()) ? tm->texture->textureName.c_str() : "";
                        snap.playerTintMasks.push_back(std::move(sm));
                    }
                }
            }
            st.initSnap = std::move(snap);
            logger::info("[OuroborosCC] Captured initial character snapshot (race=0x{:08X} female={} weight={:.0f})",
                st.initSnap.raceFormID, st.initSnap.isFemale, st.initSnap.weight);
        }

        void RefreshCatalogOnMainThread(int a_pid, RE::Actor* a_actor, PlayerCreatorState& st)
        {
            if (!a_actor) return;
            auto* npc = a_actor->GetActorBase();
            auto* dh  = RE::TESDataHandler::GetSingleton();
            if (!npc || !dh) return;

            CaptureInitialSnapshot(a_actor, npc, st);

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
                    std::snprintf(cand, sizeof(cand), "Ouroboros %d", nextNum++);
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
                if (low.find("ouroboros") == 0) {
                    std::string tail = trimStr(s.substr(9));
                    if (!tail.empty()) return "Ouroboros " + tail;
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
                    if (_strnicmp(stem.c_str(), "_oro_", 5) == 0) continue;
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
                const bool aOro = (_strnicmp(a.displayName.c_str(), "Ouroboros ", 10) == 0);
                const bool bOro = (_strnicmp(b.displayName.c_str(), "Ouroboros ", 10) == 0);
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

            // 4. Playable HeadParts for race & sex (including COTR Face Parts & Mouth/Teeth!)
            auto* curFace  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kFace);
            auto* curMouth = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kMisc);
            auto* curHair  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kHair);
            auto* curEyes  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kEyes);
            auto* curBrows = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kEyebrows);
            auto* curBeard = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kFacialHair);
            auto* curScar  = npc->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kScar);

            st.cat.beards.push_back({ 0, "None" });
            st.cat.scars.push_back({ 0, "None" });
            st.facePartIdx = st.mouthPartIdx = st.hairIdx = st.eyesIdx = st.browsIdx = st.beardIdx = st.scarIdx = 0;

            for (auto* hp : dh->GetFormArray<RE::BGSHeadPart>()) {
                if (!IsHeadPartValidFor(hp, curRace, st.isFemale)) continue;
                switch (hp->type.get()) {
                case RE::BGSHeadPart::HeadPartType::kFace:
                    if (hp == curFace) st.facePartIdx = static_cast<int>(st.cat.faceParts.size());
                    st.cat.faceParts.push_back({ hp->GetFormID(), CleanPartName(hp, "Face Part", static_cast<int>(st.cat.faceParts.size())) });
                    break;
                case RE::BGSHeadPart::HeadPartType::kMisc:
                    if (hp == curMouth) st.mouthPartIdx = static_cast<int>(st.cat.mouthParts.size());
                    st.cat.mouthParts.push_back({ hp->GetFormID(), CleanPartName(hp, "Mouth", static_cast<int>(st.cat.mouthParts.size())) });
                    break;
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
            if (curFace && std::none_of(st.cat.faceParts.begin(), st.cat.faceParts.end(),
                [&](const NamedForm& nf) { return nf.formID == curFace->GetFormID(); })) {
                st.cat.faceParts.insert(st.cat.faceParts.begin(), { curFace->GetFormID(), CleanPartName(curFace, "Race Face", 0) });
                st.facePartIdx = 0;
            }
            if (curMouth && std::none_of(st.cat.mouthParts.begin(), st.cat.mouthParts.end(),
                [&](const NamedForm& nf) { return nf.formID == curMouth->GetFormID(); })) {
                st.cat.mouthParts.insert(st.cat.mouthParts.begin(), { curMouth->GetFormID(), CleanPartName(curMouth, "Race Mouth", 0) });
                st.mouthPartIdx = 0;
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
                    std::string cn = CleanPartName(ts, "Complexion", cidx);
                    for (const char* pfx : { "Skin Head Male Complexion ", "Skin Head Female Complexion ", "Skin Head Male ", "Skin Head Female " }) {
                        const auto pl = std::strlen(pfx);
                        if (cn.size() > pl && _strnicmp(cn.c_str(), pfx, pl) == 0) {
                            cn.erase(0, pl);
                            break;
                        }
                    }
                    st.cat.complexions.push_back({ ts->GetFormID(), std::move(cn) });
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

            // 8. COTR Extra Overlays (Koralina's Face Details, Koralina's Makeup, Senua's & Obi's Warpaint)
            auto scanDdsFolder = [&](std::vector<CotrOverlayAsset>& dst, const char* relFolder, const char* prefixFilter) {
                std::error_code ec;
                const std::filesystem::path fullDir = std::filesystem::path("Data") / relFolder;
                if (!std::filesystem::exists(fullDir, ec)) return;
                for (std::filesystem::directory_iterator it(fullDir, std::filesystem::directory_options::skip_permission_denied, ec), end;
                     it != end && !ec; it.increment(ec)) {
                    if (!it->is_regular_file(ec)) continue;
                    const auto& p = it->path();
                    if (_stricmp(p.extension().string().c_str(), ".dds") != 0) continue;
                    const std::string stem = p.stem().string();
                    if (_stricmp(stem.c_str(), "default") == 0) continue;
                    if (prefixFilter && *prefixFilter) {
                        std::string low = toLowerStr(stem);
                        if (low.find(prefixFilter) == std::string::npos) continue;
                    }
                    std::string tex = std::string(relFolder) + "\\" + p.filename().string();
                    bool dup = false;
                    for (const auto& ex : dst) {
                        if (_stricmp(ex.texPath.c_str(), tex.c_str()) == 0) { dup = true; break; }
                    }
                    if (!dup) {
                        dst.push_back({ BeautifyEditorOrName(stem), std::move(tex) });
                    }
                }
            };
            for (int oi = 0; oi < static_cast<int>(CotrOverlaySlot::kCount); ++oi) {
                st.cat.cotrOverlays[oi].clear();
                st.cat.cotrOverlays[oi].push_back({ "None", "" });
            }
            scanDdsFolder(st.cat.cotrOverlays[0], "textures\\actors\\character\\COtR Overlays\\Freckles Moles Details", nullptr);
            scanDdsFolder(st.cat.cotrOverlays[1], "textures\\actors\\character\\COtR Overlays\\Makeup Female", nullptr);
            scanDdsFolder(st.cat.cotrOverlays[2], "textures\\actors\\character\\character assets\\tintmasks", "senua");
            scanDdsFolder(st.cat.cotrOverlays[2], "textures\\actors\\character\\overlays\\obistuff", nullptr);
            for (int oi = 0; oi < static_cast<int>(CotrOverlaySlot::kCount); ++oi) {
                auto& ov = st.cat.cotrOverlays[oi];
                if (ov.size() > 1) {
                    std::sort(ov.begin() + 1, ov.end(), [](const CotrOverlayAsset& a, const CotrOverlayAsset& b) {
                        return _stricmp(a.name.c_str(), b.name.c_str()) < 0;
                    });
                }
                st.cotrOvl[oi].styleIdx = std::clamp(st.cotrOvl[oi].styleIdx, 0, static_cast<int>(ov.size()) - 1);
            }

            // 9. COTR Overhaul (Trixter.ini) Base Sculpt Personalities
            st.cat.cotrPersonalities = GetTrixterPersonalitiesCached(st.isFemale);
            st.cotrPersonalityIdx = std::clamp(st.cotrPersonalityIdx, 0,
                (std::max)(0, static_cast<int>(st.cat.cotrPersonalities.size()) - 1));

            st.catalogDirty = false;
            logger::info("[OuroborosCC] P{} catalog loaded: {} races, {} presets, {} faceParts, {} hairs, {}/{}/{} COTR ovls, {} sculpts",
                a_pid + 1, st.cat.races.size(), st.cat.presets.size(), st.cat.faceParts.size(), st.cat.hairs.size(),
                st.cat.cotrOverlays[0].size(), st.cat.cotrOverlays[1].size(), st.cat.cotrOverlays[2].size(),
                st.cat.cotrPersonalities.size());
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
            ApplySkinToneToActor(a_actor, a_npc, a_npc->bodyTintColor.red, a_npc->bodyTintColor.green, a_npc->bodyTintColor.blue);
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
                g_skeeBodyMorph = static_cast<Skee::IBodyMorphInterface*>(msg.interfaceMap->QueryInterface("BodyMorph"));
                g_skeeTransform = static_cast<Skee::INiTransformInterface*>(msg.interfaceMap->QueryInterface("NiTransform"));
                g_skeeOverride  = static_cast<Skee::IOverrideInterface*>(msg.interfaceMap->QueryInterface("Override"));
                g_skeeOverlay   = static_cast<Skee::IOverlayInterface*>(msg.interfaceMap->QueryInterface("Overlay"));
                g_skeeUpdateMgr = static_cast<Skee::IActorUpdateManager*>(msg.interfaceMap->QueryInterface("ActorUpdateManager"));
            }
            logger::info("[OuroborosCC] SKEE interfaces: BodyMorph={} Transform={} Override={} Overlay={} UpdateMgr={}",
                g_skeeBodyMorph != nullptr, g_skeeTransform != nullptr, g_skeeOverride != nullptr,
                g_skeeOverlay != nullptr, g_skeeUpdateMgr != nullptr);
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

            const std::string hintTag = DetectRaceTagFromString(a_stemHint);
            const std::string curTag  = a_curRace ? DetectRaceTagFromString(
                std::string(a_curRace->GetName() ? a_curRace->GetName() : "") + " " +
                (a_curRace->GetFormEditorID() ? a_curRace->GetFormEditorID() : "")) : "";
            if (matchesCurrentNeeds(a_curRace, true) && (hintTag.empty() || _stricmp(hintTag.c_str(), curTag.c_str()) == 0)) {
                return a_curRace;
            }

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

        void ApplyCotrOverlaySlot(
            RE::Actor* a_actor,
            bool a_female,
            const char* a_nodeName,
            const std::string& a_texPath,
            const SkinPreset& a_color,
            float a_alpha)
        {
            if (!a_actor || !a_nodeName) return;
            AcquireSkeeOnce();
            if (!g_skeeOverride) return;

            auto* skRef = reinterpret_cast<Skee::TESObjectREFR*>(a_actor);
            if (g_skeeOverlay && !g_skeeOverlay->HasOverlays(skRef)) {
                g_skeeOverlay->AddOverlays(skRef, false);
            }

            if (a_texPath.empty() || a_alpha <= 0.005f) {
                Skee::SkeeStringVariant defTex("textures\\actors\\character\\overlays\\default.dds");
                Skee::SkeeFloatVariant  zeroA(0.0f);
                g_skeeOverride->AddNodeOverride(skRef, a_female, a_nodeName, 9, 0, defTex);
                g_skeeOverride->AddNodeOverride(skRef, a_female, a_nodeName, 8, static_cast<std::uint8_t>(0xFF), zeroA);
                g_skeeOverride->RemoveAllNodeOverridesByNode(skRef, a_female, a_nodeName);
            } else {
                const std::int32_t rgb = (static_cast<std::int32_t>(a_color.r) << 16) |
                                         (static_cast<std::int32_t>(a_color.g) << 8)  |
                                         static_cast<std::int32_t>(a_color.b);
                Skee::SkeeStringVariant vTex(a_texPath.c_str());
                Skee::SkeeIntVariant    vCol(rgb);
                Skee::SkeeFloatVariant  vAlp(std::clamp(a_alpha, 0.0f, 1.0f));
                g_skeeOverride->AddNodeOverride(skRef, a_female, a_nodeName, 9, 0, vTex);
                g_skeeOverride->AddNodeOverride(skRef, a_female, a_nodeName, 7, static_cast<std::uint8_t>(0xFF), vCol);
                g_skeeOverride->AddNodeOverride(skRef, a_female, a_nodeName, 8, static_cast<std::uint8_t>(0xFF), vAlp);
            }

            g_skeeOverride->SetNodeProperties(skRef, true);
            if (g_skeeUpdateMgr) {
                const auto fid = a_actor->GetFormID();
                g_skeeUpdateMgr->AddOverlayUpdate(fid);
                g_skeeUpdateMgr->AddNodeOverrideUpdate(fid);
                g_skeeUpdateMgr->Flush();
            }
        }

        void ApplyCotrCustomMorphs(
            int a_pid,
            RE::Actor* a_actor,
            RE::TESNPC* a_npc,
            bool a_female,
            const std::string& a_personalityKey,
            float a_personalityWeight,
            float a_elfEar,
            float a_earSize,
            float a_earHeight,
            float a_sharpTeeth,
            float a_orcTeeth)
        {
            if (!a_actor || !a_npc) return;

            auto* savedFaceTex = (a_npc->headRelatedData) ? a_npc->headRelatedData->faceDetails : nullptr;
            const RE::Color savedBodyTint = a_npc->bodyTintColor;
            std::vector<SnapshotLayer> savedLayers;
            if (a_npc->tintLayers) {
                for (auto* lyr : *a_npc->tintLayers) {
                    if (lyr) savedLayers.push_back({ lyr->tintColor, lyr->tintIndex, lyr->preset, lyr->interpolationValue });
                }
            }
            std::vector<SnapshotPlayerTintMask> savedPcMasks;
            if (auto* pc = RE::PlayerCharacter::GetSingleton(); a_actor == pc) {
                if (auto* tlist = pc->GetTintList()) {
                    for (auto* tm : *tlist) {
                        if (!tm) continue;
                        SnapshotPlayerTintMask sm{};
                        sm.type    = tm->type.get();
                        sm.color   = tm->color;
                        sm.alpha   = tm->alpha;
                        sm.texPath = (tm->texture && !tm->texture->textureName.empty()) ? tm->texture->textureName.c_str() : "";
                        savedPcMasks.push_back(std::move(sm));
                    }
                }
            }

            std::vector<std::string> managedKeys = {
                "EAR_ElfEar", "EAR_EarSize", "EAR_EarHeight", "EAR_EarUpDown", "LIP_TeethSharp", "LIP_OrcTeeth"
            };
            for (const auto& opt : GetTrixterPersonalitiesCached(a_female)) {
                if (!opt.morphKey.empty()) managedKeys.push_back(opt.morphKey);
            }

            std::vector<std::pair<std::string, float>> activeMorphs;
            if (!a_personalityKey.empty() && std::fabs(a_personalityWeight) > 0.005f) {
                activeMorphs.emplace_back(a_personalityKey, a_personalityWeight);
            }
            if (std::fabs(a_elfEar) > 0.005f)     activeMorphs.emplace_back("EAR_ElfEar", a_elfEar);
            if (std::fabs(a_earSize) > 0.005f)    activeMorphs.emplace_back("EAR_EarSize", a_earSize);
            if (std::fabs(a_earHeight) > 0.005f)  activeMorphs.emplace_back(a_female ? "EAR_EarUpDown" : "EAR_EarHeight", a_earHeight);
            if (std::fabs(a_sharpTeeth) > 0.005f) activeMorphs.emplace_back("LIP_TeethSharp", a_sharpTeeth);
            if (std::fabs(a_orcTeeth) > 0.005f)   activeMorphs.emplace_back("LIP_OrcTeeth", a_orcTeeth);

            const std::string tmpName = (a_pid == 0) ? "_oro_cm_p1" : "_oro_cm_p2";
            const std::filesystem::path tmpJslot = std::filesystem::path("Data\\SKSE\\Plugins\\CharGen\\Exported") / (tmpName + ".jslot");
            const std::filesystem::path tmpDds   = std::filesystem::path("Data\\Textures\\CharGen\\Exported") / (tmpName + ".dds");

            std::error_code ec;
            std::filesystem::create_directories(tmpJslot.parent_path(), ec);
            const std::string saveCmd = "skee preset-save " + tmpName;
            RunConsoleCmdOnActor(a_actor, saveCmd.c_str());

            std::string json;
            {
                std::ifstream in(tmpJslot, std::ios::binary);
                if (in) {
                    json.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                }
            }
            if (!json.empty()) {
                json = InjectCustomMorphsIntoJSlotJson(std::move(json), activeMorphs, managedKeys);
                json = SanitizeJSlotForSkeeLoad(std::move(json), true, true);
                {
                    std::ofstream out(tmpJslot, std::ios::binary | std::ios::trunc);
                    if (out) out.write(json.data(), static_cast<std::streamsize>(json.size()));
                }
                const std::string loadCmd = "skee preset-load " + tmpName;
                RunConsoleCmdOnActor(a_actor, loadCmd.c_str());
            }

            std::filesystem::remove(tmpJslot, ec);
            std::filesystem::remove(tmpDds, ec);

            if (savedFaceTex) a_npc->SetFaceTexture(savedFaceTex);
            ApplySkinToneToActor(a_actor, a_npc, savedBodyTint.red, savedBodyTint.green, savedBodyTint.blue);

            if (!savedLayers.empty()) {
                if (!a_npc->tintLayers) {
                    if (auto* arr = RE::calloc<RE::BSTArray<RE::TESNPC::Layer*>>(1)) {
                        std::construct_at(arr);
                        a_npc->tintLayers = arr;
                    }
                }
                if (a_npc->tintLayers) {
                    for (const auto& sl : savedLayers) {
                        RE::TESNPC::Layer* target = nullptr;
                        for (auto* lyr : *a_npc->tintLayers) {
                            if (lyr && lyr->tintIndex == sl.tintIndex) { target = lyr; break; }
                        }
                        if (!target) {
                            target = RE::calloc<RE::TESNPC::Layer>(1);
                            if (target) a_npc->tintLayers->push_back(target);
                        }
                        if (target) {
                            target->tintColor          = sl.tintColor;
                            target->tintIndex          = sl.tintIndex;
                            target->preset             = sl.preset;
                            target->interpolationValue = sl.interpolationValue;
                        }
                    }
                }
            }
            if (!savedPcMasks.empty()) {
                if (auto* pc = RE::PlayerCharacter::GetSingleton(); a_actor == pc) {
                    if (auto* tlist = pc->GetTintList()) {
                        for (const auto& sm : savedPcMasks) {
                            if (sm.type == RE::TintMask::Type::kSkinTone) continue;
                            const std::string smBase = FileBaseNameLower(sm.texPath);
                            for (auto* tm : *tlist) {
                                if (!tm || tm->type.get() == RE::TintMask::Type::kSkinTone) continue;
                                const std::string tmBase = (tm->texture && !tm->texture->textureName.empty())
                                    ? FileBaseNameLower(tm->texture->textureName.c_str()) : "";
                                if (!smBase.empty() && smBase == tmBase) {
                                    tm->color = sm.color;
                                    tm->alpha = sm.alpha;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }

        void ApplyMutationOnMainThread(const MutateReq& req)
        {
            auto* actor = GetCoopActor(req.pid);
            if (!actor) return;
            auto* npc = actor->GetActorBase();
            if (!npc) return;

            if (req.openFullRaceMenu && req.pid == 0) {
                std::vector<WornArmorEntry> restored;
                {
                    std::scoped_lock lk(g_ccMtx);
                    if (g_cc[0].outfitHiddenForPreview) {
                        restored = std::move(g_cc[0].hiddenOutfit);
                        g_cc[0].outfitHiddenForPreview = false;
                    }
                    g_cc[0].open = false;
                    g_open0.store(false, std::memory_order_relaxed);
                }
                if (!restored.empty()) {
                    RestoreWornArmor(actor, restored);
                }
                OuroborosLobby::Get().AllowVanillaRaceMenuOnce();
                if (auto* uiq = RE::UIMessageQueue::GetSingleton()) {
                    uiq->AddMessage(RE::RaceSexMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                }
                return;
            }

            if (!req.randomize && req.kind == RowKind::kRestoreOutfitIfHidden) {
                std::vector<WornArmorEntry> toRestore;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    if (st.outfitHiddenForPreview) {
                        toRestore = std::move(st.hiddenOutfit);
                        st.outfitHiddenForPreview = false;
                    }
                }
                if (!toRestore.empty()) {
                    RestoreWornArmor(actor, toRestore);
                }
                return;
            }

            if (!req.randomize && req.kind == RowKind::kToggleOutfit) {
                bool wasHidden = false;
                std::vector<WornArmorEntry> toRestore;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    wasHidden = st.outfitHiddenForPreview;
                    if (wasHidden) {
                        toRestore = std::move(st.hiddenOutfit);
                        st.outfitHiddenForPreview = false;
                        st.toast = "Outfit Restored";
                        st.toastUntil = g_ccTime + 2.0;
                    }
                }
                if (wasHidden) {
                    if (!toRestore.empty()) RestoreWornArmor(actor, toRestore);
                } else {
                    auto worn = CaptureWornArmor(actor);
                    if (!worn.empty()) {
                        UnequipWornArmor(actor, worn);
                        std::scoped_lock lk(g_ccMtx);
                        auto& st = g_cc[req.pid];
                        st.hiddenOutfit = std::move(worn);
                        st.outfitHiddenForPreview = true;
                        st.toast = "Outfit Hidden (Body Preview)";
                        st.toastUntil = g_ccTime + 2.0;
                    } else {
                        std::scoped_lock lk(g_ccMtx);
                        auto& st = g_cc[req.pid];
                        st.toast = "No Armor Worn";
                        st.toastUntil = g_ccTime + 2.0;
                    }
                }
                return;
            }

            bool needReset3D = false;
            std::vector<WornArmorEntry> savedWorn;
            bool needRestoreWorn = false;

            if (!req.randomize && req.kind == RowKind::kResetCharacter) {
                InitialCharSnapshot snap{};
                bool outfitHidden = false;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    snap = st.initSnap;
                    outfitHidden = st.outfitHiddenForPreview;
                    if (!snap.captured) {
                        st.toast = "No Initial Snapshot";
                        st.toastUntil = g_ccTime + 2.0;
                        return;
                    }
                }

                if (!outfitHidden) {
                    savedWorn = CaptureWornArmor(actor);
                    needRestoreWorn = !savedWorn.empty();
                    UnequipWornArmor(actor, savedWorn);
                }

                EraseSkeeActorAppearance(actor);

                if (auto* origRace = RE::TESForm::LookupByID<RE::TESRace>(snap.raceFormID); origRace && origRace != actor->GetRace()) {
                    actor->SwitchRace(origRace, req.pid == 0);
                }
                if (snap.isFemale) npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                else               npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);

                ClearNpcFaceAndHeadParts(actor, npc);
                for (const auto hpId : snap.headPartFormIDs) {
                    if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(hpId)) {
                        npc->ChangeHeadPart(hp);
                    }
                }
                if (snap.voiceFormID != 0) {
                    if (auto* vt = RE::TESForm::LookupByID<RE::BGSVoiceType>(snap.voiceFormID)) npc->voiceType = vt;
                }
                if (snap.hairColorFormID != 0) {
                    if (auto* cf = RE::TESForm::LookupByID<RE::BGSColorForm>(snap.hairColorFormID)) npc->SetHairColor(cf);
                }
                if (snap.faceDetailsFormID != 0) {
                    if (auto* ts = RE::TESForm::LookupByID<RE::BGSTextureSet>(snap.faceDetailsFormID)) npc->SetFaceTexture(ts);
                }
                if (snap.hasFaceData && npc->faceData) {
                    for (std::size_t i = 0; i < RE::TESNPC::FaceData::Morphs::kTotal; ++i) {
                        npc->faceData->morphs[i] = snap.faceMorphs[i];
                    }
                    for (std::size_t i = 0; i < RE::TESNPC::FaceData::Parts::kTotal; ++i) {
                        npc->faceData->parts[i] = snap.faceParts[i];
                    }
                }

                if (npc->tintLayers) {
                    for (auto* lyr : *npc->tintLayers) {
                        if (lyr) lyr->interpolationValue = 0;
                    }
                } else if (!snap.tintLayers.empty()) {
                    if (auto* arr = RE::calloc<RE::BSTArray<RE::TESNPC::Layer*>>(1)) {
                        std::construct_at(arr);
                        npc->tintLayers = arr;
                    }
                }
                if (npc->tintLayers) {
                    for (const auto& sl : snap.tintLayers) {
                        RE::TESNPC::Layer* target = nullptr;
                        for (auto* lyr : *npc->tintLayers) {
                            if (lyr && lyr->tintIndex == sl.tintIndex) { target = lyr; break; }
                        }
                        if (!target) {
                            target = RE::calloc<RE::TESNPC::Layer>(1);
                            if (target) npc->tintLayers->push_back(target);
                        }
                        if (target) {
                            target->tintColor          = sl.tintColor;
                            target->tintIndex          = sl.tintIndex;
                            target->preset             = sl.preset;
                            target->interpolationValue = sl.interpolationValue;
                        }
                    }
                }
                if (auto* pc = RE::PlayerCharacter::GetSingleton(); actor == pc) {
                    if (auto* tlist = pc->GetTintList()) {
                        for (auto* tm : *tlist) {
                            if (tm && tm->type.get() != RE::TintMask::Type::kSkinTone) tm->alpha = 0.0f;
                        }
                        for (const auto& sm : snap.playerTintMasks) {
                            const std::string smBase = FileBaseNameLower(sm.texPath);
                            for (auto* tm : *tlist) {
                                if (!tm) continue;
                                if (sm.type == RE::TintMask::Type::kSkinTone) {
                                    if (tm->type.get() == RE::TintMask::Type::kSkinTone) {
                                        tm->color = sm.color;
                                        tm->alpha = sm.alpha;
                                    }
                                } else {
                                    const std::string tmBase = (tm->texture && !tm->texture->textureName.empty())
                                        ? FileBaseNameLower(tm->texture->textureName.c_str()) : "";
                                    if (!smBase.empty() && smBase == tmBase) {
                                        tm->color = sm.color;
                                        tm->alpha = sm.alpha;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
                ApplySkinToneToActor(actor, npc, snap.bodyTintColor.red, snap.bodyTintColor.green, snap.bodyTintColor.blue);

                npc->height = snap.height;
                actor->SetScale(snap.height);
                ApplyActorWeight(actor, npc, snap.weight);
                if (req.pid != 0) {
                    SplitSlimUI::Get().NormalizeCoopPlayerAttributes(actor, true);
                }

                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    st.isFemale = snap.isFemale;
                    st.weight   = snap.weight;
                    st.height   = snap.height;
                    st.selectedPresetRelPath.clear();
                    for (auto& ov : st.cotrOvl) {
                        ov.styleIdx = 0;
                        ov.colorIdx = 3;
                        ov.alpha    = 0.0f;
                    }
                    st.cotrPersonalityIdx    = 0;
                    st.cotrPersonalityWeight = 1.0f;
                    st.cotrElfEar            = 0.0f;
                    st.cotrEarSize           = 0.0f;
                    st.cotrEarHeight         = 0.0f;
                    st.cotrSharpTeeth        = 0.0f;
                    st.cotrOrcTeeth          = 0.0f;
                    st.catalogDirty          = true;
                    st.toast                 = "Character Reset to Start";
                    st.toastUntil            = g_ccTime + 2.2;
                }
                needReset3D = true;
            } else if (!req.randomize && req.kind == RowKind::kRace) {
                RE::FormID raceID = 0;
                std::string raceName;
                bool isFemale = false;
                bool outfitHidden = false;
                bool stepped = false;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    outfitHidden = st.outfitHiddenForPreview;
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
                        if (!outfitHidden) {
                            savedWorn = CaptureWornArmor(actor);
                            needRestoreWorn = !savedWorn.empty();
                            UnequipWornArmor(actor, savedWorn);
                        }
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
                bool outfitHidden = false;
                float curWeight = 50.0f;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    st.isFemale = !st.isFemale;
                    isFemale = st.isFemale;
                    outfitHidden = st.outfitHiddenForPreview;
                    curWeight = st.weight;
                    st.selectedPresetRelPath.clear();
                    st.catalogDirty = true;
                    st.toast = isFemale ? "Body Type: Female" : "Body Type: Male";
                    st.toastUntil = g_ccTime + 2.0;
                }
                if (!outfitHidden) {
                    savedWorn = CaptureWornArmor(actor);
                    needRestoreWorn = !savedWorn.empty();
                    UnequipWornArmor(actor, savedWorn);
                }
                if (isFemale) npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kFemale);
                else          npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kFemale);
                ApplySexAndRaceHeadParts(actor, npc, actor->GetRace(), isFemale);
                ApplyActorWeight(actor, npc, curWeight);
                needReset3D = true;
            } else if (!req.randomize && req.kind == RowKind::kPreset && !req.presetRelPath.empty()) {
                RaceMenuPreset pre{};
                bool foundPreset = false;
                bool curFemale = false;
                bool outfitHidden = false;
                {
                    std::scoped_lock lk(g_ccMtx);
                    auto& st = g_cc[req.pid];
                    curFemale = st.isFemale;
                    outfitHidden = st.outfitHiddenForPreview;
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
                    if (!outfitHidden) {
                        savedWorn = CaptureWornArmor(actor);
                        needRestoreWorn = !savedWorn.empty();
                        UnequipWornArmor(actor, savedWorn);
                    }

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
                    if (!parsed.rawJson.empty()) {
                        const std::string cleanJson = SanitizeJSlotForSkeeLoad(parsed.rawJson, parsed.headTexture != nullptr, true);
                        std::filesystem::create_directories(tmpJslot.parent_path(), ec);
                        std::ofstream out(tmpJslot, std::ios::binary | std::ios::trunc);
                        if (out) {
                            out.write(cleanJson.data(), static_cast<std::streamsize>(cleanJson.size()));
                            stagedJslot = out.good();
                        }
                    } else if (std::filesystem::exists(srcJslot, ec)) {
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

                    auto* finalRace = actor->GetRace();
                    const int sx = targetFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
                    auto* frd = finalRace ? finalRace->faceRelatedData[sx] : nullptr;

                    if (parsed.headTexture) {
                        npc->SetFaceTexture(parsed.headTexture);
                    } else if (frd && frd->defaultFaceDetailsTextureSet &&
                               (!npc->headRelatedData || !npc->headRelatedData->faceDetails)) {
                        npc->SetFaceTexture(frd->defaultFaceDetailsTextureSet);
                    }
                    if (parsed.hairColorForm && (!npc->headRelatedData || !npc->headRelatedData->hairColor)) {
                        npc->SetHairColor(parsed.hairColorForm);
                    }
                    if (finalRace) {
                        if (!npc->voiceType ||
                            npc->voiceType->data.flags.all(RE::VOICE_TYPE_DATA::Flag::kFemale) != targetFemale) {
                            if (finalRace->defaultVoiceTypes[sx]) {
                                npc->voiceType = finalRace->defaultVoiceTypes[sx];
                            }
                        }
                    }

                    if (parsed.hasSkinTone) {
                        ApplySkinToneToActor(actor, npc, parsed.skinR, parsed.skinG, parsed.skinB);
                    } else {
                        ApplySkinToneToActor(actor, npc, npc->bodyTintColor.red, npc->bodyTintColor.green, npc->bodyTintColor.blue);
                    }

                    // Apply preset face tints ONLY by matching texture basename (never raw tint index)
                    if (frd && frd->tintMasks) {
                        std::uint16_t skinTintIdx = 0;
                        bool hasSkinTintIdx = false;
                        for (auto* ta : *frd->tintMasks) {
                            if (ta && ta->texture.skinTone.get() == SkinToneEnum::kSkinTone) {
                                skinTintIdx = ta->texture.index;
                                hasSkinTintIdx = true;
                                break;
                            }
                        }
                        if (npc->tintLayers) {
                            for (auto* lyr : *npc->tintLayers) {
                                if (lyr && (!hasSkinTintIdx || lyr->tintIndex != skinTintIdx)) {
                                    lyr->interpolationValue = 0;
                                }
                            }
                        }
                        if (auto* pc = RE::PlayerCharacter::GetSingleton(); actor == pc) {
                            if (auto* tlist = pc->GetTintList()) {
                                for (auto* tm : *tlist) {
                                    if (tm && tm->type.get() != RE::TintMask::Type::kSkinTone) {
                                        tm->alpha = 0.0f;
                                    }
                                }
                            }
                        }
                        for (const auto& jt : parsed.tints) {
                            if (jt.texBaseName.empty() || jt.alpha <= 0.005f) continue;
                            for (auto* ta : *frd->tintMasks) {
                                if (!ta || ta->texture.skinTone.get() == SkinToneEnum::kSkinTone) continue;
                                const char* rawTex = ta->texture.file.textureName.c_str();
                                if (!rawTex || !*rawTex) continue;
                                if (FileBaseNameLower(rawTex) != jt.texBaseName) continue;

                                if (!npc->tintLayers) {
                                    if (auto* arr = RE::calloc<RE::BSTArray<RE::TESNPC::Layer*>>(1)) {
                                        std::construct_at(arr);
                                        npc->tintLayers = arr;
                                    }
                                }
                                if (npc->tintLayers) {
                                    RE::TESNPC::Layer* target = nullptr;
                                    for (auto* lyr : *npc->tintLayers) {
                                        if (lyr && lyr->tintIndex == ta->texture.index) { target = lyr; break; }
                                    }
                                    if (!target) {
                                        target = RE::calloc<RE::TESNPC::Layer>(1);
                                        if (target) npc->tintLayers->push_back(target);
                                    }
                                    if (target) {
                                        target->tintColor.red      = jt.r;
                                        target->tintColor.green    = jt.g;
                                        target->tintColor.blue     = jt.b;
                                        target->tintColor.alpha    = 255;
                                        target->tintIndex          = ta->texture.index;
                                        target->preset             = 0xFFFF;
                                        target->interpolationValue = static_cast<std::uint16_t>(std::clamp(std::lround(jt.alpha * 100.0f), 0L, 100L));
                                    }
                                }
                                if (auto* pc = RE::PlayerCharacter::GetSingleton(); actor == pc) {
                                    if (auto* tlist = pc->GetTintList()) {
                                        for (auto* tm : *tlist) {
                                            if (!tm || tm->type.get() == RE::TintMask::Type::kSkinTone) continue;
                                            const bool match = (tm->texture == &ta->texture.file) ||
                                                (tm->texture && !tm->texture->textureName.empty() &&
                                                 FileBaseNameLower(tm->texture->textureName.c_str()) == jt.texBaseName);
                                            if (match) {
                                                tm->color.red   = jt.r;
                                                tm->color.green = jt.g;
                                                tm->color.blue  = jt.b;
                                                tm->color.alpha = 255;
                                                tm->alpha       = std::clamp(jt.alpha, 0.0f, 1.0f);
                                            }
                                        }
                                    }
                                }
                                break;
                            }
                        }
                    }

                    ApplyActorWeight(actor, npc, parsed.weight >= 0.0f ? parsed.weight : npc->weight);

                    if (req.pid != 0 && switchedRace) {
                        SplitSlimUI::Get().NormalizeCoopPlayerAttributes(actor, true);
                    }

                    {
                        std::scoped_lock lk(g_ccMtx);
                        auto& st = g_cc[req.pid];
                        st.isFemale = targetFemale;
                        st.weight   = npc->weight;
                        for (auto& ov : st.cotrOvl) {
                            ov.styleIdx = 0;
                            ov.colorIdx = 3;
                            ov.alpha    = 0.0f;
                        }
                        st.cotrPersonalityIdx    = 0;
                        st.cotrPersonalityWeight = 1.0f;
                        st.cotrElfEar            = 0.0f;
                        st.cotrEarSize           = 0.0f;
                        st.cotrEarHeight         = 0.0f;
                        st.cotrSharpTeeth        = 0.0f;
                        st.cotrOrcTeeth          = 0.0f;
                        if (finalRace) {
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
                    logger::info("[OuroborosCC] P{} Applied Preset '{}' (consoleSent={} parts={} race='{}' cotr={} female={})",
                        req.pid + 1, pre.relPath, consoleSent, loadedHeadParts,
                        (finalRace && finalRace->GetName()) ? finalRace->GetName() : "?",
                        presetIsCotr, targetFemale);
                }
            } else {
                std::string toast;
                bool applySkinSync = false;
                SkinPreset syncSkinColor{};

                bool applyWeightNow = false;
                float newWeight = 50.0f;
                bool weightOutfitHidden = false;

                bool applyHeightNow = false;
                float newHeight = 1.0f;
                bool heightIsFemale = false;

                int applyTintBucket = -1;
                std::vector<TintAssetEntry> applyTintAssets;
                int applyTintStyle = 0;
                SkinPreset applyTintColor{};
                float applyTintAlpha = 0.0f;

                bool clearMakeupNow = false;
                bool clearPaintNow  = false;
                std::array<std::vector<TintAssetEntry>, static_cast<int>(TintBucket::kCount)> allAssetsCopy{};

                bool clearCotrOvlNow = false;
                bool cotrOvlIsFemale = false;
                int applyCotrOvlSlot = -1;
                std::string applyCotrOvlTex;
                SkinPreset applyCotrOvlCol{};
                float applyCotrOvlAlpha = 0.0f;

                bool applyCotrMorphsNow = false;
                bool cotrMorphFemale = false;
                std::string cotrPersKey;
                float cotrPersW = 1.0f, cotrElf = 0.0f, cotrEarSz = 0.0f, cotrEarH = 0.0f, cotrSharp = 0.0f, cotrOrc = 0.0f;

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
                    } else if (req.kind == RowKind::kClearCotrOverlays) {
                        for (auto& ov : st.cotrOvl) {
                            ov.styleIdx = 0;
                            ov.alpha = 0.0f;
                        }
                        clearCotrOvlNow = true;
                        cotrOvlIsFemale = st.isFemale;
                        toast = "Cleared COTR Overlays";
                    } else if (const auto* cb = FindCotrOvlBinding(req.kind)) {
                        const int si = static_cast<int>(cb->slot);
                        const auto& assets = st.cat.cotrOverlays[si];
                        auto& ov = st.cotrOvl[si];
                        const int d = req.delta;
                        if (assets.size() <= 1u) {
                            toast = "No COTR overlays found";
                        } else {
                            if (req.kind == cb->styleRow) {
                                stepIdx(ov.styleIdx, static_cast<int>(assets.size()), d);
                                if (ov.styleIdx == 0) {
                                    ov.alpha = 0.0f;
                                } else if (ov.alpha < 0.05f) {
                                    ov.alpha = 0.85f;
                                }
                            } else if (req.kind == cb->colorRow) {
                                stepIdx(ov.colorIdx, static_cast<int>(kTintColors.size()), d);
                                if (ov.styleIdx == 0 && assets.size() > 1) ov.styleIdx = 1;
                                if (ov.alpha < 0.05f) ov.alpha = 0.85f;
                            } else {
                                ov.alpha = std::clamp(ov.alpha + static_cast<float>(d) * 0.10f, 0.0f, 1.0f);
                                if (ov.alpha > 0.01f && ov.styleIdx == 0 && assets.size() > 1) ov.styleIdx = 1;
                            }
                            const int styleIdx = std::clamp(ov.styleIdx, 0, static_cast<int>(assets.size()) - 1);
                            const int colIdx   = std::clamp(ov.colorIdx, 0, static_cast<int>(kTintColors.size()) - 1);
                            applyCotrOvlSlot  = si;
                            applyCotrOvlTex   = assets[styleIdx].texPath;
                            applyCotrOvlCol   = kTintColors[colIdx];
                            applyCotrOvlAlpha = ov.alpha;
                            cotrOvlIsFemale   = st.isFemale;
                        }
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
                            applyWeightNow = true;
                            newWeight = st.weight;
                            weightOutfitHidden = st.outfitHiddenForPreview;
                            needReset3D = true;
                            break;
                        case RowKind::kHeight:
                            st.height = std::clamp(st.height + static_cast<float>(d) * 0.02f, 0.84f, 1.16f);
                            applyHeightNow = true;
                            newHeight = st.height;
                            heightIsFemale = st.isFemale;
                            break;
                        case RowKind::kFacePart:
                            if (stepIdx(st.facePartIdx, static_cast<int>(st.cat.faceParts.size()), d)) {
                                if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.faceParts[st.facePartIdx].formID)) {
                                    npc->ChangeHeadPart(hp);
                                    needReset3D = true;
                                }
                            }
                            break;
                        case RowKind::kMouthPart:
                            if (stepIdx(st.mouthPartIdx, static_cast<int>(st.cat.mouthParts.size()), d)) {
                                if (auto* hp = RE::TESForm::LookupByID<RE::BGSHeadPart>(st.cat.mouthParts[st.mouthPartIdx].formID)) {
                                    npc->ChangeHeadPart(hp);
                                    needReset3D = true;
                                }
                            }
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
                                if (fid != 0) {
                                    if (auto* ts = RE::TESForm::LookupByID<RE::BGSTextureSet>(fid)) {
                                        npc->SetFaceTexture(ts);
                                        needReset3D = true;
                                    }
                                } else {
                                    auto* curRace = actor->GetRace();
                                    const int sx = st.isFemale ? RE::SEXES::kFemale : RE::SEXES::kMale;
                                    auto* frd = curRace ? curRace->faceRelatedData[sx] : nullptr;
                                    if (frd && frd->defaultFaceDetailsTextureSet) {
                                        npc->SetFaceTexture(frd->defaultFaceDetailsTextureSet);
                                        needReset3D = true;
                                    }
                                }
                            }
                            break;
                        case RowKind::kCotrPersonality:
                        case RowKind::kCotrPersonalityWeight:
                        case RowKind::kCotrElfEar:
                        case RowKind::kCotrEarSize:
                        case RowKind::kCotrEarHeight:
                        case RowKind::kCotrSharpTeeth:
                        case RowKind::kCotrOrcTeeth:
                        case RowKind::kResetCotrMorphs: {
                            if (req.kind == RowKind::kCotrPersonality) {
                                if (stepIdx(st.cotrPersonalityIdx, static_cast<int>(st.cat.cotrPersonalities.size()), d)) {
                                    if (st.cotrPersonalityIdx > 0 && st.cotrPersonalityWeight < 0.05f) {
                                        st.cotrPersonalityWeight = 1.0f;
                                    }
                                }
                            } else if (req.kind == RowKind::kCotrPersonalityWeight) {
                                st.cotrPersonalityWeight = std::clamp(st.cotrPersonalityWeight + static_cast<float>(d) * 0.10f, 0.0f, 1.0f);
                            } else if (req.kind == RowKind::kCotrElfEar) {
                                st.cotrElfEar = std::clamp(st.cotrElfEar + static_cast<float>(d) * 0.10f, 0.0f, 1.0f);
                            } else if (req.kind == RowKind::kCotrEarSize) {
                                st.cotrEarSize = std::clamp(st.cotrEarSize + static_cast<float>(d) * 0.10f, -1.0f, 1.0f);
                            } else if (req.kind == RowKind::kCotrEarHeight) {
                                st.cotrEarHeight = std::clamp(st.cotrEarHeight + static_cast<float>(d) * 0.10f, -1.0f, 1.0f);
                            } else if (req.kind == RowKind::kCotrSharpTeeth) {
                                st.cotrSharpTeeth = std::clamp(st.cotrSharpTeeth + static_cast<float>(d) * 0.10f, 0.0f, 1.0f);
                            } else if (req.kind == RowKind::kCotrOrcTeeth) {
                                st.cotrOrcTeeth = std::clamp(st.cotrOrcTeeth + static_cast<float>(d) * 0.10f, 0.0f, 1.0f);
                            } else {
                                st.cotrPersonalityIdx    = 0;
                                st.cotrPersonalityWeight = 1.0f;
                                st.cotrElfEar            = 0.0f;
                                st.cotrEarSize           = 0.0f;
                                st.cotrEarHeight         = 0.0f;
                                st.cotrSharpTeeth        = 0.0f;
                                st.cotrOrcTeeth          = 0.0f;
                                toast = "Reset COTR Sculpt Morphs";
                            }
                            cotrMorphFemale = st.isFemale;
                            if (!st.cat.cotrPersonalities.empty()) {
                                const int pi = std::clamp(st.cotrPersonalityIdx, 0, static_cast<int>(st.cat.cotrPersonalities.size()) - 1);
                                cotrPersKey = st.cat.cotrPersonalities[pi].morphKey;
                            }
                            cotrPersW = st.cotrPersonalityWeight;
                            cotrElf   = st.cotrElfEar;
                            cotrEarSz = st.cotrEarSize;
                            cotrEarH  = st.cotrEarHeight;
                            cotrSharp = st.cotrSharpTeeth;
                            cotrOrc   = st.cotrOrcTeeth;
                            applyCotrMorphsNow = true;
                            needReset3D = true;
                            break;
                        }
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
                    ApplySkinToneToActor(actor, npc, syncSkinColor.r, syncSkinColor.g, syncSkinColor.b);
                }
                if (applyWeightNow) {
                    if (!weightOutfitHidden) {
                        savedWorn = CaptureWornArmor(actor);
                        needRestoreWorn = !savedWorn.empty();
                        UnequipWornArmor(actor, savedWorn);
                    }
                    ApplyActorWeight(actor, npc, newWeight);
                }
                if (applyHeightNow) {
                    npc->height = newHeight;
                    actor->SetScale(newHeight);
                    AcquireSkeeOnce();
                    if (g_skeeTransform) {
                        auto* skRef = reinterpret_cast<Skee::TESObjectREFR*>(actor);
                        if (std::fabs(newHeight - 1.0f) < 0.005f) {
                            g_skeeTransform->RemoveNodeTransformScale(skRef, false, heightIsFemale, "NPC", "OuroborosCC");
                        } else {
                            g_skeeTransform->AddNodeTransformScale(skRef, false, heightIsFemale, "NPC", "OuroborosCC", newHeight);
                        }
                        g_skeeTransform->UpdateNodeTransforms(skRef, false, heightIsFemale, "NPC");
                        if (g_skeeUpdateMgr) {
                            g_skeeUpdateMgr->AddTransformUpdate(actor->GetFormID());
                            g_skeeUpdateMgr->Flush();
                        }
                    }
                    MarkNpcAppearanceDirty(npc);
                }
                if (clearCotrOvlNow) {
                    for (const auto& cb : kCotrOvlBindings) {
                        ApplyCotrOverlaySlot(actor, cotrOvlIsFemale, cb.nodeName, "", kTintColors[0], 0.0f);
                    }
                }
                if (applyCotrOvlSlot >= 0) {
                    ApplyCotrOverlaySlot(actor, cotrOvlIsFemale,
                        kCotrOvlBindings[applyCotrOvlSlot].nodeName,
                        applyCotrOvlTex, applyCotrOvlCol, applyCotrOvlAlpha);
                }
                if (applyCotrMorphsNow) {
                    ApplyCotrCustomMorphs(req.pid, actor, npc, cotrMorphFemale,
                        cotrPersKey, cotrPersW, cotrElf, cotrEarSz, cotrEarH, cotrSharp, cotrOrc);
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
                if (auto* face = actor->GetFaceNode()) {
                    npc->UpdateNeck(face);
                }
                FlushSkeeAfter3DReset(actor);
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

            const float hdrH = 86.0f;
            dl->AddRectFilled({ px + 1.0f, py + 1.0f }, { px + pw - 1.0f, py + hdrH }, kHeader, 6.0f);
            dl->AddLine({ px, py + hdrH }, { px + pw, py + hdrH }, kBorder, 1.1f);

            char hTxt[64];
            std::snprintf(hTxt, sizeof(hTxt), "P%d SELECT PRESET", pid + 1);
            dl->AddText({ px + 16.0f, py + 10.0f }, accent, hTxt);

            char subTxt[128];
            std::snprintf(subTxt, sizeof(subTxt), "Current: %s  |  %s", curRaceName, st.isFemale ? "Female" : "Male");
            dl->AddText({ px + 16.0f, py + 46.0f }, kMuted, subTxt);

            // Filter banner bar
            const float fBarY = py + hdrH + 8.0f;
            const float fBarH = 38.0f;
            dl->AddRectFilled({ px + 12.0f, fBarY }, { px + pw - 12.0f, fBarY + fBarH }, IM_COL32(20, 28, 25, 225), 4.0f);
            dl->AddRect      ({ px + 12.0f, fBarY }, { px + pw - 12.0f, fBarY + fBarH }, kBorder, 4.0f, 0, 1.0f);
            char fLbl[96];
            std::snprintf(fLbl, sizeof(fLbl), "Filter: %s (%d)   [X] Toggle All / Match",
                st.presetFilterMatchOnly ? "MATCHING RACE & BODY" : "ALL PRESETS", total);
            dl->AddText({ px + 24.0f, fBarY + 6.0f }, accent, fLbl);

            // Footer
            const float footH = 82.0f;
            const float footY = py + ph - footH;
            dl->AddLine({ px, footY }, { px + pw, footY }, kBorder, 1.1f);
            dl->AddText({ px + 16.0f, footY + 10.0f }, accent, "[A] Apply   [X] Filter Match/All   [Y] Reset to Start");
            dl->AddText({ px + 16.0f, footY + 44.0f }, kMuted, "[D-Pad] Browse (No Live Change)   [B] Cancel");

            // Preset Rows
            const float listTop = fBarY + fBarH + 10.0f;
            const float listBot = footY - 10.0f;
            const float rowH = 54.0f;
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

            // Scaled +20% for 2.6m couch visibility while keeping actor preview clear on the right
            const float px = halfX + 18.0f;
            const float py = 204.0f;
            const float pw = std::clamp(halfW * 0.61f, 432.0f, 700.0f);
            const float ph = (std::max)(400.0f, (std::min)(screenH - py - 18.0f, screenH * 0.84f));

            if (st.presetModalOpen) {
                DrawPresetModal(dl, px, py, pw, ph, pid, st, accent, accentDim, rowSel);
                return;
            }

            dl->PushClipRect({ px - 1.0f, py - 1.0f }, { px + pw + 1.0f, py + ph + 1.0f }, true);
            dl->AddRectFilled({ px, py }, { px + pw, py + ph }, kBg, 7.0f);
            dl->AddRect      ({ px, py }, { px + pw, py + ph }, accentDim, 7.0f, 0, 1.8f);

            // 1. Header Strip
            const float hdrH = 74.0f;
            dl->AddRectFilled({ px + 1.0f, py + 1.0f }, { px + pw - 1.0f, py + hdrH }, kHeader, 6.0f);
            dl->AddLine({ px, py + hdrH }, { px + pw, py + hdrH }, kBorder, 1.1f);

            char hTxt[64];
            std::snprintf(hTxt, sizeof(hTxt), "P%d CHARACTER CREATOR", pid + 1);
            dl->AddText({ px + 16.0f, py + 9.0f }, accent, hTxt);
            dl->AddText({ px + 16.0f, py + 42.0f }, kMuted,
                st.closeUpZoom ? "Cam: Face Close-Up  [L3/R3] Zoom" : "Cam: Full Body  [L3/R3] Zoom");

            // 2. Smooth Horizontal Scrolling Vanilla/RaceMenu Category Tab Strip (LT / RT)
            const float tabY = py + hdrH + 6.0f;
            const float tabH = 42.0f;
            const float stripX0 = px + 30.0f;
            const float stripX1 = px + pw - 30.0f;
            const float stripW  = (std::max)(140.0f, stripX1 - stripX0);

            constexpr int kTabCnt = static_cast<int>(CreatorTab::kCount);
            std::array<float, kTabCnt> tabW{}, tabRelX{};
            float cursor = 0.0f;
            for (int t = 0; t < kTabCnt; ++t) {
                const auto tsz = ImGui::CalcTextSize(kTabNames[t]);
                tabW[t]    = (std::max)(80.0f, tsz.x + 28.0f);
                tabRelX[t] = cursor;
                cursor    += tabW[t] + 7.0f;
            }
            const float totalStripW = (cursor > 7.0f) ? (cursor - 7.0f) : 0.0f;
            const float maxScroll   = (std::max)(0.0f, totalStripW - stripW);
            const int   actTab      = std::clamp(static_cast<int>(st.tab), 0, kTabCnt - 1);
            const float targetScroll = std::clamp(tabRelX[actTab] + tabW[actTab] * 0.5f - stripW * 0.5f, 0.0f, maxScroll);
            st.tabScrollX += (targetScroll - st.tabScrollX) * (std::min)(1.0f, dt * 14.0f);
            st.tabScrollX  = std::clamp(st.tabScrollX, 0.0f, maxScroll);

            if (st.tabScrollX > 2.0f) {
                dl->AddText({ px + 10.0f, tabY + 7.0f }, accent, "<");
            }
            if (st.tabScrollX < maxScroll - 2.0f) {
                dl->AddText({ px + pw - 22.0f, tabY + 7.0f }, accent, ">");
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
            const float footH = 90.0f;
            const float footY = py + ph - footH;
            dl->AddLine({ px, footY }, { px + pw, footY }, kBorder, 1.1f);
            dl->AddText({ px + 16.0f, footY + 10.0f }, accent,
                "[LT/RT] Scroll Tabs   [< / >] Adjust   [RS] Rotate");
            dl->AddText({ px + 16.0f, footY + 46.0f }, kMuted,
                (pid == 0) ? "[X] Random   [Y] Full RaceMenu   [Start/B] Done" : "[X] Randomize   [Start/B] Done");

            // 4. Active Tab Rows
            const auto& rows = RowsForTab(st.tab);
            const int totalRows = static_cast<int>(rows.size());
            st.selRow = (totalRows > 0) ? std::clamp(st.selRow, 0, totalRows - 1) : 0;

            const float listTop = tabY + tabH + 10.0f;
            const float listBot = footY - 10.0f;
            const float rowH = 54.0f;
            const int maxVis = (std::max)(1, static_cast<int>((listBot - listTop) / rowH));
            int first = 0;
            if (st.selRow >= maxVis / 2) {
                first = (std::min)(st.selRow - maxVis / 2, (std::max)(0, totalRows - maxVis));
            }

            auto labelForRow = [&](RowKind rk) -> const char* {
                switch (rk) {
                case RowKind::kRace:                  return "Race";
                case RowKind::kSex:                   return "Body Type";
                case RowKind::kPreset:                return "Presets";
                case RowKind::kResetCharacter:        return "Reset Character";
                case RowKind::kVoice:                 return "Voice Type";
                case RowKind::kConfirm:               return "Finish";
                case RowKind::kWeight:                return "Weight";
                case RowKind::kHeight:                return "Height";
                case RowKind::kToggleOutfit:          return "Outfit Preview";
                case RowKind::kSkinTone:              return "Skin Tone";
                case RowKind::kFacePart:              return "Face Head Mesh";
                case RowKind::kComplexion:            return "Complexion";
                case RowKind::kScars:                 return "Scars";
                case RowKind::kEyes:                  return "Eye Color / Style";
                case RowKind::kEyeShape:              return "Eye Shape";
                case RowKind::kBrows:                 return "Brow Type";
                case RowKind::kMouthPart:             return "Mouth / Teeth";
                case RowKind::kMouthShape:            return "Mouth Shape";
                case RowKind::kNoseType:              return "Nose Type";
                case RowKind::kHair:                  return "Hair Style";
                case RowKind::kHairColor:             return "Hair Color";
                case RowKind::kBeard:                 return st.isFemale ? "Eyelashes / Extra" : "Facial Hair";
                case RowKind::kWarPaintStyle:         return "War Paint";
                case RowKind::kWarPaintColor:         return "War Paint Color";
                case RowKind::kWarPaintAlpha:         return "War Paint Opacity";
                case RowKind::kDirtStyle:             return "Dirt Style";
                case RowKind::kDirtColor:             return "Dirt Color";
                case RowKind::kDirtAlpha:             return "Dirt Opacity";
                case RowKind::kLipColor:              return "Lip Color";
                case RowKind::kLipAlpha:              return "Lip Opacity";
                case RowKind::kCheekColor:            return "Cheek Color";
                case RowKind::kCheekAlpha:            return "Cheek Opacity";
                case RowKind::kLowerCheekColor:       return "Lower Cheek Color";
                case RowKind::kLowerCheekAlpha:       return "Lower Cheek Opacity";
                case RowKind::kEyelinerColor:         return "Eyeliner Color";
                case RowKind::kEyelinerAlpha:         return "Eyeliner Opacity";
                case RowKind::kEyeUpperColor:         return "Eye Shadow (Upper)";
                case RowKind::kEyeUpperAlpha:         return "Upper Shadow Opacity";
                case RowKind::kEyeLowerColor:         return "Eye Shadow (Lower)";
                case RowKind::kEyeLowerAlpha:         return "Lower Shadow Opacity";
                case RowKind::kNoseTintColor:         return "Nose Tint Color";
                case RowKind::kNoseTintAlpha:         return "Nose Tint Opacity";
                case RowKind::kLaughColor:            return "Laugh Lines Color";
                case RowKind::kLaughAlpha:            return "Laugh Lines Opacity";
                case RowKind::kClearMakeup:           return "Reset Makeup";
                case RowKind::kClearFacePaint:        return "Reset Face Paint";
                case RowKind::kCotrPersonality:       return "Base Sculpt (COTR)";
                case RowKind::kCotrPersonalityWeight: return "Sculpt Strength";
                case RowKind::kCotrElfEar:            return "Elf Ear Point";
                case RowKind::kCotrEarSize:           return "Ear Size";
                case RowKind::kCotrEarHeight:         return "Ear Height";
                case RowKind::kCotrSharpTeeth:        return "Sharp Teeth";
                case RowKind::kCotrOrcTeeth:          return "Orc Tusks";
                case RowKind::kResetCotrMorphs:       return "Reset COTR Morphs";
                case RowKind::kCotrDetailsStyle:      return "Face Details (COTR)";
                case RowKind::kCotrDetailsColor:      return "Details Color";
                case RowKind::kCotrDetailsAlpha:      return "Details Opacity";
                case RowKind::kCotrMakeupStyle:       return "COTR Makeup";
                case RowKind::kCotrMakeupColor:       return "COTR Makeup Color";
                case RowKind::kCotrMakeupAlpha:       return "COTR Makeup Opacity";
                case RowKind::kCotrWarpaintStyle:     return "COTR Warpaint";
                case RowKind::kCotrWarpaintColor:     return "COTR Paint Color";
                case RowKind::kCotrWarpaintAlpha:     return "COTR Paint Opacity";
                case RowKind::kClearCotrOverlays:     return "Clear COTR Overlays";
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
                if (const auto* cb = FindCotrOvlBinding(rk); cb && rk == cb->alphaRow) {
                    const float a = s.cotrOvl[static_cast<int>(cb->slot)].alpha;
                    outNorm = a;
                    std::snprintf(outBuf, bufSz, "%.0f%%", a * 100.0f);
                    return true;
                }
                if (rk == RowKind::kCotrPersonalityWeight) {
                    outNorm = s.cotrPersonalityWeight;
                    std::snprintf(outBuf, bufSz, "%.0f%%", s.cotrPersonalityWeight * 100.0f);
                    return true;
                }
                if (rk == RowKind::kCotrElfEar) {
                    outNorm = s.cotrElfEar;
                    std::snprintf(outBuf, bufSz, "%.0f%%", s.cotrElfEar * 100.0f);
                    return true;
                }
                if (rk == RowKind::kCotrEarSize) {
                    outNorm = (s.cotrEarSize + 1.0f) * 0.5f;
                    std::snprintf(outBuf, bufSz, "%+.2f", s.cotrEarSize);
                    return true;
                }
                if (rk == RowKind::kCotrEarHeight) {
                    outNorm = (s.cotrEarHeight + 1.0f) * 0.5f;
                    std::snprintf(outBuf, bufSz, "%+.2f", s.cotrEarHeight);
                    return true;
                }
                if (rk == RowKind::kCotrSharpTeeth) {
                    outNorm = s.cotrSharpTeeth;
                    std::snprintf(outBuf, bufSz, "%.0f%%", s.cotrSharpTeeth * 100.0f);
                    return true;
                }
                if (rk == RowKind::kCotrOrcTeeth) {
                    outNorm = s.cotrOrcTeeth;
                    std::snprintf(outBuf, bufSz, "%.0f%%", s.cotrOrcTeeth * 100.0f);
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
                                          rk == RowKind::kResetCharacter || rk == RowKind::kToggleOutfit ||
                                          rk == RowKind::kClearMakeup || rk == RowKind::kClearFacePaint ||
                                          rk == RowKind::kClearCotrOverlays || rk == RowKind::kResetCotrMorphs);

                if (sel) {
                    dl->AddRectFilled({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, rowSel, 4.0f);
                    dl->AddRect      ({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, accent, 4.0f, 0, 1.4f);
                } else if ((r & 1) == 1) {
                    dl->AddRectFilled({ px + 10.0f, ry }, { px + pw - 16.0f, ry + rowH - 3.0f }, kRowAlt, 3.0f);
                }

                dl->AddText({ px + 18.0f, ry + 11.0f },
                    (rk == RowKind::kConfirm) ? accent : (sel ? accent : kMuted), labelForRow(rk));

                const float rightEdge = px + pw - 22.0f;
                const float sliderW   = pw * 0.42f;
                const float sliderX   = rightEdge - sliderW;

                float norm01 = 0.0f;
                char sBuf[32]{};
                if (isSliderRow(rk, norm01, sBuf, sizeof(sBuf), st)) {
                    DrawSliderBar(dl, sliderX, ry + 8.0f, sliderW, rowH - 16.0f, norm01, accent, sBuf);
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
                    } else if (const auto* cb = FindCotrOvlBinding(rk)) {
                        const int si = static_cast<int>(cb->slot);
                        const auto& assets = st.cat.cotrOverlays[si];
                        const auto& ov = st.cotrOvl[si];
                        if (rk == cb->styleRow) {
                            if (assets.empty()) val = "None";
                            else {
                                const int idx = std::clamp(ov.styleIdx, 0, static_cast<int>(assets.size()) - 1);
                                val = assets[idx].name;
                                if (assets.size() > 1 && idx > 0) {
                                    char c[20];
                                    std::snprintf(c, sizeof(c), " (%d/%zu)", idx, assets.size() - 1);
                                    if (val.size() > 14) val = val.substr(0, 14) + "..";
                                    val += c;
                                }
                            }
                        } else if (rk == cb->colorRow) {
                            const auto& col = kTintColors[std::clamp(ov.colorIdx, 0, static_cast<int>(kTintColors.size()) - 1)];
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
                        case RowKind::kResetCharacter:    val = "[A] Reset to Start"; break;
                        case RowKind::kToggleOutfit:      val = st.outfitHiddenForPreview ? "[A] Show Armor" : "[A] Hide Armor"; break;
                        case RowKind::kVoice:             val = idxVal(st.cat.voices, st.voiceIdx, "Default"); break;
                        case RowKind::kConfirm:           val = "[A] CONFIRM & PLAY"; break;
                        case RowKind::kClearMakeup:       val = "[A] Clear All Makeup"; break;
                        case RowKind::kClearFacePaint:    val = "[A] Clear All Paint";  break;
                        case RowKind::kClearCotrOverlays: val = "[A] Clear Overlays"; break;
                        case RowKind::kResetCotrMorphs:   val = "[A] Reset Morphs"; break;
                        case RowKind::kFacePart: {
                            val = idxVal(st.cat.faceParts, st.facePartIdx, "Default");
                            if (st.cat.faceParts.size() > 1) {
                                char c[24]; std::snprintf(c, sizeof(c), " (%d/%zu)", st.facePartIdx + 1, st.cat.faceParts.size());
                                if (val.size() > 14) val = val.substr(0, 14) + "..";
                                val += c;
                            }
                            break;
                        }
                        case RowKind::kMouthPart: {
                            val = idxVal(st.cat.mouthParts, st.mouthPartIdx, "Default");
                            if (st.cat.mouthParts.size() > 1) {
                                char c[24]; std::snprintf(c, sizeof(c), " (%d/%zu)", st.mouthPartIdx + 1, st.cat.mouthParts.size());
                                if (val.size() > 14) val = val.substr(0, 14) + "..";
                                val += c;
                            }
                            break;
                        }
                        case RowKind::kCotrPersonality: {
                            if (st.cat.cotrPersonalities.empty()) {
                                val = "Default";
                            } else {
                                const int pi = std::clamp(st.cotrPersonalityIdx, 0, static_cast<int>(st.cat.cotrPersonalities.size()) - 1);
                                val = st.cat.cotrPersonalities[pi].displayName;
                                if (st.cat.cotrPersonalities.size() > 1 && pi > 0) {
                                    char c[20]; std::snprintf(c, sizeof(c), " (%d/%zu)", pi, st.cat.cotrPersonalities.size() - 1);
                                    if (val.size() > 14) val = val.substr(0, 14) + "..";
                                    val += c;
                                }
                            }
                            break;
                        }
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
                    dl->AddText({ rightEdge - vsz.x, ry + 11.0f },
                        (rk == RowKind::kConfirm) ? accent : (sel ? kText : kMuted), val.c_str());

                    if (showSwatch) {
                        const float swSz = rowH - 18.0f;
                        const float sx = rightEdge - vsz.x - swSz - 10.0f;
                        const float sy = ry + 8.5f;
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

        void QueueRestoreOutfitLocked(int a_pid)
        {
            if (a_pid < 0 || a_pid > 1) return;
            if (g_cc[a_pid].outfitHiddenForPreview) {
                std::scoped_lock mlk(g_mutMtx);
                g_muts.push_back({ a_pid, RowKind::kRestoreOutfitIfHidden, 0, false, false, {} });
            }
        }
    }

    OuroborosCharCreator& OuroborosCharCreator::Get()
    {
        static OuroborosCharCreator inst;
        return inst;
    }

    void OuroborosCharCreator::AcquireSkeeInterfaces()
    {
        AcquireSkeeOnce();
    }

    void OuroborosCharCreator::OpenForBoth()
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

    void OuroborosCharCreator::ToggleForPlayer(int a_pid)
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
        } else {
            QueueRestoreOutfitLocked(a_pid);
        }
        (a_pid == 0 ? g_open0 : g_open1).store(st.open, std::memory_order_relaxed);
    }

    void OuroborosCharCreator::CloseAll()
    {
        std::scoped_lock lk(g_ccMtx);
        for (int i = 0; i < 2; ++i) {
            if (g_cc[i].open) QueueRestoreOutfitLocked(i);
            g_cc[i].open = false;
            g_cc[i].presetModalOpen = false;
        }
        g_open0.store(false, std::memory_order_relaxed);
        g_open1.store(false, std::memory_order_relaxed);
    }

    bool OuroborosCharCreator::IsOpenForPlayer(int a_pid) const
    {
        if (a_pid == 0) return g_open0.load(std::memory_order_relaxed);
        if (a_pid == 1) return g_open1.load(std::memory_order_relaxed);
        return false;
    }

    bool OuroborosCharCreator::IsAnyOpen() const
    {
        return g_open0.load(std::memory_order_relaxed) || g_open1.load(std::memory_order_relaxed);
    }

    bool OuroborosCharCreator::ProcessPadInput(int a_pid, PadSnapshot& a_ioPad, bool a_splitActive)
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
                QueueRestoreOutfitLocked(a_pid);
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
            } else if (edge & kPadY) {
                {
                    std::scoped_lock mlk(g_mutMtx);
                    g_muts.push_back({ a_pid, RowKind::kResetCharacter, 0, false, false, {} });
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
                                      rowK == RowKind::kResetCharacter || rowK == RowKind::kToggleOutfit ||
                                      rowK == RowKind::kClearMakeup || rowK == RowKind::kClearFacePaint ||
                                      rowK == RowKind::kClearCotrOverlays || rowK == RowKind::kResetCotrMorphs);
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
                } else if (rowK == RowKind::kResetCharacter || rowK == RowKind::kToggleOutfit ||
                           rowK == RowKind::kClearMakeup || rowK == RowKind::kClearFacePaint ||
                           rowK == RowKind::kClearCotrOverlays || rowK == RowKind::kResetCotrMorphs) {
                    std::scoped_lock mlk(g_mutMtx);
                    g_muts.push_back({ a_pid, rowK, 0, false, false, {} });
                } else if (rowK == RowKind::kConfirm) {
                    QueueRestoreOutfitLocked(a_pid);
                    st.open = false;
                    (a_pid == 0 ? g_open0 : g_open1).store(false, std::memory_order_relaxed);
                }
            }
        }

        if (edge & (kPadB | kPadStart)) {
            QueueRestoreOutfitLocked(a_pid);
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

    CharCreatorCamPose OuroborosCharCreator::GetCameraPose(int a_pid) const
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
        p.shoulderOffset = st.closeUpZoom ? -24.0f : -42.0f;
        return p;
    }

    void OuroborosCharCreator::TickMainThreadAndRender(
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
