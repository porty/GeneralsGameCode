// Scripted actions in a save and load check (batch 46c): --saveload-script
// "FRAME ACTION ARGS;FRAME ACTION ARGS;..." (save_load.h). The review of
// batch 46b found its gaps with these (a scratch driver); they are kept here
// so a scenario (an EMP pulse, a paradrop, a mob, a guard order, a
// superweapon, ...) is a setup line like any other.
//
// Each action runs once its frame is done (FRAME frames; after a save at
// FRAME), in every game that reaches it: the uninterrupted game and each
// loaded one (a formation made after the load, say). It runs as if within
// the logic update
// (GameLogic::m_isInUpdate set: a made object's model states are validated as
// in a game; outside the update they were not, and a Spectre gunship's barrels
// differed after a load for that reason alone).
//
// WHO: local (the local player), enemy (the other side with a command
// centre), neutral, pN (the N-th player). REF: #N (the N-th object the script
// made), #A-B, cc:WHO (WHO's command centre), dozer:WHO, all:WHO (all WHO
// has, as in a player's elimination), map:TEMPLATE (the map's own objects of
// it: a train's locomotive). DX DY: from the
// owner's base (its command centre, else a structure); lN / eN for DX: from
// the local player's / the other side's base.
//   make WHO TEMPLATE DX DY [COUNT]     objects for WHO
//   move|attackmove|guard REFS DX DY    relative to the object's owner's base
//   formation REFS | groupmove REFS DX DY   as a selection: the formation hotkey, a group move
//   moveto REFS REF                     next to another object
//   enter REFS REF | garrison REFS | evac REFS | exit REFS | hunt REFS | idle REFS | hack REFS
//   jointeam REFS                       catch up with the team, as a finished reinforcement does
//   attack|forceattack REFS REF | combatdrop REF REF | dock REFS REF | resume|repair REFS REF
//   guardobj REFS REF                   guard an object (it may move: the guard follows it)
//   guardnp|guardair REFS DX DY         guard without pursuit | guard against flying units only
//   guardobjnp|guardobjair REFS REF     (the guard modes; air: the jets' "guard air" button)
//   guardbad REFS DX DY | guardobjbad REFS REF   a guard command whose mode argument is 7, no
//                                       guard mode (another client's or a replay's could be)
//   guardtn REFS                        guard the tunnel network (the REFS inside a tunnel)
//   trains                              trains put together by hand (train_checks.cpp), on a map with one
//   minefill N                          every live minefield's detonator history N entries longer
//                                       (synthetic: object IDs no object has, far off the map)
//   build TEMPLATE DX DY                the local player's dozer builds
//   power REF POWER DX DY [optN] | powerobj REF POWER REF [optN] | powernow REF POWER [optN]
//   science WHO NAME | upgrade REFS NAME | cash WHO N | damage REFS N | kill REFS | sell REFS | say

