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
#include "BattleState.h"
#include "BattlescapeGame.h"
#include "Position.h"

namespace OpenXcom
{

class BattleUnit;
class Pathfinding;
class TileEngine;

/**
 * State for walking units.
 */
class UnitWalkBState : public BattleState
{
private:
	Position _target;
	BattleUnit *_unit;
	Pathfinding *_pf;
	TileEngine *_terrain;

	/// Unit will fall down always.
	bool _falling = false;
	/// Allow to move over some tiles that normally should fall down.
	bool _fallingWhenStopped = false;

	bool _beforeFirstStep;
	/// Handles some calculations when the path is finished.
	void postPathProcedures();
	/// Handles some calculations when the walking is finished.
	void setNormalWalkSpeed();
	/// Handles the stepping sounds.
	void playMovementSound();
	std::size_t _numUnitsSpotted;
	int _preMovementCost;

	static const int GROUP_MAX_WAIT = 600;
	bool _grouped = false;
	bool _groupDone = false;
	bool _groupReacted = false;
	bool _rtStopping = false;
	const BattleUnit* _groupBlockedBy = nullptr;
	int _groupWaysAround = 0;
	int _rtBlockedSteps = 0;
	bool groupFindWayAround(const BattleUnit* blocker);

  public:
	/// Creates a new UnitWalkBState class.
	UnitWalkBState(BattlescapeGame *parent, BattleAction _action);
	/// Cleans up the UnitWalkBState.
	~UnitWalkBState();
	/// Initializes the state.
	void init() override;
	/// Deinitializes the state.
	void deinit() override;
	/// Handles a cancels request.
	void cancel() override;
	/// Runs state functionality every cycle.
	void think() override;

	void setGroupMember(Pathfinding* pf)
	{
		_grouped = true;
		_pf = pf;
	}
	bool groupDone() const { return _groupDone; }
	bool groupReacted() const { return _groupReacted; }
	const BattleUnit* groupBlockedBy() const { return _groupBlockedBy; }
	void rtStop();
	BattleUnit* getWalkingUnit() const { return _unit ? _unit : _action.actor; }
	Pathfinding* getPathfinding() const { return _pf; }
};

/**
 * State for moving a group of units together in turn-based mode, step by step.
 */
class GroupWalkBState : public BattleState
{
  private:
	std::vector<UnitWalkBState*> _walkers;
	std::vector<BattleAction> _moves;
	bool _falling = false;

  public:
	GroupWalkBState(BattlescapeGame* parent, BattleAction action, const std::vector<BattleAction>& moves);
	~GroupWalkBState();
	void init() override;
	void deinit() override;
	void cancel() override;
	void think() override;
};

}
