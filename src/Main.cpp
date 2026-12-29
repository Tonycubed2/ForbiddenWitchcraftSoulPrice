// Forbidden Witchcraft - Soul Price (tonycubed2)
// Add-on for "Marvellite - Forbidden Witchcraft" (Nexus 204590). Nothing of that mod is edited or included.
//
// 1. SOULS. The Whispering Grimoire (carried) stores a soul for every monster or person the player kills, by any means.
//    Every dark spell costs souls; without enough of them the cast is refused before it starts.
//    How a cast is caught (read from SkyrimSE 1.6.1170 and from the mod's DLL 1.0.4; checked against 1.0.5: same form ids, same killing blows):
//     - from the hands: ActorMagicCaster::CheckCast (vfunc 0A) refuses; the game sends one TESSpellCastEvent per finished
//       cast (from ActorMagicCaster::SpellCast), the same event the mod starts its spell from: that is where souls are paid.
//     - held spells (Wave, Custody): the mod treats them as held while one of the four casters has the spell in state 4-7;
//       the same test is made here every frame. When the souls run out the cast is interrupted.
//     - from a hotbar (no hands): MagicCaster::CastSpellImmediate (vfunc 01).
// 2. NO INSTANT KILLS. All damage of the mod is one spell (MVL_FW_ConsumeSpel) cast with CastSpellImmediate and a magnitude
//    override. Its executions are 8 casts, 0.09 s apart, each of 1.1 x current health + 8 or more (the last: 20 x health +
//    1000). Such a run may take only a share of the victim's full health; below that share it kills as before.
//    The mod already lets go of victims that survive (its "cannot die and is released" path) and forgets them on the next cast.
#include "PCH.h"

#include <SimpleIni.h>
#include <Windows.h>

#include "SKSEMenuFramework.h"

#undef GetObject

SKSEPluginInfo(
	.Version = REL::Version{ 2, 0, 0, 0 },
	.Name = "ForbiddenWitchcraftSoulPrice"sv,
	.Author = "tonycubed2"sv,
	.StructCompatibility = SKSE::StructCompatibility::Independent,
	.RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary)

namespace
{
	using Clock = std::chrono::steady_clock;

	constexpr auto kPlugin = "Marvellite - Forbidden Witchcraft.esp"sv;
	constexpr auto kIni = "Data\\SKSE\\Plugins\\ForbiddenWitchcraftSoulPrice.ini";

	// ---------------------------------------------------------------- spells
	struct Cost
	{
		RE::FormID       local;
		const char*      key;
		const char*      label;
		int              def;
		bool             held;
		std::atomic<int> souls{ 0 };
		RE::SpellItem*   spell{ nullptr };
		std::string      text;  // the spell's own description
	};

	std::array<Cost, 13> g_costs{ {
		{ 0x80A, "Wave", "Wave of Subjugation (to start)", 2, true },
		{ 0x81D, "Custody", "Custody of Souls (to start)", 1, true },
		{ 0x881, "Spear", "Spear of the Damned", 1, false },
		{ 0x883, "Hands", "Hands of the Grave", 2, false },
		{ 0x885, "Swarm", "Ravenous Swarm", 3, false },
		{ 0x887, "Reap", "Soul Reap", 2, false },
		{ 0x88D, "Bond", "Cursed Bond", 2, false },
		{ 0x8D3, "Step", "Spectral Step", 1, false },
		{ 0x889, "Marionette", "Marionette", 4, false },
		{ 0x88B, "Legion", "Restless Legion", 5, false },
		{ 0x8D5, "Pact", "Death Pact", 8, false },
		{ 0x8D7, "Procession", "Procession of the Dead", 8, false },
		{ 0x8DB, "Night", "Long Night of Solace", 15, false },
	} };

	RE::SpellItem*                 g_consume = nullptr;
	std::vector<RE::TESObjectBOOK*> g_books;
	std::atomic<bool>              g_ready{ false };

	// ---------------------------------------------------------------- settings
	std::atomic<bool>  s_soulsOn{ true };
	std::atomic<bool>  s_needBook{ true };
	std::atomic<bool>  s_summons{ true };
	std::atomic<bool>  s_notices{ true };
	std::atomic<int>   s_normal{ 1 };
	std::atomic<int>   s_boss{ 5 };
	std::atomic<int>   s_max{ 100 };
	std::atomic<float> s_holdSeconds{ 5.0f };
	std::atomic<bool>  s_capOn{ true };
	std::atomic<int>   s_cap{ 50 };       // % of full health
	std::atomic<int>   s_capBoss{ 25 };
	std::atomic<int>   s_bossDamage{ 60 };  // % of all the mod's damage