#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "save_load.h"
#include "Common/BuildAssistant.h"
#include "Common/Money.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Science.h"
#include "Common/SpecialPower.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "GameClient/ControlBar.h"
#include "GameLogic/AI.h"
#include "GameLogic/Damage.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/MinefieldBehavior.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace saveload
{
namespace
{

const Object *s_tunnelGuardOrder = nullptr;	///< scriptTunnelGuardOrder
std::vector<ObjectID> s_joinedTeam;	///< scriptJoinedTeam: the units jointeam was given

// A guard order's mode by its action's suffix (batch 46f): np without
// pursuit, air flying units only (the jets' "guard air" command button), bad
// no guard mode (batch 47b), as GameLogic::onDoGuardPosition casts its argument.
GuardMode guardMode(const std::string &op)
{
	const size_t n = op.size();
	if (n > 2 && op.compare(n - 2, 2, "np") == 0)
		return GUARDMODE_GUARD_WITHOUT_PURSUIT;
	if (n > 3 && op.compare(n - 3, 3, "air") == 0)
		return GUARDMODE_GUARD_FLYING_UNITS_ONLY;
	if (n > 3 && op.compare(n - 3, 3, "bad") == 0)
		return (GuardMode)7;
	return GUARDMODE_NORMAL;
}

// GameLogic::m_isInUpdate is private: reached through an explicit
// instantiation (which may name private members).
template <typename Tag, typename Tag::type M>
struct Reach
{
	friend typename Tag::type get(Tag) { return M; }
};
struct InUpdateTag
{
	typedef Bool GameLogic::*type;
	friend type get(InUpdateTag);
};
template struct Reach<InUpdateTag, &GameLogic::m_isInUpdate>;

struct InUpdate
{
	Bool m_old;
	InUpdate() : m_old(TheGameLogic->*get(InUpdateTag())) { TheGameLogic->*get(InUpdateTag()) = TRUE; }
	~InUpdate() { TheGameLogic->*get(InUpdateTag()) = m_old; }
};

// MinefieldBehavior::m_detonators (private, with a private element type):
// reached through an explicit instantiation, as above (batch 46e: the
// detonator history's count in the native block, at and past 65535).
struct DetonatorsTag
{
	friend auto detonators(DetonatorsTag);
};
template <auto M>
struct ReachAuto
{
	friend auto detonators(DetonatorsTag) { return M; }
};
template struct ReachAuto<&MinefieldBehavior::m_detonators>;

// Adds COUNT entries to every live minefield's detonator history: IDs from
// 0x40000000 on (no object gets one in a game), each where no unit stands.
// Returns the minefields given them.
int fillDetonators(int count)
{
	int fields = 0;
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
	{
		if (o->isEffectivelyDead())
			continue;
		for (BehaviorModule **b = o->getBehaviorModules(); b && *b; ++b)
		{
			MinefieldBehavior *m = dynamic_cast<MinefieldBehavior *>(*b);
			if (m == nullptr)
				continue;
			auto &v = m->*detonators(DetonatorsTag());
			const size_t from = v.size();
			v.resize(from + count);
			for (size_t i = from; i < v.size(); ++i)
			{
				v[i].id = (ObjectID)(0x40000000u + i);
				v[i].where.x = -10000.0f - (Real)(i % 1000);
				v[i].where.y = -10000.0f - (Real)(i / 1000);
				v[i].where.z = 0.0f;
			}
			++fields;
		}
	}
	return fields;
}

std::vector<ObjectID> s_made;	///< the objects the script made, in order (#N)

Object *firstOf(Player *p, KindOfType kind)
{
	for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
		if (o->getControllingPlayer() == p && o->isKindOf(kind) && !o->isEffectivelyDead())
			return o;
	return nullptr;
}

Player *who(const std::string &s)
{
	if (s == "local")
		return ThePlayerList->getLocalPlayer();
	if (s == "neutral")
		return ThePlayerList->getNeutralPlayer();
	if (s == "enemy")
	{
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		{
			Player *p = ThePlayerList->getNthPlayer(i);
			if (p != ThePlayerList->getLocalPlayer() && firstOf(p, KINDOF_COMMANDCENTER))
				return p;
		}
		return nullptr;
	}
	if (s.size() > 1 && s[0] == 'p')
		return ThePlayerList->getNthPlayer(std::atoi(s.c_str() + 1));
	return nullptr;
}

Coord3D base(Player *p)
{
	Coord3D c = { 0, 0, 0 };
	Object *o = p ? firstOf(p, KINDOF_COMMANDCENTER) : nullptr;
	if (o == nullptr && p)
		o = firstOf(p, KINDOF_STRUCTURE);
	if (o)
		c = *o->getPosition();
	return c;
}

std::vector<Object *> refs(const std::string &s)
{
	std::vector<Object *> out;
	if (s.compare(0, 3, "cc:") == 0 || s.compare(0, 6, "dozer:") == 0)
	{
		const bool cc = s[0] == 'c';
		if (Object *o = firstOf(who(s.substr(cc ? 3 : 6)), cc ? KINDOF_COMMANDCENTER : KINDOF_DOZER))
			out.push_back(o);
		return out;
	}
	if (s.compare(0, 4, "map:") == 0)
	{
		for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
			if (!o->isDestroyed() && o->getTemplate()->getName() == s.c_str() + 4)
				out.push_back(o);
		return out;
	}
	if (s.compare(0, 4, "all:") == 0)
	{
		if (Player *p = who(s.substr(4)))
			for (Object *o = TheGameLogic->getFirstObject(); o; o = o->getNextObject())
				if (o->getControllingPlayer() == p && !o->isEffectivelyDead())
					out.push_back(o);
		return out;
	}
	if (s.empty() || s[0] != '#')
		return out;
	const std::string::size_type dash = s.find('-');
	const size_t a = std::atoi(s.c_str() + 1), b = dash == std::string::npos ? a : std::atoi(s.c_str() + dash + 1);
	for (size_t i = a; i <= b && i < s_made.size(); ++i)
		if (Object *o = TheGameLogic->findObjectByID(s_made[i]))
			out.push_back(o);
	return out;
}

Coord3D at(Player *p, const std::string &dx, const std::string &dy)
{
	Player *from = p;
	if (dx[0] == 'l')
		from = ThePlayerList->getLocalPlayer();
	else if (dx[0] == 'e')
		from = who(p == ThePlayerList->getLocalPlayer() ? "enemy" : "local");
	Coord3D c = base(from);
	c.x += (Real)std::atof(dx.c_str() + (dx[0] == 'e' || dx[0] == 'l' ? 1 : 0));
	c.y += (Real)std::atof(dy.c_str());
	c.z = TheTerrainLogic->getGroundHeight(c.x, c.y);
	return c;
}

void say(const char *what)
{
	for (size_t i = 0; i < s_made.size(); ++i)
	{
		Object *o = TheGameLogic->findObjectByID(s_made[i]);
		if (o == nullptr)
		{
			std::printf("saveload: script: %s: #%zu gone\n", what, i);
			continue;
		}
		const Object *in = o->getContainedBy();
		std::printf("saveload: script: %s: #%zu %u %s at %.0f,%.0f,%.0f%s contains %d, in %s, ai state %d, health %.0f\n", what, i,
			(unsigned)o->getID(), o->getTemplate()->getName().str(), o->getPosition()->x, o->getPosition()->y, o->getPosition()->z,
			o->isEffectivelyDead() ? " dead" : "", o->getContain() ? (Int)o->getContain()->getContainCount() : -1,
			in ? in->getTemplate()->getName().str() : "-", o->getAI() ? (Int)o->getAI()->getCurrentStateID() : -1,
			o->getBodyModule() ? o->getBodyModule()->getHealth() : -1.0f);
	}
}

bool fail(const char *why, const std::string &line)
{
	std::printf("saveload: FAIL: script: %s: %s\n", why, line.c_str());
	return false;
}

bool act(const std::string &line)
{
	std::istringstream in(line);
	std::vector<std::string> a;
	for (std::string w; in >> w;)
		a.push_back(w);
	if (a.size() < 2)
		return fail("no action", line);
	const std::string &op = a[1];
	const CommandSourceType src = CMD_FROM_PLAYER;
	if (op == "say")
	{
		say("now");
		return true;
	}
	if (op == "make")
	{
		if (a.size() < 6)
			return fail("too few arguments", line);
		Player *p = who(a[2]);
		const ThingTemplate *t = TheThingFactory->findTemplate(AsciiString(a[3].c_str()));
		if (p == nullptr || t == nullptr)
			return fail("no player or template", line);
		const int count = a.size() > 6 ? std::atoi(a[6].c_str()) : 1;
		for (int i = 0; i < count; ++i)
		{
			Coord3D c = at(p, a[4], a[5]);
			c.x += 12.0f * (i % 4);
			c.y += 12.0f * (i / 4);
			c.z = TheTerrainLogic->getGroundHeight(c.x, c.y);
			Object *o = TheThingFactory->newObject(t, p->getDefaultTeam());
			o->setOrientation(0);
			o->setPosition(&c);
			s_made.push_back(o->getID());
			std::printf("saveload: script: frame %u: #%zu is %s %u\n", TheGameLogic->getFrame(), s_made.size() - 1, a[3].c_str(), (unsigned)o->getID());
		}
		return true;
	}
	if (op == "build")
	{
		if (a.size() < 5)
			return fail("too few arguments", line);
		Player *p = ThePlayerList->getLocalPlayer();
		Object *dozer = firstOf(p, KINDOF_DOZER);
		const ThingTemplate *t = TheThingFactory->findTemplate(AsciiString(a[2].c_str()));
		if (dozer == nullptr || t == nullptr)
			return fail("no dozer or template", line);
		const Coord3D c = at(p, a[3], a[4]);
		Object *o = TheBuildAssistant->buildObjectNow(dozer, t, &c, 0, p);
		if (o == nullptr)
			return fail("not built", line);
		s_made.push_back(o->getID());
		std::printf("saveload: script: frame %u: #%zu is %s %u, being built\n", TheGameLogic->getFrame(), s_made.size() - 1, a[2].c_str(), (unsigned)o->getID());
		return true;
	}
	if (op == "trains")
		return trainChecks() ? true : fail("a train check", line);
	if (op == "minefill")
	{
		if (a.size() < 3)
			return fail("too few arguments", line);
		const int fields = fillDetonators(std::atoi(a[2].c_str()));
		std::printf("saveload: script: frame %u: %d minefield(s) given %s more detonators\n", TheGameLogic->getFrame(), fields, a[2].c_str());
		return fields > 0 ? true : fail("no minefield", line);
	}
	if (op == "science" || op == "cash")
	{
		if (a.size() < 4 || who(a[2]) == nullptr)
			return fail("too few arguments or no player", line);
		if (op == "cash")
		{
			who(a[2])->getMoney()->deposit(std::atoi(a[3].c_str()));
			return true;
		}
		const ScienceType s = TheScienceStore->getScienceFromInternalName(AsciiString(a[3].c_str()));
		if (s == SCIENCE_INVALID)
			return fail("no science", line);
		who(a[2])->grantScience(s);
		return true;
	}
	if (a.size() < 3)
		return fail("too few arguments", line);
	const std::vector<Object *> objs = refs(a[2]);
	if (objs.empty())
		return fail("no object", line);
	if (op == "formation" || op == "groupmove")
	{
		// As the player's selection does (the formation hotkey, a move order):
		// a group of the objects.
		AIGroupPtr group = TheAI->createGroup();
#if RETAIL_COMPATIBLE_AIGROUP
		AIGroup *g = group;
#else
		AIGroup *g = group.Peek();
#endif
		for (Object *o : objs)
			g->add(o);
		if (op == "formation")
			g->groupCreateFormation(src);
		else
		{
			if (a.size() < 5)
				return fail("too few arguments", line);
			const Coord3D c = at(objs[0]->getControllingPlayer(), a[3], a[4]);
			g->groupMoveToPosition(&c, FALSE, src);
		}
		std::printf("saveload: script: frame %u: %s of %zu, formation %d\n", TheGameLogic->getFrame(), op.c_str(), objs.size(),
			(int)objs[0]->getFormationID());
		return true;
	}
	for (size_t k = 0; k < objs.size(); ++k)
	{
		Object *o = objs[k];
		AIUpdateInterface *ai = o->getAI();
		Player *p = o->getControllingPlayer();
		if (op == "move" || op == "attackmove" || op == "guard" || op == "guardnp" || op == "guardair" || op == "guardbad")
		{
			if (a.size() < 5 || ai == nullptr)
				return fail("too few arguments or no AI", line);
			Coord3D c = at(p, a[3], a[4]);
			c.x += 10.0f * (k % 4);
			c.y += 10.0f * (k / 4);
			if (op == "move")
				ai->aiMoveToPosition(&c, src);
			else if (op == "attackmove")
				ai->aiAttackMoveToPosition(&c, NO_MAX_SHOTS_LIMIT, src);
			else
				ai->aiGuardPosition(&c, guardMode(op), src);
		}
		else if (op == "exit" && a.size() < 4)
		{
			if (ai && o->getContainedBy())
				ai->aiExit(const_cast<Object *>(o->getContainedBy()), src);
		}
		else if (op == "moveto" || op == "enter" || op == "attack" || op == "forceattack" || op == "combatdrop" || op == "dock" ||
			op == "exit" || op == "resume" || op == "repair" || op == "guardobj" || op == "guardobjnp" || op == "guardobjair" ||
			op == "guardobjbad")
		{
			if (a.size() < 4 || ai == nullptr)
				return fail("too few arguments or no AI", line);
			const std::vector<Object *> t = refs(a[3]);
			if (t.empty())
				return fail("no target", line);
			if (op == "moveto")
			{
				Coord3D c = *t[0]->getPosition();
				c.x += 25.0f + 8.0f * k;
				ai->aiMoveToPosition(&c, src);
			}
			else if (op == "enter")
				ai->aiEnter(t[0], src);
			else if (op == "attack")
				ai->aiAttackObject(t[0], NO_MAX_SHOTS_LIMIT, src);
			else if (op == "forceattack")
				ai->aiForceAttackObject(t[0], NO_MAX_SHOTS_LIMIT, src);
			else if (op == "dock")
				ai->aiDock(t[0], src);
			else if (op.compare(0, 8, "guardobj") == 0)
				ai->aiGuardObject(t[0], guardMode(op), src);
			else if (op == "exit")
				ai->aiExit(t[0], src);
			else if (op == "resume")
				ai->aiResumeConstruction(t[0], src);
			else if (op == "repair")
				ai->aiRepair(t[0], src);
			else
				ai->aiCombatDrop(t[0], *t[0]->getPosition(), src);
		}
		else if (op == "garrison")
		{
			// The nearest garrisonable structure.
			Object *best = nullptr;
			Real bestD = 1e30f;
			for (Object *s = TheGameLogic->getFirstObject(); s; s = s->getNextObject())
			{
				ContainModuleInterface *c = s->getContain();
				if (c == nullptr || !c->isGarrisonable() || s->isEffectivelyDead() || !s->isKindOf(KINDOF_STRUCTURE))
					continue;
				const Real dx = s->getPosition()->x - o->getPosition()->x, dy = s->getPosition()->y - o->getPosition()->y;
				if (dx * dx + dy * dy < bestD)
					bestD = dx * dx + dy * dy, best = s;
			}
			if (best == nullptr || ai == nullptr)
				return fail("nothing to garrison", line);
			ai->aiEnter(best, src);
		}
		else if (op == "evac")
		{
			if (ai)
				ai->aiEvacuate(FALSE, src);
			else if (o->getContain())
#if RTS_GENERALS
				o->getContain()->orderAllPassengersToExit(src);
#else
				o->getContain()->orderAllPassengersToExit(src, FALSE);
#endif
		}
		else if (op == "hunt" && ai)
			ai->aiHunt(src);
		else if (op == "idle" && ai)
			ai->aiIdle(src);
		else if (op == "jointeam" && ai)
		{
			s_joinedTeam.push_back(o->getID());
			ai->joinTeam(); // AIPlayer's start of a finished reinforcement
		}
		else if (op == "guardtn" && ai)
		{
			s_tunnelGuardOrder = o;
			ai->aiGuardTunnelNetwork(GUARDMODE_NORMAL, src);
			s_tunnelGuardOrder = nullptr;
		}
		else if (op == "hack" && ai)
			ai->aiHackInternet(src);
		else if (op == "damage")
		{
			if (a.size() < 4)
				return fail("too few arguments", line);
			DamageInfo d;
			d.in.m_damageType = DAMAGE_EXPLOSION;
			d.in.m_deathType = DEATH_NORMAL;
			d.in.m_sourceID = INVALID_ID;
			d.in.m_amount = (Real)std::atof(a[3].c_str());
			o->attemptDamage(&d);
		}
		else if (op == "kill")	// (whatever its armor: a locomotive's lets nothing through)
			o->kill();
		else if (op == "sell")
			TheBuildAssistant->sellObject(o);
		else if (op == "upgrade")
		{
			if (a.size() < 4)
				return fail("too few arguments", line);
			const UpgradeTemplate *u = TheUpgradeCenter->findUpgrade(AsciiString(a[3].c_str()));
			if (u == nullptr)
				return fail("no upgrade", line);
			if (u->getUpgradeType() == UPGRADE_TYPE_PLAYER)
				p->addUpgrade(u, UPGRADE_STATUS_COMPLETE);
			else
				o->giveUpgrade(u);
		}
		else if (op == "power" || op == "powerobj" || op == "powernow")
		{
			if (a.size() < 4)
				return fail("too few arguments", line);
			const SpecialPowerTemplate *t = TheSpecialPowerStore->findSpecialPowerTemplate(AsciiString(a[3].c_str()));
			SpecialPowerModuleInterface *m = t ? o->getSpecialPowerModule(t) : nullptr;
			if (m == nullptr)
				return fail("no special power module", line);
			if (t->getRequiredScience() != SCIENCE_INVALID)
				p->grantScience(t->getRequiredScience());
			m->setReadyFrame(TheGameLogic->getFrame());
			UnsignedInt options = COMMAND_FIRED_BY_SCRIPT;
			if (a.back() == "opt1")
				options |= OPTION_ONE;
			else if (a.back() == "opt2")
				options |= OPTION_TWO;
			else if (a.back() == "opt3")
				options |= OPTION_THREE;
			if (op == "power")
			{
				if (a.size() < 6)
					return fail("too few arguments", line);
				const Coord3D c = at(p, a[4], a[5]);
				o->doSpecialPowerAtLocation(t, &c, INVALID_ANGLE, options);
			}
			else if (op == "powerobj")
			{
				if (a.size() < 5 || refs(a[4]).empty())
					return fail("no target", line);
				o->doSpecialPowerAtObject(t, refs(a[4])[0], options);
			}
			else
				o->doSpecialPower(t, options);
			std::printf("saveload: script: frame %u: %s fired by %s %u\n", TheGameLogic->getFrame(), a[3].c_str(), o->getTemplate()->getName().str(),
				(unsigned)o->getID());
		}
		else
			return fail("unknown action, or no AI", line);
	}
	return true;
}

} // namespace

bool parseScript(const std::string &script, std::vector<ScriptAction> &out)
{
	std::istringstream in(script);
	for (std::string line; std::getline(in, line, ';');)
	{
		if (line.find_first_not_of(" \t") == std::string::npos)
			continue;
		const unsigned frame = unsigned(std::strtoul(line.c_str(), nullptr, 10));
		if (frame == 0)
		{
			std::printf("saveload: FAIL: script: no frame: %s\n", line.c_str());
			return false;
		}
		out.push_back(ScriptAction{ frame, line });
	}
	// By frame; actions of one frame keep their order (the objects they make
	// are numbered in it).
	std::stable_sort(out.begin(), out.end(), [](const ScriptAction &a, const ScriptAction &b) { return a.frame < b.frame; });
	return true;
}

bool runScriptAction(const ScriptAction &action)
{
	InUpdate inUpdate;
	return act(action.text);
}

void sayScriptObjects(const char *when)
{
	say(when);
}

const Object *scriptTunnelGuardOrder()
{
	return s_tunnelGuardOrder;
}

bool scriptJoinedTeam(const Object *obj)
{
	return obj != nullptr && std::find(s_joinedTeam.begin(), s_joinedTeam.end(), obj->getID()) != s_joinedTeam.end();
}

size_t scriptMadeCount()
{
	return s_made.size();
}

void scriptForgetMadeAfter(size_t count)
{
	if (count < s_made.size())
		s_made.resize(count);
}

} // namespace saveload
