#pragma once
/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <unordered_set>
#include "BattleState.h"
#include "Position.h"
#include <utility>
#include <vector>

namespace OpenXcom
{

class BattlescapeGame;
class BattleUnit;
class BattleItem;
class Tile;
class Projectile;

/**
 * A projectile state.
 */
class ProjectileFlyBState : public BattleState
{
  private:
	BattleUnit *_unit;
	BattleItem *_ammo, *_ammoOp, *_weaponAct, *_weaponOp;
	Position _origin, _targetVoxel, _originVoxel;
	int _range;
	bool _initialized, _targetFloor;
	bool _groupHits = false;
	// Single projectile group
	struct GroupRound
	{
		Projectile* projectile = nullptr;
		int impact = 0;
		BattleAction action;
		BattleItem* ammo = nullptr;
		bool landed = false;
	};
	std::vector<GroupRound> _group{};

	/// Checks if any weapon in the current action still has shots and ammo left.
	bool hasMoreShots() const;
	/// Tries to create projectile(s) for the current shot.
	bool createNewProjectile();
	/// Pops the next waypoint for spray targeting and clamps it to weapon range.
	Position prepareSprayTarget(BattleItem* gun);
	/// Creates a projectile (and shotgun pellets, if any) for a single gun.
	bool spawnGunShot(BattleAction& gunAction, BattleItem* gunAmmo, const Position& aimVoxel, double accuracyDivider, bool useCustomOrigin, std::vector<GroupRound>& out);
	/// Creates additional shotgun pellets around the lead trajectory.
	void traceGunPellets(BattleAction& gunAction, BattleItem* gunAmmo, const Position& aimVoxel, std::vector<GroupRound>& out);
	/// Syncs active flying projectiles with the map.
	void syncMapProjectiles();
	/// Advances all active projectiles in the group by one tick.
	bool flyGroup();
	/// Handles impact of an early projectile while others are still flying.
	void landGroupRound(GroupRound& round);
	/// Finalizes the volley once all projectiles have landed or left the map.
	void endGroup(GroupRound* carrier);
	/// Queues the next waypoint segment for guided missiles (BA_LAUNCH).
	bool advanceMissileWaypoint(GroupRound* carrier);
	/// Deletes remaining projectiles and clears the group.
	void cleanupGroup();

  public:
	/// Creates a new ProjectileFly class
	ProjectileFlyBState(BattlescapeGame *parent, BattleAction action);
	ProjectileFlyBState(BattlescapeGame *parent, BattleAction action, Position origin, int range);
	/// Cleans up the ProjectileFly.
	~ProjectileFlyBState();
	/// Initializes the state.
	void init() override;
	/// Deinitializes the state.
	void deinit() override;
	/// Handles a cancel request.
	void cancel() override;
	/// Runs state functionality every cycle.
	void think() override;
	/// Validates the throwing range.
	static bool validThrowRange(BattleAction *action, Position origin, Tile *target, int depth);
	/// Calculates the maximum throwing range.
	static int getMaxThrowDistance(int weight, int strength, int level);
	/// Set the origin voxel, used for the blaster launcher.
	void setOriginVoxel(const Position& pos);
	/// Set the boolean flag to angle a blaster bomb towards the floor.
	void targetFloor();
	static void projectileHitUnit(BattlescapeGame *parent, const BattleAction &action, BattleItem *ammo, Position pos);
};

}
