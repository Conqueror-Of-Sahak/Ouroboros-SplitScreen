#include "PCH.h"

#include "splitcam/OuroborosAlyslcSkin.h"
#include "splitcam/OuroborosLobby.h"
#include "splitcam/OuroborosCharCreator.h"
#include "api/ALYSLC_API.h"

#include <imgui.h>

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace OuroborosSplitCam
{
    namespace
    {
        // Ouroboros dark obsidian + weathered gold/silver palette (couples seamlessly with SplitSlimUI)
        constexpr ImU32 kColOverlay    = IM_COL32(  4,   7,   9, 165);
        constexpr ImU32 kColBg         = IM_COL32( 12,  16,  15, 248);
        constexpr ImU32 kColHeader     = IM_COL32( 18,  24,  22, 252);
        constexpr ImU32 kColCard       = IM_COL32( 17,  22,  21, 240);
        constexpr ImU32 kColRowAlt     = IM_COL32( 22,  28,  26, 200);
        constexpr ImU32 kColRowSel     = IM_COL32( 38,  48,  38, 245);
        constexpr ImU32 kColBorder     = IM_COL32(158, 146, 114, 175);
        constexpr ImU32 kColBorderDim  = IM_COL32(118, 128, 116, 105);
        constexpr ImU32 kColGold       = IM_COL32(228, 200, 122, 255);
        constexpr ImU32 kColGoldDim    = IM_COL32(176, 152,  92, 210);
        constexpr ImU32 kColText       = IM_COL32(236, 234, 220, 255);
        constexpr ImU32 kColMuted      = IM_COL32(174, 182, 168, 225);
        constexpr ImU32 kColDisabled   = IM_COL32(110, 116, 108, 170);

        constexpr std::array<ImU32, 4> kPlayerAccents = {
            IM_COL32(165, 244, 106, 255), // P1 - #A5F46A (green)
            IM_COL32(119, 216, 255, 255), // P2 - #77D8FF (cyan/blue)
            IM_COL32(218, 150, 255, 255), // P3 - #DA96FF (violet)
            IM_COL32(255, 182, 100, 255)  // P4 - #FFB664 (amber)
        };

        enum class AlyslcMenuKind : int
        {
            kNone = 0,
            kMessageBox,
            kList,
            kWheel,
            kSelection,
            kStats,
            kTextEntry
        };

        struct ListRowEntry
        {
            std::string label;
            bool        hasChildren{ false };
            bool        enabled{ true };
        };

        struct WheelSlotEntry
        {
            std::string label;
            std::string subText;
            bool        enabled{ true };
        };

        struct SkillItem
        {
            const char* name{ "" };
            float       value{ 0.0f };
        };

        struct StatsData
        {
            std::string              name;
            std::string              raceName;
            std::uint16_t            level{ 1 };
            float                    hpCur{ 0.0f }, hpMax{ 100.0f };
            float                    mpCur{ 0.0f }, mpMax{ 100.0f };
            float                    spCur{ 0.0f }, spMax{ 100.0f };
            float                    carryCur{ 0.0f }, carryMax{ 300.0f };
            float                    armor{ 0.0f };
            std::array<SkillItem, 6> combat{};
            std::array<SkillItem, 6> magic{};
            std::array<SkillItem, 6> stealth{};
        };

        struct MenuSnapshot
        {
            AlyslcMenuKind              kind{ AlyslcMenuKind::kNone };
            int                         controlPid{ -1 };
            std::string                 controlActorName;
            std::string                 title;
            std::string                 bodyText;
            std::vector<ListRowEntry>   items;
            int                         selectedIndex{ 0 };
            int                         scrollPos{ 0 };
            std::vector<std::string>    msgButtons;
            bool                        isCancellable{ true };
            std::array<WheelSlotEntry, 8> wheelSlots{};
            int                         wheelCount{ 0 };
            std::string                 textInputValue;
            StatsData                   stats{};
        };

        std::mutex         g_skinMtx;
        MenuSnapshot       g_snap{};
        std::atomic<bool>  g_pollInFlight{ false };
        double             g_animTime{ 0.0 };
        bool               g_prevMouseLeft{ false };

        ALYSLC_API::IVALYSLC3* GetAlyslcApiCached()
        {
            static ALYSLC_API::IVALYSLC3* s_api = nullptr;
            if (!s_api) {
                if (auto* p = ALYSLC_API::RequestPluginAPI(ALYSLC_API::InterfaceVersion::V1)) {
                    s_api = static_cast<ALYSLC_API::IVALYSLC3*>(p);
                }
            }
            return s_api;
        }

        std::string ToLowerCopy(std::string_view s)
        {
            std::string out(s);
            std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return out;
        }

        std::string TrimCopy(std::string_view s)
        {
            std::size_t a = 0;
            while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
            std::size_t b = s.size();
            while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
            return std::string(s.substr(a, b - a));
        }

        void StripAlyslcPrefix(std::string& io_body, bool& out_isAlyslcTag)
        {
            const std::string low = ToLowerCopy(io_body);
            if (low.find("[alyslc]") != std::string::npos ||
                low.find("co-op") != std::string::npos ||
                low.find("coop") != std::string::npos ||
                low.find("companion") != std::string::npos ||
                low.find("summon") != std::string::npos ||
                low.find("player 1") != std::string::npos ||
                low.find("player 2") != std::string::npos ||
                low.find("controller") != std::string::npos) {
                out_isAlyslcTag = true;
            }
            if (io_body.size() >= 8 && _strnicmp(io_body.c_str(), "[ALYSLC]", 8) == 0) {
                io_body = TrimCopy(std::string_view(io_body).substr(8));
            }
        }

        bool TryGetStringMember(const RE::GFxValue& a_obj, const char* a_name, std::string& out_str)
        {
            RE::GFxValue v;
            if ((a_obj.IsObject() || a_obj.IsDisplayObject()) && a_obj.GetMember(a_name, &v) && v.IsString()) {
                if (const char* s = v.GetString()) {
                    out_str = s;
                    return true;
                }
            }
            return false;
        }

        bool TryGetBoolMember(const RE::GFxValue& a_obj, const char* a_name, bool& out_val)
        {
            RE::GFxValue v;
            if ((a_obj.IsObject() || a_obj.IsDisplayObject()) && a_obj.GetMember(a_name, &v) && v.IsBool()) {
                out_val = v.GetBool();
                return true;
            }
            return false;
        }

        bool TryGetIntMember(const RE::GFxValue& a_obj, const char* a_name, int& out_val)
        {
            RE::GFxValue v;
            if ((a_obj.IsObject() || a_obj.IsDisplayObject()) && a_obj.GetMember(a_name, &v) && v.IsNumber()) {
                out_val = static_cast<int>(std::lround(v.GetNumber()));
                return true;
            }
            return false;
        }

        bool FindObjectWithArrayMember(
            const RE::GFxValue& a_node,
            const char*         a_arrName,
            int                 a_depth,
            int&                io_budget,
            RE::GFxValue&       out_owner)
        {
            if (io_budget <= 0 || a_depth > 3) return false;
            if (!a_node.IsObject() && !a_node.IsDisplayObject()) return false;
            --io_budget;

            RE::GFxValue candidate;
            if (a_node.GetMember(a_arrName, &candidate) && candidate.IsArray()) {
                out_owner = a_node;
                return true;
            }

            std::vector<RE::GFxValue> children;
            a_node.VisitMembers([&](const char* a_name, const RE::GFxValue& a_val) {
                if (!a_name || !*a_name) return;
                if (a_name[0] == '_' && std::string_view(a_name) != "_parent") return;
                if (a_val.IsObject() || a_val.IsDisplayObject()) {
                    if (children.size() < 24) children.push_back(a_val);
                }
            });
            for (const auto& ch : children) {
                if (FindObjectWithArrayMember(ch, a_arrName, a_depth + 1, io_budget, out_owner)) {
                    return true;
                }
            }
            return false;
        }

        bool FindTextInputValue(
            const RE::GFxValue& a_node,
            int                 a_depth,
            int&                io_budget,
            std::string&        out_text)
        {
            if (io_budget <= 0 || a_depth > 3) return false;
            if (!a_node.IsObject() && !a_node.IsDisplayObject()) return false;
            --io_budget;

            for (const char* path : { "TextInputInstance", "TextInput", "textInput", "inputField" }) {
                RE::GFxValue sub;
                if (a_node.GetMember(path, &sub) && (sub.IsObject() || sub.IsDisplayObject())) {
                    if (TryGetStringMember(sub, "text", out_text)) return true;
                }
            }

            std::vector<RE::GFxValue> children;
            a_node.VisitMembers([&](const char* a_name, const RE::GFxValue& a_val) {
                if (!a_name || !*a_name) return;
                const std::string low = ToLowerCopy(a_name);
                if (low.find("textinput") != std::string::npos && (a_val.IsObject() || a_val.IsDisplayObject())) {
                    if (TryGetStringMember(a_val, "text", out_text)) {
                        children.clear();
                        io_budget = -999;
                        return;
                    }
                }
                if (a_val.IsDisplayObject() && children.size() < 20) {
                    children.push_back(a_val);
                }
            });
            if (io_budget <= -900) return true;
            for (const auto& ch : children) {
                if (FindTextInputValue(ch, a_depth + 1, io_budget, out_text)) return true;
            }
            return false;
        }

        bool ExtractListLikeMenu(const RE::GFxValue& a_root, MenuSnapshot& out_snap, const char* a_defaultTitle)
        {
            RE::GFxValue listOwner;
            bool foundOwner = false;
            for (const char* p : { "listMenu", "ListMenu", "selectionMenu", "SelectionMenu", "itemList", "list_mc", "List_mc" }) {
                RE::GFxValue sub;
                if (a_root.GetMember(p, &sub) && (sub.IsObject() || sub.IsDisplayObject())) {
                    RE::GFxValue inner;
                    if (sub.GetMember("itemList", &inner) && (inner.IsObject() || inner.IsDisplayObject())) {
                        RE::GFxValue arr;
                        if (inner.GetMember("entryList", &arr) && arr.IsArray()) {
                            listOwner = inner;
                            foundOwner = true;
                            break;
                        }
                    }
                    RE::GFxValue arr;
                    if (sub.GetMember("entryList", &arr) && arr.IsArray()) {
                        listOwner = sub;
                        foundOwner = true;
                        break;
                    }
                }
            }
            if (!foundOwner) {
                int budget = 48;
                foundOwner = FindObjectWithArrayMember(a_root, "entryList", 0, budget, listOwner);
            }
            if (!foundOwner) {
                int budget = 48;
                foundOwner = FindObjectWithArrayMember(a_root, "_entryList", 0, budget, listOwner);
            }
            if (!foundOwner) return false;

            RE::GFxValue entryList;
            if (!listOwner.GetMember("entryList", &entryList) || !entryList.IsArray()) {
                if (!listOwner.GetMember("_entryList", &entryList) || !entryList.IsArray()) {
                    return false;
                }
            }

            const std::uint32_t sz = entryList.GetArraySize();
            out_snap.items.clear();
            out_snap.items.reserve(sz);

            bool looksDebug = false;
            bool looksPreset = false;
            bool looksCustomize = false;
            for (std::uint32_t i = 0; i < sz; ++i) {
                RE::GFxValue item;
                if (!entryList.GetElement(i, &item)) continue;
                ListRowEntry row{};
                if (item.IsString()) {
                    row.label = item.GetString() ? item.GetString() : "";
                } else if (item.IsObject()) {
                    if (!TryGetStringMember(item, "text", row.label)) {
                        TryGetStringMember(item, "label", row.label);
                    }
                    TryGetBoolMember(item, "hasChildren", row.hasChildren);
                    bool en = true;
                    if (TryGetBoolMember(item, "enabled", en)) row.enabled = en;
                    bool dis = false;
                    if (TryGetBoolMember(item, "disabled", dis) && dis) row.enabled = false;
                }
                if (row.label.empty()) row.label = "(Unnamed)";
                const std::string low = ToLowerCopy(row.label);
                if (low.find("party options") != std::string::npos || low.find("god mode") != std::string::npos || low.find("respec") != std::string::npos) {
                    looksDebug = true;
                }
                if (low.find(".jslot") != std::string::npos || low.find("racemenu preset") != std::string::npos) {
                    looksPreset = true;
                }
                if (low.find("voice type") != std::string::npos || low.find("appearance preset") != std::string::npos) {
                    looksCustomize = true;
                }
                out_snap.items.push_back(std::move(row));
            }

            if (!TryGetIntMember(listOwner, "selectedIndex", out_snap.selectedIndex)) {
                TryGetIntMember(listOwner, "_selectedIndex", out_snap.selectedIndex);
            }
            if (!TryGetIntMember(listOwner, "scrollPosition", out_snap.scrollPos)) {
                out_snap.scrollPos = 0;
            }
            if (!out_snap.items.empty()) {
                out_snap.selectedIndex = std::clamp(out_snap.selectedIndex, 0, static_cast<int>(out_snap.items.size()) - 1);
            } else {
                out_snap.selectedIndex = 0;
            }

            std::string titleCandidate;
            if (!TryGetStringMember(a_root, "titleText", titleCandidate)) {
                TryGetStringMember(a_root, "TitleText", titleCandidate);
            }
            if (!titleCandidate.empty()) {
                out_snap.title = titleCandidate;
            } else if (looksDebug) {
                out_snap.title = "ALYSLC CO-OP DEBUG MENU";
            } else if (looksPreset) {
                out_snap.title = "SELECT RACEMENU PRESET";
            } else if (looksCustomize) {
                out_snap.title = "CO-OP CHARACTER OPTIONS";
            } else {
                out_snap.title = a_defaultTitle;
            }
            return !out_snap.items.empty();
        }

        bool ExtractWheelMenu(const RE::GFxValue& a_root, MenuSnapshot& out_snap)
        {
            RE::GFxValue wheelObj = a_root;
            for (const char* p : { "wheelMenu", "WheelMenu", "WheelBase", "wheelBase" }) {
                RE::GFxValue sub;
                if (a_root.GetMember(p, &sub) && (sub.IsObject() || sub.IsDisplayObject())) {
                    wheelObj = sub;
                    break;
                }
            }

            out_snap.wheelSlots = {};
            out_snap.wheelCount = 0;
            bool anyValid = false;
            bool looksMiniGames = false;

            auto recordSlot = [&](int idx, std::string lbl, std::string sub, bool en) {
                if (idx < 0 || idx >= 8) return;
                out_snap.wheelSlots[idx].label   = TrimCopy(lbl);
                out_snap.wheelSlots[idx].subText = TrimCopy(sub);
                out_snap.wheelSlots[idx].enabled = en;
                if (!out_snap.wheelSlots[idx].label.empty() || !out_snap.wheelSlots[idx].subText.empty()) {
                    anyValid = true;
                    out_snap.wheelCount = (std::max)(out_snap.wheelCount, idx + 1);
                }
                const std::string low = ToLowerCopy(out_snap.wheelSlots[idx].label + " " + out_snap.wheelSlots[idx].subText);
                if (low.find("stewrim") != std::string::npos || low.find("sweetroll") != std::string::npos || low.find("bowling") != std::string::npos) {
                    looksMiniGames = true;
                }
            };

            RE::GFxValue lblArr, txtArr, enArr;
            const bool hasLblArr = (wheelObj.GetMember("optionLabelText", &lblArr) && lblArr.IsArray()) ||
                                   (a_root.GetMember("optionLabelText", &lblArr) && lblArr.IsArray());
            const bool hasTxtArr = (wheelObj.GetMember("optionText", &txtArr) && txtArr.IsArray()) ||
                                   (a_root.GetMember("optionText", &txtArr) && txtArr.IsArray());
            const bool hasEnArr  = (wheelObj.GetMember("optionEnabled", &enArr) && enArr.IsArray()) ||
                                   (a_root.GetMember("optionEnabled", &enArr) && enArr.IsArray());

            if (hasLblArr || hasTxtArr) {
                for (int i = 0; i < 8; ++i) {
                    std::string l, s;
                    bool en = true;
                    RE::GFxValue el;
                    if (hasLblArr && static_cast<std::uint32_t>(i) < lblArr.GetArraySize() &&
                        lblArr.GetElement(i, &el) && el.IsString() && el.GetString()) {
                        l = el.GetString();
                    }
                    if (hasTxtArr && static_cast<std::uint32_t>(i) < txtArr.GetArraySize() &&
                        txtArr.GetElement(i, &el) && el.IsString() && el.GetString()) {
                        s = el.GetString();
                    }
                    if (hasEnArr && static_cast<std::uint32_t>(i) < enArr.GetArraySize() &&
                        enArr.GetElement(i, &el) && el.IsBool()) {
                        en = el.GetBool();
                    }
                    recordSlot(i, std::move(l), std::move(s), en);
                }
            }

            if (!anyValid) {
                RE::GFxValue entryArr;
                if ((wheelObj.GetMember("entryList", &entryArr) && entryArr.IsArray()) ||
                    (wheelObj.GetMember("_entryList", &entryArr) && entryArr.IsArray()) ||
                    (wheelObj.GetMember("_options", &entryArr) && entryArr.IsArray())) {
                    const std::uint32_t cnt = (std::min)(entryArr.GetArraySize(), 8u);
                    for (std::uint32_t i = 0; i < cnt; ++i) {
                        RE::GFxValue item;
                        if (!entryArr.GetElement(i, &item) || !item.IsObject()) continue;
                        std::string l, s;
                        bool en = true;
                        if (!TryGetStringMember(item, "label", l)) TryGetStringMember(item, "optionLabelText", l);
                        if (!TryGetStringMember(item, "text", s)) TryGetStringMember(item, "optionText", s);
                        TryGetBoolMember(item, "enabled", en);
                        recordSlot(static_cast<int>(i), std::move(l), std::move(s), en);
                    }
                }
            }

            int selIdx = -1;
            if (!TryGetIntMember(wheelObj, "selectedIndex", selIdx)) {
                if (!TryGetIntMember(wheelObj, "_selectedIndex", selIdx)) {
                    if (!TryGetIntMember(wheelObj, "_curClipIndex", selIdx)) {
                        TryGetIntMember(a_root, "selectedIndex", selIdx);
                    }
                }
            }

            if (!anyValid) {
                for (int i = 0; i < 8; ++i) {
                    char nm1[16], nm2[16];
                    std::snprintf(nm1, sizeof(nm1), "option%d", i);
                    std::snprintf(nm2, sizeof(nm2), "Option%d", i);
                    RE::GFxValue opt;
                    if ((wheelObj.GetMember(nm1, &opt) || wheelObj.GetMember(nm2, &opt) ||
                         a_root.GetMember(nm1, &opt) || a_root.GetMember(nm2, &opt)) &&
                        (opt.IsObject() || opt.IsDisplayObject())) {
                        std::string l, s;
                        bool en = true;
                        if (!TryGetStringMember(opt, "labelText", l)) TryGetStringMember(opt, "label", l);
                        if (!TryGetStringMember(opt, "text", s)) TryGetStringMember(opt, "optionText", s);
                        TryGetBoolMember(opt, "enabled", en);
                        bool childSel = false;
                        int frame = 1;
                        if (selIdx < 0 && ((TryGetBoolMember(opt, "selected", childSel) && childSel) ||
                                           (TryGetIntMember(opt, "_currentframe", frame) && frame == 2))) {
                            selIdx = i;
                        }
                        recordSlot(i, std::move(l), std::move(s), en);
                    }
                }
            }

            std::string activeName;
            RE::GFxValue nf;
            if ((wheelObj.GetMember("NameField", &nf) || a_root.GetMember("NameField", &nf)) &&
                (nf.IsObject() || nf.IsDisplayObject())) {
                TryGetStringMember(nf, "text", activeName);
            }
            if (selIdx < 0 && !activeName.empty()) {
                for (int i = 0; i < 8; ++i) {
                    if (_stricmp(out_snap.wheelSlots[i].label.c_str(), activeName.c_str()) == 0) {
                        selIdx = i;
                        break;
                    }
                }
            }

            out_snap.selectedIndex = (selIdx >= 0 && selIdx < 8) ? selIdx : 0;
            out_snap.bodyText = activeName;
            out_snap.title = looksMiniGames ? "CO-OP MINI-GAMES" : "CO-OP EMOTE WHEEL";
            return anyValid;
        }

        void PopulateLiveStats(RE::Actor* a_actor, StatsData& out_stats)
        {
            if (!a_actor) return;
            out_stats.name = a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : "Co-op Player";
            auto* race = a_actor->GetRace();
            out_stats.raceName = (race && race->GetName()) ? race->GetName() : "Nord";
            out_stats.level = a_actor->GetLevel();

            if (auto* avo = a_actor->AsActorValueOwner()) {
                auto maxOf = [&](RE::ActorValue av) {
                    return (std::max)(1.0f, avo->GetPermanentActorValue(av) +
                        a_actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, av));
                };
                out_stats.hpCur = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kHealth));
                out_stats.hpMax = maxOf(RE::ActorValue::kHealth);
                out_stats.mpCur = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kMagicka));
                out_stats.mpMax = maxOf(RE::ActorValue::kMagicka);
                out_stats.spCur = (std::max)(0.0f, avo->GetActorValue(RE::ActorValue::kStamina));
                out_stats.spMax = maxOf(RE::ActorValue::kStamina);
                out_stats.carryCur = avo->GetActorValue(RE::ActorValue::kInventoryWeight);
                out_stats.carryMax = (std::max)(1.0f, avo->GetActorValue(RE::ActorValue::kCarryWeight));
                out_stats.armor    = avo->GetActorValue(RE::ActorValue::kDamageResist);

                out_stats.combat = {{
                    { "One-Handed",  avo->GetActorValue(RE::ActorValue::kOneHanded) },
                    { "Two-Handed",  avo->GetActorValue(RE::ActorValue::kTwoHanded) },
                    { "Marksman",    avo->GetActorValue(RE::ActorValue::kArchery) },
                    { "Block",       avo->GetActorValue(RE::ActorValue::kBlock) },
                    { "Smithing",    avo->GetActorValue(RE::ActorValue::kSmithing) },
                    { "Heavy Armor", avo->GetActorValue(RE::ActorValue::kHeavyArmor) }
                }};
                out_stats.magic = {{
                    { "Alteration",  avo->GetActorValue(RE::ActorValue::kAlteration) },
                    { "Conjuration", avo->GetActorValue(RE::ActorValue::kConjuration) },
                    { "Destruction", avo->GetActorValue(RE::ActorValue::kDestruction) },
                    { "Illusion",    avo->GetActorValue(RE::ActorValue::kIllusion) },
                    { "Restoration", avo->GetActorValue(RE::ActorValue::kRestoration) },
                    { "Enchanting",  avo->GetActorValue(RE::ActorValue::kEnchanting) }
                }};
                out_stats.stealth = {{
                    { "Light Armor", avo->GetActorValue(RE::ActorValue::kLightArmor) },
                    { "Sneak",       avo->GetActorValue(RE::ActorValue::kSneak) },
                    { "Lockpicking", avo->GetActorValue(RE::ActorValue::kLockpicking) },
                    { "Pickpocket",  avo->GetActorValue(RE::ActorValue::kPickpocket) },
                    { "Speech",      avo->GetActorValue(RE::ActorValue::kSpeech) },
                    { "Alchemy",     avo->GetActorValue(RE::ActorValue::kAlchemy) }
                }};
            }
        }

        int ReadMessageBoxSelectedIndex(RE::GFxMovieView* a_movie, int a_btnCount)
        {
            if (!a_movie || a_btnCount <= 0) return 0;
            RE::GFxValue root;
            if (!a_movie->GetVariable(&root, "_root") || !root.IsDisplayObject()) return 0;

            RE::GFxValue msgMc = root;
            RE::GFxValue sub;
            if ((root.GetMember("MessageMenu", &sub) || root.GetMember("MessageBox", &sub)) &&
                (sub.IsObject() || sub.IsDisplayObject())) {
                msgMc = sub;
            }

            int idx = -1;
            if (TryGetIntMember(msgMc, "iSelectedIndex", idx) ||
                TryGetIntMember(msgMc, "SelectedIndex", idx) ||
                TryGetIntMember(msgMc, "selectedIndex", idx) ||
                TryGetIntMember(root, "iSelectedIndex", idx)) {
                if (idx >= 0 && idx < a_btnCount) return idx;
            }

            RE::GFxValue btnContainer;
            bool hasContainer = false;
            for (const char* cname : { "MessageButtons", "ButtonContainer", "Buttons", "ButtonList" }) {
                if ((msgMc.GetMember(cname, &btnContainer) || root.GetMember(cname, &btnContainer)) &&
                    (btnContainer.IsObject() || btnContainer.IsDisplayObject())) {
                    hasContainer = true;
                    break;
                }
            }
            if (hasContainer) {
                for (int i = 0; i < a_btnCount; ++i) {
                    char bn[24];
                    std::snprintf(bn, sizeof(bn), "Button%d", i);
                    RE::GFxValue btn;
                    if (!btnContainer.GetMember(bn, &btn)) {
                        std::snprintf(bn, sizeof(bn), "button%d", i);
                        btnContainer.GetMember(bn, &btn);
                    }
                    if (!btn.IsDisplayObject()) continue;
                    bool bVal = false;
                    int frame = 1;
                    if ((TryGetBoolMember(btn, "focused", bVal) && bVal) ||
                        (TryGetBoolMember(btn, "selected", bVal) && bVal) ||
                        (TryGetIntMember(btn, "_currentframe", frame) && frame == 2)) {
                        return i;
                    }
                }

                // Fallback: Visit ButtonContainer children and match selected state
                int foundChildSel = -1;
                int childIdx = 0;
                btnContainer.VisitMembers([&](const char*, const RE::GFxValue& a_val) {
                    if (foundChildSel >= 0 || !a_val.IsDisplayObject()) return;
                    bool bVal = false;
                    int frame = 1;
                    if ((TryGetBoolMember(a_val, "focused", bVal) && bVal) ||
                        (TryGetBoolMember(a_val, "selected", bVal) && bVal) ||
                        (TryGetIntMember(a_val, "_currentframe", frame) && frame == 2)) {
                        foundChildSel = std::clamp(childIdx, 0, a_btnCount - 1);
                    }
                    ++childIdx;
                });
                if (foundChildSel >= 0) return foundChildSel;
            }
            return 0;
        }

        void PollMenusOnMainThread(bool a_mainMenuOpen)
        {
            MenuSnapshot next{};
            auto* ui = RE::UI::GetSingleton();
            if (!ui || OuroborosLobby::Get().IsLobbyOpen() || OuroborosCharCreator::Get().IsAnyOpen()) {
                std::scoped_lock lk(g_skinMtx);
                g_snap = std::move(next);
                return;
            }

            auto* api = GetAlyslcApiCached();
            if (api && api->IsSessionActive()) {
                next.controlPid = api->GetMenuControlPID();
                if (auto ah = api->GetMenuControlPlayer(); auto ptr = ah.get()) {
                    if (auto* act = ptr.get()) {
                        next.controlActorName = act->GetDisplayFullName() ? act->GetDisplayFullName() : "";
                    }
                }
            }

            // Priority 1: MessageBoxMenu (higher modal layer over CustomMenu!)
            if (ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME)) {
                if (auto* data = RE::MessageBoxMenu::GetCurrentMessageBoxData()) {
                    std::string body = data->bodyText.c_str() ? data->bodyText.c_str() : "";
                    bool isAlyslcTag = false;
                    StripAlyslcPrefix(body, isAlyslcTag);

                    if (!a_mainMenuOpen || isAlyslcTag) {
                        next.kind = AlyslcMenuKind::kMessageBox;
                        next.title = isAlyslcTag ? "ALYSLC CO-OP" : "CONFIRMATION";
                        next.bodyText = std::move(body);
                        next.isCancellable = data->isCancellable;
                        for (const auto& b : data->buttonText) {
                            next.msgButtons.emplace_back(b.c_str() ? b.c_str() : "OK");
                        }
                        if (next.msgButtons.empty()) next.msgButtons.emplace_back("OK");

                        if (auto mm = ui->GetMenu(RE::MessageBoxMenu::MENU_NAME); mm && mm->uiMovie) {
                            next.selectedIndex = ReadMessageBoxSelectedIndex(
                                mm->uiMovie.get(), static_cast<int>(next.msgButtons.size()));
                            RE::GFxValue root;
                            if (mm->uiMovie->GetVariable(&root, "_root") && root.IsDisplayObject()) {
                                root.SetMember("_alpha", RE::GFxValue(0.0));
                            }
                        }

                        std::scoped_lock lk(g_skinMtx);
                        g_snap = std::move(next);
                        return;
                    }
                }
            }

            // Priority 2: UIExtensions CustomMenu (listmenu, wheelmenu, selectionmenu, statssheetmenu, textentrymenu)
            if (ui->IsMenuOpen("CustomMenu")) {
                if (auto cm = ui->GetMenu("CustomMenu"); cm && cm->uiMovie) {
                    RE::GFxValue root, urlVal;
                    if (cm->uiMovie->GetVariable(&root, "_root") && root.IsDisplayObject() &&
                        root.GetMember("_url", &urlVal) && urlVal.IsString() && urlVal.GetString()) {
                        const std::string lowUrl = ToLowerCopy(urlVal.GetString());
                        bool skinned = false;

                        if (lowUrl.find("listmenu") != std::string::npos) {
                            next.kind = AlyslcMenuKind::kList;
                            skinned = ExtractListLikeMenu(root, next, "CO-OP MENU");
                        } else if (lowUrl.find("wheelmenu") != std::string::npos) {
                            next.kind = AlyslcMenuKind::kWheel;
                            skinned = ExtractWheelMenu(root, next);
                        } else if (lowUrl.find("selectionmenu") != std::string::npos) {
                            next.kind = AlyslcMenuKind::kSelection;
                            skinned = ExtractListLikeMenu(root, next, "SELECT CHARACTER");
                        } else if (lowUrl.find("statssheetmenu") != std::string::npos) {
                            next.kind = AlyslcMenuKind::kStats;
                            next.title = "CO-OP PLAYER STATS";
                            RE::Actor* target = nullptr;
                            if (api && api->IsSessionActive()) {
                                if (auto ah = api->GetMenuControlPlayer(); auto ptr = ah.get()) target = ptr.get();
                            }
                            if (!target) target = RE::PlayerCharacter::GetSingleton();
                            if (target) {
                                PopulateLiveStats(target, next.stats);
                                skinned = true;
                            }
                        } else if (lowUrl.find("textentrymenu") != std::string::npos) {
                            next.kind = AlyslcMenuKind::kTextEntry;
                            next.title = "ENTER TEXT";
                            int budget = 40;
                            FindTextInputValue(root, 0, budget, next.textInputValue);
                            RE::GFxValue sub;
                            if (!TryGetStringMember(root, "Description", next.bodyText)) {
                                if (root.GetMember("textEntry", &sub) && (sub.IsObject() || sub.IsDisplayObject())) {
                                    RE::GFxValue desc;
                                    if (sub.GetMember("Description", &desc) && desc.IsDisplayObject()) {
                                        TryGetStringMember(desc, "text", next.bodyText);
                                    }
                                }
                            }
                            skinned = true;
                        }

                        if (skinned) {
                            root.SetMember("_alpha", RE::GFxValue(0.0));
                        } else {
                            root.SetMember("_alpha", RE::GFxValue(100.0));
                            next.kind = AlyslcMenuKind::kNone;
                        }
                    }
                }
            }

            std::scoped_lock lk(g_skinMtx);
            g_snap = std::move(next);
        }

        void DrawOuroborosFrame(ImDrawList* dl, float px, float py, float pw, float ph, ImU32 accent, float hdrH,
                                const char* title, const std::string& playerBadge)
        {
            dl->AddRectFilled({ px, py }, { px + pw, py + ph }, kColBg, 7.0f);
            dl->AddRect      ({ px, py }, { px + pw, py + ph }, kColBorder, 7.0f, 0, 2.0f);
            dl->AddRect      ({ px + 4.0f, py + 4.0f }, { px + pw - 4.0f, py + ph - 4.0f }, kColBorderDim, 5.0f, 0, 1.0f);

            // Corner diamond accents
            for (const ImVec2 c : { ImVec2{ px + 4.0f, py + 4.0f }, ImVec2{ px + pw - 4.0f, py + 4.0f },
                                    ImVec2{ px + 4.0f, py + ph - 4.0f }, ImVec2{ px + pw - 4.0f, py + ph - 4.0f } }) {
                dl->AddQuadFilled({ c.x, c.y - 5.0f }, { c.x + 5.0f, c.y }, { c.x, c.y + 5.0f }, { c.x - 5.0f, c.y }, kColGold);
            }

            dl->AddRectFilled({ px + 5.0f, py + 5.0f }, { px + pw - 5.0f, py + hdrH }, kColHeader, 4.0f);
            dl->AddLine({ px + 5.0f, py + hdrH }, { px + pw - 5.0f, py + hdrH }, kColBorder, 1.4f);

            const auto tsz = ImGui::CalcTextSize(title);
            dl->AddText({ px + 22.0f, py + (hdrH - tsz.y) * 0.5f }, kColGold, title);

            if (!playerBadge.empty()) {
                const auto bsz = ImGui::CalcTextSize(playerBadge.c_str());
                const float bx1 = px + pw - 18.0f;
                const float bx0 = bx1 - bsz.x - 24.0f;
                const float by0 = py + 11.0f;
                const float by1 = py + hdrH - 11.0f;
                dl->AddRectFilled({ bx0, by0 }, { bx1, by1 }, IM_COL32(18, 26, 22, 240), 4.0f);
                dl->AddRect      ({ bx0, by0 }, { bx1, by1 }, accent, 4.0f, 0, 1.5f);
                dl->AddText({ bx0 + 12.0f, py + (hdrH - bsz.y) * 0.5f }, accent, playerBadge.c_str());
            }
        }
    }

    OuroborosAlyslcSkin& OuroborosAlyslcSkin::Get()
    {
        static OuroborosAlyslcSkin inst;
        return inst;
    }

    void OuroborosAlyslcSkin::TickAndRender(
        ImDrawList* a_dl,
        float       a_screenW,
        float       a_screenH,
        float       a_dt,
        bool        a_mainMenuOpen)
    {
        g_animTime += a_dt;

        if (!g_pollInFlight.exchange(true, std::memory_order_acq_rel)) {
            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([a_mainMenuOpen]() {
                    struct Guard { ~Guard() { g_pollInFlight.store(false, std::memory_order_release); } } g;
                    PollMenusOnMainThread(a_mainMenuOpen);
                });
            } else {
                g_pollInFlight.store(false, std::memory_order_release);
            }
        }

        MenuSnapshot snap{};
        {
            std::scoped_lock lk(g_skinMtx);
            snap = g_snap;
        }
        if (snap.kind == AlyslcMenuKind::kNone || !a_dl) {
            return;
        }

        const ImU32 accent = (snap.controlPid >= 0 && snap.controlPid < 4)
            ? kPlayerAccents[snap.controlPid]
            : kColGold;

        std::string badge;
        if (snap.controlPid >= 0 && snap.controlPid < 4) {
            if (!snap.controlActorName.empty()) {
                badge = "P" + std::to_string(snap.controlPid + 1) + ": " + snap.controlActorName;
            } else {
                badge = "P" + std::to_string(snap.controlPid + 1) + " CONTROL";
            }
        }

        POINT pt{};
        ::GetCursorPos(&pt);
        if (HWND fg = ::GetForegroundWindow()) ::ScreenToClient(fg, &pt);
        const ImVec2 mouse{ static_cast<float>(pt.x), static_cast<float>(pt.y) };
        const bool mouseDown = (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        const bool mouseClick = mouseDown && !g_prevMouseLeft;
        g_prevMouseLeft = mouseDown;
        auto inRect = [&](float x0, float y0, float x1, float y1) {
            return mouse.x >= x0 && mouse.x <= x1 && mouse.y >= y0 && mouse.y <= y1;
        };

        // Dim background subtly behind ALYSLC menus
        a_dl->AddRectFilled({ 0.0f, 0.0f }, { a_screenW, a_screenH }, kColOverlay);

        const float hdrH = 66.0f;
        const float footH = 58.0f;

        if (snap.kind == AlyslcMenuKind::kMessageBox) {
            const float pw = std::clamp(a_screenW * 0.48f, 700.0f, 1080.0f);
            const float wrapW = pw - 56.0f;
            const auto bsz = snap.bodyText.empty()
                ? ImVec2{ 0.0f, 40.0f }
                : ImGui::CalcTextSize(snap.bodyText.c_str(), nullptr, false, wrapW);
            const int nBtns = static_cast<int>(snap.msgButtons.size());
            const bool vertical = (nBtns > 3) || [&]() {
                float sumW = 40.0f;
                for (const auto& b : snap.msgButtons) sumW += ImGui::CalcTextSize(b.c_str()).x + 56.0f;
                return sumW > (pw - 40.0f);
            }();
            const float btnH = 54.0f;
            const float btnAreaH = vertical ? (nBtns * (btnH + 10.0f) + 14.0f) : (btnH + 20.0f);
            const float bodyAreaH = std::clamp(bsz.y + 44.0f, 96.0f, a_screenH * 0.52f);
            const float ph = hdrH + bodyAreaH + btnAreaH + 22.0f;
            const float px = (a_screenW - pw) * 0.5f;
            const float py = (a_screenH - ph) * 0.5f;

            DrawOuroborosFrame(a_dl, px, py, pw, ph, accent, hdrH, snap.title.c_str(), badge);

            a_dl->PushClipRect({ px + 18.0f, py + hdrH + 12.0f }, { px + pw - 18.0f, py + hdrH + bodyAreaH }, true);
            a_dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                { px + 28.0f, py + hdrH + 18.0f }, kColText,
                snap.bodyText.c_str(), nullptr, wrapW);
            a_dl->PopClipRect();

            const float byStart = py + hdrH + bodyAreaH + 6.0f;
            a_dl->AddLine({ px + 18.0f, byStart - 4.0f }, { px + pw - 18.0f, byStart - 4.0f }, kColBorderDim, 1.0f);

            if (vertical) {
                for (int i = 0; i < nBtns; ++i) {
                    const float bx0 = px + 28.0f;
                    const float bx1 = px + pw - 28.0f;
                    const float by0 = byStart + 4.0f + i * (btnH + 10.0f);
                    const float by1 = by0 + btnH;
                    const bool hov = inRect(bx0, by0, bx1, by1);
                    const bool sel = (i == snap.selectedIndex) || hov;
                    a_dl->AddRectFilled({ bx0, by0 }, { bx1, by1 }, sel ? kColRowSel : kColCard, 5.0f);
                    a_dl->AddRect      ({ bx0, by0 }, { bx1, by1 }, sel ? accent : kColBorderDim, 5.0f, 0, sel ? 1.8f : 1.0f);
                    if (sel) a_dl->AddRectFilled({ bx0 + 3.0f, by0 + 6.0f }, { bx0 + 8.0f, by1 - 6.0f }, accent, 2.0f);
                    const auto lsz = ImGui::CalcTextSize(snap.msgButtons[i].c_str());
                    a_dl->AddText({ bx0 + (bx1 - bx0 - lsz.x) * 0.5f, by0 + (btnH - lsz.y) * 0.5f },
                        sel ? kColGold : kColText, snap.msgButtons[i].c_str());
                    if (hov && mouseClick) {
                        if (auto* tasks = SKSE::GetTaskInterface()) {
                            tasks->AddTask([i]() { RE::MessageBoxMenu::SelectOption(i); });
                        }
                    }
                }
            } else {
                const float totalGap = (nBtns - 1) * 14.0f;
                const float bw = (pw - 56.0f - totalGap) / static_cast<float>((std::max)(1, nBtns));
                for (int i = 0; i < nBtns; ++i) {
                    const float bx0 = px + 28.0f + i * (bw + 14.0f);
                    const float bx1 = bx0 + bw;
                    const float by0 = byStart + 8.0f;
                    const float by1 = by0 + btnH;
                    const bool hov = inRect(bx0, by0, bx1, by1);
                    const bool sel = (i == snap.selectedIndex) || hov;
                    a_dl->AddRectFilled({ bx0, by0 }, { bx1, by1 }, sel ? kColRowSel : kColCard, 5.0f);
                    a_dl->AddRect      ({ bx0, by0 }, { bx1, by1 }, sel ? accent : kColBorderDim, 5.0f, 0, sel ? 1.8f : 1.0f);
                    const auto lsz = ImGui::CalcTextSize(snap.msgButtons[i].c_str());
                    a_dl->AddText({ bx0 + (bw - lsz.x) * 0.5f, by0 + (btnH - lsz.y) * 0.5f },
                        sel ? kColGold : kColText, snap.msgButtons[i].c_str());
                    if (hov && mouseClick) {
                        if (auto* tasks = SKSE::GetTaskInterface()) {
                            tasks->AddTask([i]() { RE::MessageBoxMenu::SelectOption(i); });
                        }
                    }
                }
            }
            return;
        }

        if (snap.kind == AlyslcMenuKind::kList || snap.kind == AlyslcMenuKind::kSelection) {
            const float pw = std::clamp(a_screenW * 0.56f, 680.0f, 1000.0f);
            const float rowH = 54.0f;
            const int total = static_cast<int>(snap.items.size());
            const int visRows = std::clamp(total, 5, 11);
            const float listH = visRows * rowH;
            const float ph = hdrH + listH + footH + 22.0f;
            const float px = (a_screenW - pw) * 0.5f;
            const float py = (a_screenH - ph) * 0.5f;

            DrawOuroborosFrame(a_dl, px, py, pw, ph, accent, hdrH, snap.title.c_str(), badge);

            const float listTop = py + hdrH + 10.0f;
            const float listBot = py + ph - footH - 8.0f;
            const int maxVis = (std::max)(1, static_cast<int>((listBot - listTop) / rowH));
            int first = snap.scrollPos;
            if (snap.selectedIndex < first) first = snap.selectedIndex;
            if (snap.selectedIndex >= first + maxVis) first = snap.selectedIndex - maxVis + 1;
            first = std::clamp(first, 0, (std::max)(0, total - maxVis));

            a_dl->PushClipRect({ px + 14.0f, listTop }, { px + pw - 22.0f, listBot }, true);
            float ry = listTop;
            for (int i = first; i < total && ry + 8.0f < listBot; ++i) {
                const auto& item = snap.items[i];
                const bool sel = (i == snap.selectedIndex);
                const float rx0 = px + 18.0f;
                const float rx1 = px + pw - 28.0f;
                if (sel) {
                    a_dl->AddRectFilled({ rx0, ry }, { rx1, ry + rowH - 5.0f }, kColRowSel, 5.0f);
                    a_dl->AddRect      ({ rx0, ry }, { rx1, ry + rowH - 5.0f }, accent, 5.0f, 0, 1.8f);
                    a_dl->AddRectFilled({ rx0 + 3.0f, ry + 6.0f }, { rx0 + 8.0f, ry + rowH - 11.0f }, accent, 2.0f);
                } else if ((i & 1) == 1) {
                    a_dl->AddRectFilled({ rx0, ry }, { rx1, ry + rowH - 5.0f }, kColRowAlt, 4.0f);
                }
                const ImU32 col = !item.enabled ? kColDisabled : (sel ? kColGold : kColText);
                a_dl->AddText({ rx0 + 18.0f, ry + 11.0f }, col, item.label.c_str());
                if (item.hasChildren) {
                    a_dl->AddText({ rx1 - 30.0f, ry + 11.0f }, sel ? accent : kColMuted, ">");
                }
                ry += rowH;
            }
            a_dl->PopClipRect();

            if (total > maxVis) {
                const float trackH = listBot - listTop;
                const float thumbH = (std::max)(28.0f, trackH * (static_cast<float>(maxVis) / static_cast<float>(total)));
                const float frac = static_cast<float>(first) / static_cast<float>((std::max)(1, total - maxVis));
                const float ty0 = listTop + (trackH - thumbH) * frac;
                a_dl->AddRectFilled({ px + pw - 14.0f, listTop }, { px + pw - 8.0f, listBot }, IM_COL32(255, 255, 255, 24), 3.0f);
                a_dl->AddRectFilled({ px + pw - 14.0f, ty0 }, { px + pw - 8.0f, ty0 + thumbH }, accent, 3.0f);
            }

            const float footY = py + ph - footH;
            a_dl->AddLine({ px + 14.0f, footY }, { px + pw - 14.0f, footY }, kColBorderDim, 1.1f);
            char footTxt[128];
            std::snprintf(footTxt, sizeof(footTxt), "[A / Enter] Select   [B / Esc] Back   (%d/%d)",
                total > 0 ? snap.selectedIndex + 1 : 0, total);
            a_dl->AddText({ px + 22.0f, footY + 13.0f }, kColMuted, footTxt);
            return;
        }

        if (snap.kind == AlyslcMenuKind::kWheel) {
            const float radius = std::clamp(a_screenH * 0.25f, 220.0f, 330.0f);
            const float outerR = radius + 24.0f;
            const float innerR = radius * 0.46f;
            const ImVec2 center{ a_screenW * 0.5f, a_screenH * 0.5f };

            // Top banner
            const float bw = 540.0f;
            DrawOuroborosFrame(a_dl, center.x - bw * 0.5f, 44.0f, bw, hdrH, accent, hdrH, snap.title.c_str(), badge);

            // Outer obsidian medallion ring + 8 slices
            a_dl->AddCircleFilled(center, outerR + 10.0f, kColBg, 48);
            a_dl->AddCircle      (center, outerR + 10.0f, kColBorder, 48, 2.2f);
            a_dl->AddCircle      (center, outerR, kColBorderDim, 48, 1.0f);

            constexpr float kTwoPi = 6.2831853f;
            const float step = kTwoPi / 8.0f;
            for (int i = 0; i < 8; ++i) {
                const float ang = -kTwoPi * 0.25f + i * step; // slot 0 at 12 o'clock
                const float a0 = ang - step * 0.47f;
                const float a1 = ang + step * 0.47f;
                const bool sel = (i == snap.selectedIndex);
                const auto& ws = snap.wheelSlots[i];
                const bool valid = !ws.label.empty() || !ws.subText.empty();

                const ImVec2 p0{ center.x + std::cos(a0) * innerR, center.y + std::sin(a0) * innerR };
                const ImVec2 p1{ center.x + std::cos(a0) * outerR, center.y + std::sin(a0) * outerR };
                const ImVec2 p2{ center.x + std::cos(a1) * outerR, center.y + std::sin(a1) * outerR };
                const ImVec2 p3{ center.x + std::cos(a1) * innerR, center.y + std::sin(a1) * innerR };
                a_dl->AddQuadFilled(p0, p1, p2, p3, sel ? kColRowSel : (valid ? kColCard : IM_COL32(14, 18, 17, 170)));
                a_dl->AddQuad      (p0, p1, p2, p3, sel ? accent : kColBorderDim, sel ? 2.2f : 1.0f);

                if (valid) {
                    const float pillR = outerR + 96.0f;
                    const ImVec2 pos{ center.x + std::cos(ang) * pillR * 1.18f, center.y + std::sin(ang) * pillR * 0.92f };
                    const std::string& disp = !ws.label.empty() ? ws.label : ws.subText;
                    const auto dsz = ImGui::CalcTextSize(disp.c_str());
                    const float pw2 = (std::max)(180.0f, dsz.x + 32.0f);
                    const float ph2 = 44.0f;
                    const ImVec2 plo{ pos.x - pw2 * 0.5f, pos.y - ph2 * 0.5f };
                    const ImVec2 phi{ pos.x + pw2 * 0.5f, pos.y + ph2 * 0.5f };
                    a_dl->AddRectFilled(plo, phi, sel ? kColRowSel : kColBg, 5.0f);
                    a_dl->AddRect      (plo, phi, sel ? accent : kColBorder, 5.0f, 0, sel ? 2.0f : 1.2f);
                    a_dl->AddText({ pos.x - dsz.x * 0.5f, pos.y - dsz.y * 0.5f },
                        !ws.enabled ? kColDisabled : (sel ? kColGold : kColText), disp.c_str());
                }
            }

            // Center medallion with active slot text
            a_dl->AddCircleFilled(center, innerR - 6.0f, kColHeader, 40);
            a_dl->AddCircle      (center, innerR - 6.0f, accent, 40, 2.0f);
            const auto& cur = snap.wheelSlots[std::clamp(snap.selectedIndex, 0, 7)];
            const std::string& centerLbl = !cur.label.empty() ? cur.label : (!snap.bodyText.empty() ? snap.bodyText : "Select");
            const auto csz = ImGui::CalcTextSize(centerLbl.c_str());
            a_dl->AddText({ center.x - csz.x * 0.5f, center.y - csz.y - 4.0f }, kColGold, centerLbl.c_str());
            if (!cur.subText.empty()) {
                const auto ssz = ImGui::CalcTextSize(cur.subText.c_str(), nullptr, false, innerR * 1.6f);
                a_dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    { center.x - ssz.x * 0.5f, center.y + 8.0f }, kColMuted,
                    cur.subText.c_str(), nullptr, innerR * 1.6f);
            }
            return;
        }

        if (snap.kind == AlyslcMenuKind::kStats) {
            const float pw = std::clamp(a_screenW * 0.72f, 940.0f, 1340.0f);
            const float ph = std::clamp(a_screenH * 0.72f, 560.0f, 780.0f);
            const float px = (a_screenW - pw) * 0.5f;
            const float py = (a_screenH - ph) * 0.5f;

            DrawOuroborosFrame(a_dl, px, py, pw, ph, accent, hdrH, snap.title.c_str(), badge);

            const float topY = py + hdrH + 14.0f;
            char sub[192];
            std::snprintf(sub, sizeof(sub), "%s   |   Level %u %s   |   Armor %.0f   |   Carry %.0f / %.0f",
                snap.stats.name.c_str(), snap.stats.level, snap.stats.raceName.c_str(),
                snap.stats.armor, snap.stats.carryCur, snap.stats.carryMax);
            a_dl->AddText({ px + 24.0f, topY }, kColText, sub);

            const float barY = topY + 42.0f;
            const float barW = (pw - 84.0f) / 3.0f;
            const float barH = 34.0f;
            struct VBar { const char* lbl; float cur; float mx; ImU32 col; };
            const std::array<VBar, 3> bars = {{
                { "HP", snap.stats.hpCur, snap.stats.hpMax, IM_COL32(190, 48, 56, 235) },
                { "MP", snap.stats.mpCur, snap.stats.mpMax, IM_COL32( 54,116,204, 235) },
                { "SP", snap.stats.spCur, snap.stats.spMax, IM_COL32( 58,176, 84, 235) }
            }};
            for (int i = 0; i < 3; ++i) {
                const float bx = px + 24.0f + i * (barW + 18.0f);
                const float frac = std::clamp(bars[i].cur / (std::max)(1.0f, bars[i].mx), 0.0f, 1.0f);
                a_dl->AddRectFilled({ bx, barY }, { bx + barW, barY + barH }, kColCard, 4.0f);
                if (frac > 0.01f) {
                    a_dl->AddRectFilled({ bx + 2.0f, barY + 2.0f }, { bx + 2.0f + (barW - 4.0f) * frac, barY + barH - 2.0f }, bars[i].col, 3.0f);
                }
                a_dl->AddRect({ bx, barY }, { bx + barW, barY + barH }, kColBorder, 4.0f, 0, 1.2f);
                char bt[48];
                std::snprintf(bt, sizeof(bt), "%s %.0f / %.0f", bars[i].lbl, bars[i].cur, bars[i].mx);
                const auto btsz = ImGui::CalcTextSize(bt);
                a_dl->AddText({ bx + (barW - btsz.x) * 0.5f, barY + (barH - btsz.y) * 0.5f }, kColText, bt);
            }

            const float gridY = barY + barH + 22.0f;
            const float colW = (pw - 84.0f) / 3.0f;
            struct ColSpec { const char* hdr; const std::array<SkillItem, 6>* skills; };
            const std::array<ColSpec, 3> cols = {{
                { "COMBAT",  &snap.stats.combat },
                { "MAGIC",   &snap.stats.magic },
                { "STEALTH", &snap.stats.stealth }
            }};
            for (int c = 0; c < 3; ++c) {
                const float cx = px + 24.0f + c * (colW + 18.0f);
                a_dl->AddRectFilled({ cx, gridY }, { cx + colW, py + ph - footH - 14.0f }, kColCard, 5.0f);
                a_dl->AddRect      ({ cx, gridY }, { cx + colW, py + ph - footH - 14.0f }, kColBorderDim, 5.0f, 0, 1.1f);
                a_dl->AddText({ cx + 16.0f, gridY + 10.0f }, kColGold, cols[c].hdr);
                a_dl->AddLine({ cx + 14.0f, gridY + 46.0f }, { cx + colW - 14.0f, gridY + 46.0f }, kColBorderDim, 1.0f);
                for (int r = 0; r < 6; ++r) {
                    const float ry = gridY + 56.0f + r * 46.0f;
                    const auto& sk = (*cols[c].skills)[r];
                    a_dl->AddText({ cx + 16.0f, ry }, kColText, sk.name);
                    char vbuf[16];
                    std::snprintf(vbuf, sizeof(vbuf), "%.0f", sk.value);
                    const auto vsz = ImGui::CalcTextSize(vbuf);
                    a_dl->AddText({ cx + colW - 18.0f - vsz.x, ry }, accent, vbuf);
                }
            }

            const float footY = py + ph - footH;
            a_dl->AddLine({ px + 14.0f, footY }, { px + pw - 14.0f, footY }, kColBorderDim, 1.1f);
            a_dl->AddText({ px + 24.0f, footY + 13.0f }, kColMuted, "[B / Start] Close Stats Sheet");
            return;
        }

        if (snap.kind == AlyslcMenuKind::kTextEntry) {
            const float pw = std::clamp(a_screenW * 0.44f, 620.0f, 860.0f);
            const float ph = hdrH + (snap.bodyText.empty() ? 168.0f : 220.0f);
            const float px = (a_screenW - pw) * 0.5f;
            const float py = (a_screenH - ph) * 0.5f;

            DrawOuroborosFrame(a_dl, px, py, pw, ph, accent, hdrH, snap.title.c_str(), badge);

            float yCur = py + hdrH + 16.0f;
            if (!snap.bodyText.empty()) {
                a_dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                    { px + 24.0f, yCur }, kColMuted, snap.bodyText.c_str(), nullptr, pw - 48.0f);
                yCur += 52.0f;
            }

            const float boxH = 54.0f;
            a_dl->AddRectFilled({ px + 24.0f, yCur }, { px + pw - 24.0f, yCur + boxH }, kColCard, 5.0f);
            a_dl->AddRect      ({ px + 24.0f, yCur }, { px + pw - 24.0f, yCur + boxH }, accent, 5.0f, 0, 1.8f);
            const bool caretOn = (static_cast<int>(g_animTime * 2.0) & 1) == 0;
            const std::string shown = snap.textInputValue + (caretOn ? "|" : "");
            a_dl->AddText({ px + 38.0f, yCur + 11.0f }, kColText, shown.c_str());

            const float footY = py + ph - footH;
            a_dl->AddLine({ px + 14.0f, footY }, { px + pw - 14.0f, footY }, kColBorderDim, 1.1f);
            a_dl->AddText({ px + 24.0f, footY + 13.0f }, kColMuted, "[Enter] Accept   [Esc] Cancel");
        }
    }
}