	void LoadSettings()
	{
		CSimpleIniA ini;
		ini.SetUnicode();
		if (ini.LoadFile(kIni) < 0) {
			logger::info("ini not found: defaults");
		}
		auto num = [&](const char* s, const char* k, int d, int lo, int hi) {
			return std::clamp(static_cast<int>(ini.GetLongValue(s, k, d)), lo, hi);
		};
		s_soulsOn = ini.GetBoolValue("Souls", "bSpellsCostSouls", true);
		s_needBook = ini.GetBoolValue("Souls", "bGrimoireMustBeCarried", true);
		s_summons = ini.GetBoolValue("Souls", "bSummonKillsCount", true);
		s_notices = ini.GetBoolValue("Souls", "bNotices", true);
		s_normal = num("Souls", "iSoulsPerKill", 1, 0, 20);
		s_boss = num("Souls", "iSoulsPerBoss", 5, 0, 50);
		s_max = num("Souls", "iGrimoireHolds", 100, 10, 1000);
		s_holdSeconds = std::clamp(static_cast<float>(ini.GetDoubleValue("Souls", "fHeldSpellSecondsPerSoul", 5.0)), 1.0f, 60.0f);
		s_capOn = ini.GetBoolValue("Damage", "bNoInstantKills", true);
		s_cap = num("Damage", "iKillingBlowPercent", 50, 5, 100);
		s_capBoss = num("Damage", "iKillingBlowPercentBoss", 25, 5, 100);
		s_bossDamage = num("Damage", "iDamageToBossesPercent", 60, 10, 100);
		for (auto& c : g_costs) {
			c.souls = num("Cost", c.key, c.def, 0, 100);
		}
	}

	bool SaveSettings()
	{
		CSimpleIniA ini;
		ini.SetUnicode();
		ini.LoadFile(kIni);  // keeps the comments
		auto put = [&](const char* s, const char* k, int v) { ini.SetLongValue(s, k, v); };
		put("Souls", "bSpellsCostSouls", s_soulsOn);
		put("Souls", "bGrimoireMustBeCarried", s_needBook);
		put("Souls", "bSummonKillsCount", s_summons);
		put("Souls", "bNotices", s_notices);
		put("Souls", "iSoulsPerKill", s_normal);
		put("Souls", "iSoulsPerBoss", s_boss);
		put("Souls", "iGrimoireHolds", s_max);
		ini.SetDoubleValue("Souls", "fHeldSpellSecondsPerSoul", s_holdSeconds);
		put("Damage", "bNoInstantKills", s_capOn);
		put("Damage", "iKillingBlowPercent", s_cap);
		put("Damage", "iKillingBlowPercentBoss", s_capBoss);
		put("Damage", "iDamageToBossesPercent", s_bossDamage);
		for (auto& c : g_costs) {
			put("Cost", c.key, c.souls);
		}
		const bool ok = ini.SaveFile(kIni) >= 0;
		if (!ok) {
			logger::error("could not write {}", kIni);
		}
		return ok;
	}

	// ---------------------------------------------------------------- the souls in the grimoire
	std::atomic<int> g_souls{ 0 };

	void Notice(const std::string& a_text)
	{
		if (s_notices) {
			RE::SendHUDMessage::ShowHUDMessage(a_text.c_str(), nullptr, false);
		}
	}

	// the count is shown in the title of the book and the price in the description of every spell (main thread only)
	void RefreshTexts()
	{
		const auto title = s_soulsOn ? std::format("The Whispering Grimoire ({} soul{})", g_souls.load(), g_souls == 1 ? "" : "s") :
		                               "The Whispering Grimoire"s;
		for (auto* b : g_books) {
			b->SetFullName(title.c_str());
		}
		for (auto& c : g_costs) {
			if (!c.spell || c.spell->effects.empty() || !c.spell->effects[0]->baseEffect) {
				continue;
			}
			std::string t = c.text;
			if (s_soulsOn && c.souls > 0) {
				t += std::format(" Costs {} soul{}{}", c.souls.load(), c.souls == 1 ? "" : "s",
					c.held ? std::format(", and 1 more every {:.0f} seconds.", s_holdSeconds.load()) : "."s);
			}
			c.spell->effects[0]->baseEffect->magicItemDescription = t.c_str();
		}
	}

