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
	Position _origin, _targetVoxel, _originVoxel, _baseTargetVoxel;
	int _range;
	/// Tries to create a projectile sprite.
	bool createNewProjectile();
	bool _initialized, _targetFloor;
	// Single projectile group
	struct GroupRound
	{
		Projectile *projectile = nullptr;
		int impact = 0;
		BattleAction action;
		BattleItem *ammo = nullptr;
		bool landed = false;
	};
	std::vector<GroupRound> _group {};
	bool _groupHits = false;
	// Create projectile routine
	bool spawnGunShot(BattleAction &gunAction, BattleItem *gunAmmo, const Position &aimVoxel, double accuracyDivider, bool useCustomOrigin, std::vector<GroupRound> &out);
	// Shotgun pellets creatine routine
	void traceGunPellets(BattleAction &gunAction, BattleItem *gunAmmo, const Position &aimVoxel, std::vector<GroupRound> &out);
	// Projectile sync at map
	void syncMapProjectiles();
	// Projectile fly processing
	bool flyGroup();
	// Projectile landing (finishing fly) processing
	void landGroupRound(GroupRound &round);
	// Projectile group finalizing 'n' handling
	void endGroup(GroupRound *carrier);
	// Clear projectile group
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
