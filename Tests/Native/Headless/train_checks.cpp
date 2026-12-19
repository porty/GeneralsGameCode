// Trains put together by hand (batch 48c), the script action "trains"
// (save_load_script.cpp) on a map with a running train: each guard of
// NativeShadow's RailroadGuideAIUpdate.cpp on its own. In a game two of them
// cover each other (a loaded train's last car looks for no new trailer, and a
// trailer that closes a ring is not taken: without either the USA01 save
// froze, without one of them it did not), and no retail map or save reaches
// the others (a track of no length, a distance past the precision of a Real, a path
// into a ring the train does not start on).
//
// The cars are made for it, used within the one action and destroyed; the
// action runs alike in the uninterrupted game and never in a loaded one, so
// the save and load check around it goes on as ever. What hangs without its
// guard ends in a FAIL by SIGALRM; a ring of cars in a stack overflow, which
// the driver reports as a crash.

#include "Utility/compat.h"
#include "Precompiled/PreRTSPortable.h"
#include "save_load.h"
#include "Common/NameKeyGenerator.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/RailroadGuideAIUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include <csignal>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace saveload
{
namespace
{

// Protected members, named through a derived class (never made).
struct Car : RailroadBehavior
{
	static auto track() { return &Car::m_track; }
	static auto trailer() { return &Car::m_trailerID; }
	static auto hitched() { return &Car::m_hasEverBeenHitched; }
	static auto locomotive() { return &Car::m_isLocomotive; }
	static auto lead() { return &Car::m_isLeadCarriage; }
	static auto anchor() { return &Car::m_anchorWaypointID; }
	static auto conductor() { return &Car::conductorPullInfo; }
	static auto state() { return &Car::m_conductorState; }
	static ConductorState accelerating() { return ACCELERATE; }
	static auto loadTrack() { return &Car::loadTrackData; }
	static auto findPos() { return &Car::FindPosByPathDistance; }
};
struct Links : Waypoint
{
	static auto links() { return &Links::m_links; }
};

const char *volatile s_step = "";

void late(int)
{
	static const char a[] = "\nsaveload: FAIL: script: trains: it never ends: ", b[] = "\n";
	(void)!::write(1, a, sizeof(a) - 1);
	(void)!::write(1, s_step, std::strlen(s_step));
	(void)!::write(1, b, 1);
	::_exit(3);
}

// SECONDS for the step, then the old handler again.
struct Within
{
	void (*m_old)(int);
	Within(const char *step, unsigned seconds) { std::fflush(stdout); s_step = step; m_old = std::signal(SIGALRM, late); ::alarm(seconds); }
	~Within() { ::alarm(0); std::signal(SIGALRM, m_old); }
};

RailroadBehavior *behavior(Object *obj)
{
	static NameKeyType key = NAMEKEY("RailroadBehavior");
	return obj ? (RailroadBehavior *)obj->findUpdateModule(key) : nullptr;
}

bool s_ok = true;

void check(bool ok, const char *what)
{
	std::printf("saveload: %sscript: trains: %s\n", ok ? "" : "FAIL: ", what);
	s_ok = s_ok && ok;
}

// Two cars on their own, the second where the first looks for a trailer, both
// in the partition's cells as after its next update.
struct Pair
{
	Object *front, *back;
	RailroadBehavior *f, *b;
	Pair(const ThingTemplate *t, Team *team, int n)
	{
		front = TheThingFactory->newObject(t, team);
		back = TheThingFactory->newObject(t, team);
		f = behavior(front);
		b = behavior(back);
		Coord3D c = { 300.0f, 300.0f + 400.0f * n, 0.0f };
		c.z = TheTerrainLogic->getGroundHeight(c.x, c.y);
		front->setOrientation(0);
		front->setPosition(&c);
		c.x -= 2.0f * front->getGeometryInfo().getMajorRadius();
		back->setOrientation(0);
		back->setPosition(&c);
		front->friend_getPartitionData()->friend_updateCellsTouched();
		back->friend_getPartitionData()->friend_updateCellsTouched();
	}
	~Pair()
	{
		f->*Car::trailer() = INVALID_ID;
		b->*Car::trailer() = INVALID_ID;
		TheGameLogic->destroyObject(front);
		TheGameLogic->destroyObject(back);
	}
};

} // namespace

bool trainChecks()
{
	s_ok = true;
	Object *engine = nullptr;
	RailroadBehavior *loco = nullptr;
	for (Object *o = TheGameLogic->getFirstObject(); o && loco == nullptr; o = o->getNextObject())
	{
		RailroadBehavior *r = behavior(o);
		if (r && r->*Car::locomotive() && r->*Car::track() && (r->*Car::track())->m_isLooping && TheGameLogic->findObjectByID(r->*Car::trailer()))
		{
			engine = o;
			loco = r;
		}
	}
	check(loco != nullptr, "the map has a running train on a ring of track");
	if (loco == nullptr)
		return false;
	const ThingTemplate *t = TheGameLogic->findObjectByID(loco->*Car::trailer())->getTemplate();
	TrainTrack *track = loco->*Car::track();

	{
		// A new car takes the one behind it: the pair stands right.
		Within in("a new car takes the car behind it", 20);
		Pair p(t, engine->getTeam(), 0);
		p.f->hitchNewCarriagebyProximity(engine->getID(), track);
		check(p.f->*Car::trailer() == p.back->getID(), "a new car takes the car behind it");
		check(p.back->getProducerID() == p.front->getID(), "... and is its maker");
	}
	{
		Within in("a loaded last car takes no other", 20);
		Pair p(t, engine->getTeam(), 1);
		p.f->*Car::hitched() = TRUE;
		p.f->hitchNewCarriagebyProximity(engine->getID(), track);
		check(p.f->*Car::trailer() == INVALID_ID && !(p.b->*Car::hitched()), "a loaded train's last car takes no new one");
	}
	{
		Within in("a ring of cars", 20);
		Pair p(t, engine->getTeam(), 2);
		p.f->*Car::trailer() = p.back->getID();
		p.b->*Car::trailer() = p.front->getID();
		p.f->hitchNewCarriagebyProximity(engine->getID(), track);
		check(p.f->*Car::trailer() == INVALID_ID, "a car whose trailer leads back to it drops the trailer");
	}
	{
		Within in("a loaded car's maker", 20);
		Pair p(t, engine->getTeam(), 3);
		p.f->*Car::hitched() = p.b->*Car::hitched() = TRUE;
		p.f->*Car::trailer() = p.back->getID();
		p.back->setProducer(engine);
		p.f->hitchNewCarriagebyProximity(engine->getID(), track);
		check(p.f->*Car::trailer() == p.back->getID() && p.back->getProducerID() == engine->getID(), "a loaded car keeps its maker");
	}
	{
		// The ring's last point led to its second one: a path into a ring the
		// train does not start on. (Seconds: without the guard it takes memory.)
		Pair p(t, engine->getTeam(), 4);
		Waypoint *first = TheTerrainLogic->getWaypointByID(loco->*Car::anchor()), *last = first;
		for (size_t i = 0; i < track->getPointList()->size() && last && last->getLink(0) != first; ++i)
			last = last->getLink(0);
		check(first && last && last != first && last->getLink(0) == first, "the train's waypoints are a ring");
		if (!s_ok)
			return false;
		(last->*Links::links())[0] = first->getLink(0);
		p.f->*Car::anchor() = first->getID();
		{
			Within in("a path into a ring the train does not start on", 3);
			(p.f->*Car::loadTrack())();
		}
		(last->*Links::links())[0] = first;
		TrainTrack *own = p.f->*Car::track();
		check(own != nullptr && !own->m_isLooping && own->getPointList()->size() > 1 && own->m_length > 0, "a path into a ring the train does not start on ends");

		// Where that car is on a track of no length, and at a distance that no
		// longer changes by a track's length.
		if (own == nullptr)
			return false;
		const Real length = own->m_length;
		own->m_isLooping = TRUE;
		Coord3D pos;
		struct { const char *what; Real dist, length; } const at[] = {
			{ "a position before the start of a track of no length", -5.0f, 0.0f },
			{ "a position past the end of a track of no length", 5.0f, 0.0f },
			{ "a position before the start, past a Real's precision", -1.0e30f, length },
			{ "a position past the end, past a Real's precision", 1.0e30f, length },
		};
		for (const auto &a : at)
		{
			Within in(a.what, 20);
			(p.f->*Car::findPos())(&pos, a.dist, a.length, FALSE);
			check(true, a.what);
		}
		// (The conductor's own distance, in the update.)
		struct { const char *what; Real dist, length; } const pull[] = {
			{ "a conductor before the start of a track of no length", -5.0f, 0.0f },
			{ "a conductor past the end of a track of no length", 5.0f, 0.0f },
			{ "a conductor before the start, past a Real's precision", -1.0e30f, length },
			{ "a conductor past the end, past a Real's precision", 1.0e30f, length },
		};
		p.f->*Car::lead() = TRUE;
		p.f->*Car::state() = Car::accelerating();
		for (const auto &a : pull)
		{
			Within in(a.what, 20);
			own->m_length = a.length;
			(p.f->*Car::conductor()).trackDistance = a.dist;
			(p.f->*Car::conductor()).speed = 0.0f;
			p.f->update();
			check(true, a.what);
		}
	}
	return s_ok;
}

} // namespace saveload