	void QueueRefresh()
	{
		SKSE::GetTaskInterface()->AddTask([] {
			if (g_ready) {
				RefreshTexts();
			}
		});
	}

	void SetSouls(int a_value)
	{
		const int v = std::clamp(a_value, 0, s_max.load());
		if (g_souls.exchange(v) != v) {
			QueueRefresh();
		}
	}

	bool CarriesGrimoire()
	{
		if (!s_needBook) {
			return true;
		}
		auto* p = RE::PlayerCharacter::GetSingleton();
		if (!p) {
			return false;
		}
		const auto counts = p->GetInventoryCounts([](RE::TESBoundObject& o) {
			return o.Is(RE::FormType::Book) && std::ranges::find(g_books, static_cast<RE::TESForm*>(&o)) != g_books.end();
		});
		return std::ranges::any_of(counts, [](const auto& e) { return e.second > 0; });
	}

	Cost* Find(const RE::MagicItem* a_spell)
	{
		if (!a_spell || !g_ready || !s_soulsOn) {
			return nullptr;
		}
		for (auto& c : g_costs) {
			if (c.spell == a_spell) {
				return c.souls > 0 ? &c : nullptr;
			}
		}
		return nullptr;
	}

	// main thread: when a spell was refused, say why (not more than once every 2 seconds)
	void Refused(const Cost& a_cost, bool a_noBook)
	{
		static Clock::time_point last{};
		const auto               now = Clock::now();
		if (now - last < 2s) {
			return;
		}
		last = now;
		const auto msg = a_noBook ? "You need The Whispering Grimoire with you to cast this." :
		                            std::format("{} needs {} soul{}. The grimoire holds {}.", a_cost.spell->GetName(), a_cost.souls.load(),
										a_cost.souls == 1 ? "" : "s", g_souls.load());
		logger::info("refused: {}", msg);
		RE::SendHUDMessage::ShowHUDMessage(msg.c_str(), nullptr, false);  // always shown: it is the reason nothing happened
	}

	bool CanPay(const Cost& a_cost)
	{
		if (!CarriesGrimoire()) {
			Refused(a_cost, true);
			return false;
		}
		if (g_souls < a_cost.souls) {
			Refused(a_cost, false);
			return false;
		}
		return true;
	}

	void Pay(const Cost& a_cost, int a_souls, const char* a_how)
	{
		SetSouls(g_souls - a_souls);
		logger::info("{} ({}): {} soul(s) paid, {} left", a_cost.spell->GetName(), a_how, a_souls, g_souls.load());
	}

	// single casts: a cast seen by two of our watchers is paid once
	Clock::time_point g_paidAt[13]{};

	void PayOnce(Cost& a_cost, const char* a_how)
	{
		auto&      at = g_paidAt[&a_cost - g_costs.data()];
		const auto now = Clock::now();
		if (now - at < 300ms) {
			return;
		}
		at = now;
		Pay(a_cost, a_cost.souls, a_how);
	}

	// held spells: one price to start, then one soul every few seconds
	struct Hold
	{
		bool              active = false;
		Clock::time_point seen{};
		Clock::time_point due{};
	};
	Hold g_hold[2];  // Wave, Custody (the first two of g_costs)

	std::chrono::milliseconds HoldStep() { return std::chrono::milliseconds(static_cast<int>(s_holdSeconds * 1000.0f)); }

	// true: the spell may go on
	bool Holding(Cost& a_cost, const char* a_how)
	{
		auto&      h = g_hold[&a_cost - g_costs.data()];
		const auto now = Clock::now();
		if (!h.active) {
			if (!CanPay(a_cost)) {
				return false;
			}
			Pay(a_cost, a_cost.souls, a_how);
			h = { true, now, now + HoldStep() };
			return true;
		}
		h.seen = now;
		if (now >= h.due) {
			if (g_souls < 1) {
				h.active = false;
				Refused(a_cost, false);
				return false;
			}
			Pay(a_cost, 1, "held on");
			h.due = now + HoldStep();
		}
		return true;
	}

	void PollHeld(RE::PlayerCharacter* a_player)
	{
		const auto now = Clock::now();
		for (std::size_t i = 0; i < 2; ++i) {
			auto* c = g_costs[i].spell ? Find(g_costs[i].spell) : nullptr;
			if (c) {
				for (const auto src : { RE::MagicSystem::CastingSource::kLeftHand, RE::MagicSystem::CastingSource::kRightHand,
						 RE::MagicSystem::CastingSource::kOther, RE::MagicSystem::CastingSource::kInstant }) {
					auto* mc = a_player->GetMagicCaster(src);
					if (!mc || mc->currentSpell != c->spell) {
						continue;
					}
					const auto st = static_cast<std::uint32_t>(mc->state.get());
					if (st >= 4 && st <= 7) {
						if (!Holding(*c, "hands")) {
							mc->InterruptCast(false);
						}
						break;
					}
				}
			}
			if (g_hold[i].active && now - g_hold[i].seen > 1200ms) {
				g_hold[i].active = false;
			}
		}
	}

	// ---------------------------------------------------------------- who is a boss
	bool IsBoss(RE::Actor* a_actor)
	{
		if (a_actor->HasKeywordString("ActorTypeDragon") || a_actor->HasKeywordString("ActorTypeGiant")) {
			return true;
		}
		if (auto* x = a_actor->extraList.GetByType<RE::ExtraLocationRefType>(); x && x->locRefType) {
			const auto* id = x->locRefType->GetFormEditorID();
			if (id && _stricmp(id, "Boss") == 0) {
				return true;
			}
		}
		auto* p = RE::PlayerCharacter::GetSingleton();
		return p && static_cast<float>(a_actor->GetLevel()) > static_cast<float>(p->GetLevel()) * 1.25f;
	}

	// ---------------------------------------------------------------- the killing blows
	struct Execution
	{
		Clock::time_point last{};
		Clock::time_point hit{};
		float             floor = 0.0f;  // health this run of blows may not go below; 0 or less: it kills
	};
	std::unordered_map<RE::FormID, Execution> g_exec;  // main thread

	// returns the damage to deal instead; 0 = none
	float Limit(RE::Actor* a_target, float a_damage)
	{
		auto*       av = a_target->AsActorValueOwner();
		const float cur = std::max(av->GetActorValue(RE::ActorValue::kHealth), 0.0f);
		const float full = std::max(a_target->GetActorValueMax(RE::ActorValue::kHealth), 1.0f);
		const bool  boss = IsBoss(a_target);
		const float scaled = boss ? a_damage * s_bossDamage / 100.0f : a_damage;
		// the executions deal at least 1.1 x current health + 8
		if (!s_capOn || a_damage < std::max(cur, 1.0f) * 1.05f + 7.0f) {
			return scaled;
		}
		const auto now = Clock::now();
		if (g_exec.size() > 200) {
			std::erase_if(g_exec, [&](const auto& e) { return now - e.second.last > 10s; });
		}
		auto&       e = g_exec[a_target->GetFormID()];
		const float share = static_cast<float>(boss ? s_capBoss : s_cap) / 100.0f;
		if (now - e.last > 2s) {
			e.floor = cur - full * share;
			e.hit = {};
			logger::info("killing blow on {} ({}level {}): health {:.0f} of {:.0f}, {}", a_target->GetName(), boss ? "boss, " : "",
				a_target->GetLevel(), cur, full, e.floor > 0.0f ? std::format("limited to {:.0f}", full * share) : "it dies"s);
		}
		e.last = now;
		if (e.floor <= 0.0f) {
			return a_damage;  // weak enough: the blow kills as the mod meant
		}
		if (now - e.hit < 150ms) {
			return 0.0f;  // the last blow may not have reached its health yet
		}
		const float left = cur - e.floor;
		if (left < 1.0f) {
			return 0.0f;
		}
		e.hit = now;
		return left;
	}

	// ---------------------------------------------------------------- hooks
	struct CastSpellImmediate
	{
		static void thunk(RE::MagicCaster* a_this, RE::MagicItem* a_spell, bool a_noArt, RE::TESObjectREFR* a_target, float a_eff, bool a_hostileOnly,
			float a_magnitude, RE::Actor* a_blame)
		{
			if (g_ready && a_spell) {
				if (a_spell == g_consume) {
					auto* actor = a_target ? a_target->As<RE::Actor>() : nullptr;
					if (actor && !actor->IsPlayerRef() && a_magnitude > 0.0f) {
						a_magnitude = Limit(actor, a_magnitude);
						if (a_magnitude <= 0.0f) {
							return;
						}
					}
				} else if (auto* c = Find(a_spell)) {
					// a dark spell cast without hands (spell hotbars)
					auto* who = a_this->GetCasterAsActor();
					if (who && who->IsPlayerRef()) {
						if (c->held) {
							if (!Holding(*c, "hotbar")) {
								return;
							}
						} else {
							if (!CanPay(*c)) {
								return;
							}
							PayOnce(*c, "hotbar");
						}
					}
				}
			}
			func(a_this, a_spell, a_noArt, a_target, a_eff, a_hostileOnly, a_magnitude, a_blame);
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};

	struct CheckCast
	{
		static bool thunk(RE::MagicCaster* a_this, RE::MagicItem* a_spell, bool a_dual, float* a_strength, RE::MagicSystem::CannotCastReason* a_reason,
			bool a_useBase)
		{
			if (!func(a_this, a_spell, a_dual, a_strength, a_reason, a_useBase)) {
				return false;
			}
			auto* c = Find(a_spell);
			if (!c) {
				return true;
			}
			auto* who = a_this->GetCasterAsActor();
			if (!who || !who->IsPlayerRef()) {
				return true;
			}
			if (c->held && g_hold[c - g_costs.data()].active) {
				return true;  // already paid for; the time held is charged elsewhere
			}
			if (CanPay(*c)) {
				return true;
			}
			if (a_reason) {
				*a_reason = RE::MagicSystem::CannotCastReason::kOK;  // no message of the game's own: ours says why
			}
			return false;
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};

	struct PlayerUpdate
	{
		static void thunk(RE::PlayerCharacter* a_this, float a_delta)
		{
			func(a_this, a_delta);
			if (g_ready && s_soulsOn) {
				PollHeld(a_this);
			}
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};

	// ---------------------------------------------------------------- events
	class CastSink : public RE::BSTEventSink<RE::TESSpellCastEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* a_event, RE::BSTEventSource<RE::TESSpellCastEvent>*) override
		{
			if (a_event && a_event->object && a_event->object->IsPlayerRef()) {
				if (auto* c = Find(RE::TESForm::LookupByID<RE::SpellItem>(a_event->spell)); c && !c->held) {
					PayOnce(*c, "hands");
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	} g_castSink;

	class DeathSink : public RE::BSTEventSink<RE::TESDeathEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
		{
			if (!g_ready || !s_soulsOn || !a_event || !a_event->actorDying || !a_event->actorKiller) {
				return RE::BSEventNotifyControl::kContinue;
			}
			auto* victim = a_event->actorDying->As<RE::Actor>();
			auto* killer = a_event->actorKiller->As<RE::Actor>();
			if (!victim || !killer || victim->IsPlayerRef()) {
				return RE::BSEventNotifyControl::kContinue;
			}
			bool mine = killer->IsPlayerRef();
			if (!mine && s_summons && killer->IsCommandedActor()) {
				const auto master = killer->GetCommandingActor();
				mine = master && master->IsPlayerRef();
			}
			if (!mine || victim->IsSummoned() || victim->IsCommandedActor()) {
				return RE::BSEventNotifyControl::kContinue;  // a summoned or raised body has no soul of its own
			}
			// the game reports a death twice (dying, dead)
			const auto now = Clock::now();
			{
				std::scoped_lock lk(lock_);
				std::erase_if(seen_, [&](const auto& e) { return now - e.second > 30s; });
				if (!seen_.try_emplace(victim->GetFormID(), now).second) {
					return RE::BSEventNotifyControl::kContinue;
				}
			}
			const RE::ActorHandle handle = victim->GetHandle();
			SKSE::GetTaskInterface()->AddTask([handle] {
				if (const auto a = handle.get()) {
					Harvest(a.get());
				}
			});
			return RE::BSEventNotifyControl::kContinue;
		}

	private:
		static void Harvest(RE::Actor* a_victim)
		{
			auto* base = a_victim->GetActorBase();
			if (!base || !CarriesGrimoire()) {
				return;
			}
			const bool peaceful = a_victim->AsActorValueOwner()->GetBaseActorValue(RE::ActorValue::kAggression) < 1.0f;
			if (peaceful && a_victim->HasKeywordString("ActorTypeAnimal")) {
				return;  // rabbits, deer, chickens
			}
			const bool boss = IsBoss(a_victim);
			const int  gain = boss ? s_boss : s_normal;
			if (gain <= 0) {
				return;
			}
			const int before = g_souls;
			SetSouls(before + gain);
			logger::info("soul of {} ({}level {}): +{}, now {}", a_victim->GetName(), boss ? "boss, " : "", a_victim->GetLevel(), g_souls - before,
				g_souls.load());
			if (g_souls == before) {
				Notice(std::format("The grimoire is full ({} souls).", before));
			} else {
				Notice(std::format("The grimoire takes {} soul{}. It holds {}.", g_souls - before, g_souls - before == 1 ? "" : "s", g_souls.load()));
			}
		}

		std::mutex                                        lock_;
		std::unordered_map<RE::FormID, Clock::time_point> seen_;
	} g_deathSink;

	// ---------------------------------------------------------------- the page in the F1 menu
	namespace Page
	{
		using namespace ImGuiMCP;

		std::string g_status;

		bool Check(const char* a_label, std::atomic<bool>& a_value)
		{
			bool v = a_value;
			if (Checkbox(a_label, &v)) {
				a_value = v;
				return true;
			}
			return false;
		}

		bool Slide(const char* a_label, std::atomic<int>& a_value, int a_min, int a_max, const char* a_format = "%d")
		{
			int v = a_value;
			SetNextItemWidth(GetFontSize() * 14);
			if (SliderInt(a_label, &v, a_min, a_max, a_format)) {
				a_value = std::clamp(v, a_min, a_max);
			}
			return IsItemDeactivatedAfterEdit();
		}

		void __stdcall Render()
		{
			if (!g_ready) {
				TextWrapped("Marvellite - Forbidden Witchcraft.esp was not found, so this add-on does nothing.");
				return;
			}
			bool save = false;

			SeparatorText("The grimoire");
			Text("Souls stored: %d of %d", g_souls.load(), s_max.load());
			if (Button("Give me 10 souls")) {
				SetSouls(g_souls + 10);
			}
			SameLine();
			if (Button("Empty the grimoire")) {
				SetSouls(0);
			}
			save |= Check("Spells cost souls", s_soulsOn);
			save |= Check("The grimoire must be in my inventory", s_needBook);
			save |= Check("Kills by my summons and raised dead count", s_summons);
			save |= Check("Tell me when a soul is stored", s_notices);
			save |= Slide("Souls for a normal kill", s_normal, 0, 20);
			save |= Slide("Souls for a boss, dragon or giant", s_boss, 0, 50);
			save |= Slide("The grimoire holds at most", s_max, 10, 1000);

			SeparatorText("What each spell costs (0 = free)");
			for (auto& c : g_costs) {
				save |= Slide(c.label, c.souls, 0, 100);
			}
			float hold = s_holdSeconds;
			SetNextItemWidth(GetFontSize() * 14);
			if (SliderFloat("Held spells: seconds for 1 more soul", &hold, 1.0f, 60.0f, "%.0f")) {
				s_holdSeconds = std::clamp(hold, 1.0f, 60.0f);
			}
			save |= IsItemDeactivatedAfterEdit();

			SeparatorText("No instant kills");
			save |= Check("Limit the killing blows", s_capOn);
			TextDisabled("Wave, Marionette, Soul Reap, Death Pact and Hands of the Grave. An enemy at or below this health still dies.");
			save |= Slide("Most health one takes from a normal enemy", s_cap, 5, 100, "%d%%");
			save |= Slide("Most health one takes from a boss", s_capBoss, 5, 100, "%d%%");
			save |= Slide("All dark damage to bosses", s_bossDamage, 10, 100, "%d%%");
			TextDisabled("Boss: a dragon, a giant, the boss of a dungeon, or anyone more than 25%% above your level.");

			if (save) {
				SetSouls(g_souls);  // a smaller book spills what no longer fits
				g_status = SaveSettings() ? "Saved." : "Could not write ForbiddenWitchcraftSoulPrice.ini";
				QueueRefresh();
			}
			if (!g_status.empty()) {
				Text("%s", g_status.c_str());
			}
		}
	}

	// ---------------------------------------------------------------- the co-save
	constexpr std::uint32_t kRecord = 'SOUL';

	void OnSave(SKSE::SerializationInterface* a_intfc)
	{
		if (a_intfc->OpenRecord(kRecord, 1)) {
			a_intfc->WriteRecordData(static_cast<std::int32_t>(g_souls.load()));
		}
	}

	void ResetRun()
	{
		g_hold[0] = {};
		g_hold[1] = {};
		g_exec.clear();
	}

	void OnLoad(SKSE::SerializationInterface* a_intfc)
	{
		std::uint32_t type, version, length;
		while (a_intfc->GetNextRecordInfo(type, version, length)) {
			std::int32_t v = 0;
			if (type == kRecord && version == 1 && a_intfc->ReadRecordData(v) == sizeof(v)) {
				g_souls = std::clamp(static_cast<int>(v), 0, s_max.load());
			}
		}
		logger::info("loaded: {} souls in the grimoire", g_souls.load());
		QueueRefresh();
	}

	void OnRevert(SKSE::SerializationInterface*)
	{
		g_souls = 0;
		ResetRun();
		QueueRefresh();
	}

	// ----------------------------------------------------------------
	void OnDataLoaded()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_consume = dh->LookupForm<RE::SpellItem>(0x80D, kPlugin);
		if (!g_consume) {
			logger::warn("{} not loaded or a different version: nothing to do", kPlugin);
		} else {
			int found = 0;
			for (auto& c : g_costs) {
				c.spell = dh->LookupForm<RE::SpellItem>(c.local, kPlugin);
				if (!c.spell) {
					logger::error("spell {:03X} ({}) not found", c.local, c.key);
					continue;
				}
				++found;
				if (!c.spell->effects.empty() && c.spell->effects[0]->baseEffect) {
					c.text = c.spell->effects[0]->baseEffect->magicItemDescription.c_str();
				}
			}
			for (RE::FormID id = 0x8F0; id <= 0x8FC; ++id) {
				if (auto* b = dh->LookupForm<RE::TESObjectBOOK>(id, kPlugin)) {
					g_books.push_back(b);
				}
			}
			logger::info("{} of 13 spells, {} of 13 forms of the grimoire", found, g_books.size());

			REL::Relocation<std::uintptr_t> caster{ RE::VTABLE_ActorMagicCaster[0] };
			CastSpellImmediate::func = caster.write_vfunc(0x01, CastSpellImmediate::thunk);
			CheckCast::func = caster.write_vfunc(0x0A, CheckCast::thunk);
			REL::Relocation<std::uintptr_t> player{ RE::VTABLE_PlayerCharacter[0] };
			PlayerUpdate::func = player.write_vfunc(0xAD, PlayerUpdate::thunk);

			auto* events = RE::ScriptEventSourceHolder::GetSingleton();
			events->AddEventSink<RE::TESSpellCastEvent>(&g_castSink);
			events->AddEventSink<RE::TESDeathEvent>(&g_deathSink);
			g_ready = true;
			RefreshTexts();
			logger::info("ready");
		}
		if (SKSEMenuFramework::IsInstalled()) {
			SKSEMenuFramework::SetSection("Forbidden Witchcraft - Soul Price");
			SKSEMenuFramework::AddSectionItem("Settings", Page::Render);
		} else {
			logger::info("SKSE Menu Framework not installed: settings only in the ini");
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	logger::info("Forbidden Witchcraft - Soul Price 2 loading; game runtime {}", REL::Module::get().version().string());
	LoadSettings();
	auto* ser = SKSE::GetSerializationInterface();
	ser->SetUniqueID('FWSP');
	ser->SetSaveCallback(OnSave);
	ser->SetLoadCallback(OnLoad);
	ser->SetRevertCallback(OnRevert);
	SKSE::GetMessagingInterface()->RegisterListener([](SKSE::MessagingInterface::Message* a_msg) {
		if (a_msg->type == SKSE::MessagingInterface::kDataLoaded) {
			OnDataLoaded();
		}
	});
	return true;
}
