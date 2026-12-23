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

#include "UnitWalkBState.h"
#include "MeleeAttackBState.h"
#include "TileEngine.h"
#include "Pathfinding.h"
#include "BattlescapeState.h"
#include "Map.h"
#include "Camera.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Engine/Sound.h"
#include "../Engine/Options.h"
#include "../Engine/Logger.h"
#include "../Mod/Armor.h"
#include "../Mod/Mod.h"
#include "UnitFallBState.h"
#include "AIModule.h"
#include <algorithm>
#include <cmath>

namespace OpenXcom
{

/**
 * Sets up an UnitWalkBState.
 * @param parent Pointer to the Battlescape.
 * @param action Pointer to an action.
 */
UnitWalkBState::UnitWalkBState(BattlescapeGame *parent, BattleAction action) : BattleState(parent, action), _unit(0), _pf(0), _terrain(0), _beforeFirstStep(false), _numUnitsSpotted(0), _preMovementCost(0)
{

}

/**
 * Deletes the UnitWalkBState.
 */
UnitWalkBState::~UnitWalkBState()
{

}

/**
 * Initializes the state.
 */
void UnitWalkBState::init()
{
	_unit = _action.actor;
	_numUnitsSpotted = _unit->getUnitsSpottedThisTurn().size();
	setNormalWalkSpeed();

	if (!_grouped)
	{
		_pf = _parent->getPathfinding();
	}

	_terrain = _parent->getTileEngine();
	_target = _action.target;
	if (Options::traceAI) { Log(LOG_INFO) << "Walking from: " << _unit->getPosition() << "," << " to " << _target;}
	int dir = _pf->getStartDirection();
	if (!_action.strafe && dir != -1 && dir != _unit->getDirection())
	{
		_beforeFirstStep = true;
	}

	if (!_grouped)
	{
		_terrain->addMovingUnit(_unit);
	}
}

/**
 * Deinitalize the state.
 */
void UnitWalkBState::deinit()
{
	if (!_grouped)
	{
		_terrain->removeMovingUnit(_unit);
	}
}

/**
 * Runs state functionality every cycle.
 */
void UnitWalkBState::think()
{
	auto finishWalk = [&]()
	{
		if (_grouped)
		{
			_groupDone = true;
		}
		else
		{
			_parent->popState();
		}
	};

	if (!_unit->getArmor()->allowsMoving())
	{
		_pf->abortPath();
		finishWalk();
		return;
	}

	bool unitSpotted = false;
	int size = _unit->getArmor()->getSize() - 1;
	bool onScreen = (_unit->getVisible() && _parent->getMap()->getCamera()->isOnScreen(_unit->getPosition(), true, size, false));
	if (_unit->isKneeled())
	{
		if (_parent->kneel(_unit))
		{
			return;
		}
		else
		{
			if (_parent->getPanicHandled())
			{
				_action.result = "STR_NOT_ENOUGH_TIME_UNITS";
			}
			_pf->abortPath();
			finishWalk();
			return;
		}
	}


	if (_unit->isOut())
	{
		_pf->abortPath();
		finishWalk();
		return;
	}

	auto cancelCurentMove = [&]
	{
		if (_fallingWhenStopped && !_falling)
		{
			_falling = true;
		}
		else
		{
			_pf->abortPath();
			finishWalk();
		}
	};

	if (_unit->getStatus() == STATUS_WALKING || _unit->getStatus() == STATUS_FLYING)
	{	// next tile must be not occupied
		if ((_parent->getSave()->getTile(_unit->getDestination())->getUnit() == 0) || // next tile must be not occupied
			(_parent->getSave()->getTile(_unit->getDestination())->getUnit() == _unit))
		{
			_groupBlockedBy = nullptr;
			bool onScreenBoundary = (_unit->getVisible() && _parent->getMap()->getCamera()->isOnScreen(_unit->getPosition(), true, size, true));
			_unit->keepWalking(_parent->getSave(), onScreenBoundary); // advances the phase
			playMovementSound();
			if (_parent->getSave()->isPreview())
			{
				_unit->resetTimeUnitsAndEnergy();
			}
		}
		else if (!_falling)
		{
			_unit->lookAt(_unit->getDestination(), (_unit->getTurretType() != -1)); // turn to undiscovered unit
			if (!_grouped)
			{
				_pf->abortPath();
			}
			else
			{
				// turn based group move: another unit got into the tile first, wait halfway until it moves on;
				// when it won't (it is done, or it waits for someone who is), step back and stop here
				_groupBlockedBy = _parent->getSave()->getTile(_unit->getDestination())->getUnit();
				if (_unit->getPosition() == _unit->getLastPosition() && (++_rtBlockedSteps >= GROUP_MAX_WAIT || !_parent->tbWillMoveOn(_unit, _groupBlockedBy)))
				{
					const BattleUnit* blocker = _groupBlockedBy;
					_unit->rtAbortStep();
					_terrain->calculateFOV(_unit);
					if (groupFindWayAround(blocker))
					{
						return;
					}
					_pf->abortPath();
					finishWalk();
					return;
				}
			}
		}

		// unit moved from one tile to the other, update the tiles
		if (_unit->getPosition() != _unit->getLastPosition())
		{
			auto* belowTile = _parent->getSave()->getBelowTile(_unit->getTile());
			_fallingWhenStopped = _unit->haveNoFloorBelow() && _unit->getPosition().z != 0 && _unit->getMovementType() != MT_FLY && _unit->getWalkingPhase() == 0;
			_falling = _fallingWhenStopped && !(
				belowTile && belowTile->hasLadder() && // we do not have any footing but "jump" from ladder to reach ledge
				_unit->getPosition() == _unit->getLastPosition()+Position(0,0,1) && // only vertical move from ladder below
				_pf->getStartDirection() != -1 // move is not canceled, when you cancel "jump" you should fallback to ladder below
			);

			if (_falling)
			{
				for (int x = size; x >= 0; --x)
				{
					for (int y = size; y >= 0; --y)
					{
						Tile *otherTileBelow = _parent->getSave()->getTile(_unit->getPosition() + Position(x,y,-1));
						if (otherTileBelow && otherTileBelow->getUnit())
						{
							_falling = false;
							_fallingWhenStopped = false;
							_pf->dequeuePath();
							_parent->getSave()->addFallingUnit(_unit);
							_parent->statePushFront(new UnitFallBState(_parent));
							return;
						}
					}
				}
			}

			if (!_parent->getMap()->getCamera()->isOnScreen(_unit->getPosition(), true, size, false) && _unit->getFaction() != FACTION_PLAYER && _unit->getVisible())
				_parent->getMap()->getCamera()->centerOnPosition(_unit->getPosition());
			// if the unit changed level, camera changes level with
			_parent->getMap()->getCamera()->setViewLevel(_unit->getPosition().z);
		}

		// is the step finished?
		if (_unit->getStatus() == STATUS_STANDING)
		{
			// update the TU display
			_parent->getSave()->getBattleState()->updateSoldierInfo();
			// if the unit burns floor tiles, burn floor tiles as long as we're not falling
			if (!_falling && (_unit->getSpecialAbility() == SPECAB_BURNFLOOR || _unit->getSpecialAbility() == SPECAB_BURN_AND_EXPLODE))
			{
				_unit->getTile()->ignite(1);
				Position posHere = _unit->getPosition();
				Position voxelHere = posHere.toVoxel() + Position(8,8,-(_unit->getTile()->getTerrainLevel()));
				_parent->getTileEngine()->hit(BattleActionAttack{ BA_NONE, _unit, }, voxelHere, _unit->getBaseStats()->strength, _parent->getMod()->getDamageType(DT_IN), false);

				if (_unit->getStatus() != STATUS_STANDING) // ie: we burned a hole in the floor and fell through it
				{
					_pf->abortPath();
					return;
				}
			}

			if (_unit->getFaction() != FACTION_PLAYER)
			{
				_unit->setVisible(false);
			}

			auto change = _parent->checkForProximityGrenades(_unit);
			// move our personal lighting with us
			_terrain->calculateLighting(change ? LL_ITEMS : LL_UNITS, _unit->getPosition(), 2);
			_terrain->calculateFOV(_unit->getPosition(), 2, false); //update unit visibility for all units which can see last and current position.
			//tile visibility for this unit is handled later.
			unitSpotted = (!_action.ignoreSpottedEnemies && !_falling && !_action.desperate && _unit->getStatus() != STATUS_PANICKING && _numUnitsSpotted != _unit->getUnitsSpottedThisTurn().size());
			// If our friends have already passed, wake them up again:
			if (unitSpotted)
			{
				for (BattleUnit *unit : *(_parent->getSave()->getUnits()))
				{
					if (unit->isOut())
						continue;
					if (!unit->getAIModule() || !unit->isBrutal() || unit->getFaction() != _unit->getFaction())
						continue;
					unit->checkForReactivation(_parent->getSave());
				}
			}

			if (change > 1)
			{
				finishWalk();
				return;
			}
			if (unitSpotted)
			{
				return cancelCurentMove();
			}
			// check for reaction fire
			if (!_falling && !_fallingWhenStopped)
			{
				if (_terrain->checkReactionFire(_unit, _action))
				{
					_groupReacted = true;
					return cancelCurentMove();
				}
			}
			if (_grouped && _rtStopping)
			{
				_pf->abortPath();
				finishWalk();
				return;
			}
		}
		else if (onScreen)
		{
			// make sure the unit sprites are up to date
			if (_pf->getStrafeMove())
			{
				// This is where we fake out the strafe movement direction so the unit "moonwalks"
				int dirTemp = _unit->getDirection();
				_unit->setDirection(_unit->getFaceDirection());
				//TODO fix moonwalk
				_unit->setDirection(dirTemp);
			}
		}
	}

	// we are just standing around, shouldn't we be walking?
	if (_unit->getStatus() == STATUS_STANDING || _unit->getStatus() == STATUS_PANICKING || _unit->getStatus() == STATUS_BERSERK)
	{
		// check if we did spot new units
		if (unitSpotted && !_action.desperate && _unit->getCharging() == 0 && !_falling)
		{
			if (Options::traceAI) { Log(LOG_INFO) << "Uh-oh! Company!"; }
			_unit->setHiding(false); // clearly we're not hidden now
			postPathProcedures();
			return;
		}

		if (onScreen || _parent->getSave()->getDebugMode())
		{
			setNormalWalkSpeed();
		}
		else
		{
			_parent->setStateInterval(0);
		}
		int dir = _pf->getStartDirection();
		if (_falling)
		{
			dir = Pathfinding::DIR_DOWN;
		}

		if (dir != -1)
		{
			if (_pf->getStrafeMove())
			{
				_unit->setFaceDirection(_unit->getDirection());
			}

			_pf->setUnit(_unit); //TODO: remove as was done by `getTUCost`
			auto r = _pf->getTUCost(_unit->getPosition(), dir, _unit, 0, _action.getMoveType());

			auto tu = r.cost.time;
			int energy = r.cost.energy;
			auto destination = r.pos;

			if (tu == Pathfinding::INVALID_MOVE_COST)
			{
				return cancelCurentMove();
			}

			if (tu > _unit->getTimeUnits())
			{
				if (_parent->getPanicHandled())
				{
					_action.result = "STR_NOT_ENOUGH_TIME_UNITS";
				}
				return cancelCurentMove();
			}

			if (energy > _unit->getEnergy())
			{
				if (_parent->getPanicHandled())
				{
					_action.result = "STR_NOT_ENOUGH_ENERGY";
				}
				return cancelCurentMove();
			}

			if (_parent->getPanicHandled() && !_falling && _parent->checkReservedTU(_unit, tu, energy) == false)
			{
				return cancelCurentMove();
			}

			if (_grouped)
			{
				if (_rtStopping)
				{
					_pf->abortPath();
					finishWalk();
					return;
				}
				// _groupBlockedBy = nullptr;
			}

			// we are looking in the wrong way, turn first (unless strafing)
			// we are not using the turn state, because turning during walking costs no tu
			if (dir != _unit->getDirection() && dir < Pathfinding::DIR_UP && !_pf->getStrafeMove())
			{
				_unit->lookAt(dir);
				return;
			}

			// now open doors (if any)
			if (dir < Pathfinding::DIR_UP)
			{
				int door = _terrain->unitOpensDoor(_unit, false, dir);
				if (door == 3)
				{
					return; // don't start walking yet, wait for the ufo door to open
				}
				if (door == 0)
				{
					_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::DOOR_OPEN)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition())); // normal door
				}
				if (door == 1)
				{
					_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::SLIDING_DOOR_OPEN)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition())); // ufo door
					if (_unit->isBrutal() && _unit->isAIControlled())
					{
						if (Options::traceAI)
						{
							Log(LOG_INFO) << "I opened a self-closing door. Let's reconsider the situation.";
						}
						_unit->setWantToEndTurn(false);
						_pf->abortPath();
						_parent->popState();
					}
					return; // don't start walking yet, wait for the ufo door to open
				}
			}

			if (_grouped && !_falling && _parent->rtIsStepClaimed(_unit, destination))
			{
				if (++_rtBlockedSteps < GROUP_MAX_WAIT)
				{
					return; // wait a moment until the other group member steps in
				}
				return cancelCurentMove();
			}
			for (int x = size; x >= 0; --x)
			{
				for (int y = size; y >= 0; --y)
				{
					BattleUnit* unitInMyWay = _parent->getSave()->getTile(destination + Position(x, y, 0))->getOverlappingUnit(_parent->getSave(), TUO_IGNORE_SMALL);
					// can't walk into units in this tile, or on top of other units sticking their head into this tile
					if (!_falling && unitInMyWay && unitInMyWay != _unit)
					{
						if (_grouped)
						{
							_groupBlockedBy = unitInMyWay;
							if (++_rtBlockedSteps < GROUP_MAX_WAIT && _parent->tbWillMoveOn(_unit, unitInMyWay))
							{
								return;
							}
							if (groupFindWayAround(unitInMyWay))
							{
								return;
							}
						}
						_action.clearTU();
						_unit->increaseAIWalkAbortCounter();
						return cancelCurentMove();
					}
				}
			}
			// now start moving
			dir = _pf->dequeuePath();
			if (_falling)
			{
				dir = Pathfinding::DIR_DOWN;
			}

			if (_unit->spendTimeUnits(tu))
			{
				if (_unit->spendEnergy(energy))
				{
					_unit->startWalking(dir, destination, _parent->getSave());
					_beforeFirstStep = false;
					_rtBlockedSteps = 0;
					_groupBlockedBy = nullptr;
				}
			}
			// make sure the unit sprites are up to date
			if (onScreen)
			{
				if (_pf->getStrafeMove())
				{
					// This is where we fake out the strafe movement direction so the unit "moonwalks"
					int dirTemp = _unit->getDirection();
					_unit->setDirection(_unit->getFaceDirection());
					_unit->setDirection(dirTemp);
				}
			}
		}
		else
		{
			postPathProcedures();
			return;
		}
	}

	// turning during walking costs no tu
	if (_unit->getStatus() == STATUS_TURNING)
	{
		// except before the first step.
		if (_beforeFirstStep)
		{
			if (_unit->getArmor()->getTurnBeforeFirstStep())
			{
				_unit->spendTimeUnits(_unit->getTurnCost());
			}
			else
			{
				_preMovementCost++;
			}
		}

		_unit->turn();

		// calculateFOV is unreliable for setting the unitSpotted bool, as it can be called from various other places
		// in the code, ie: doors opening, and this messes up the result.
		_terrain->calculateFOV(_unit);
		unitSpotted = (!_action.ignoreSpottedEnemies && !_falling && !_action.desperate && _unit->getStatus() != STATUS_PANICKING && _numUnitsSpotted != _unit->getUnitsSpottedThisTurn().size());
		if (unitSpotted)
		{
			for (BattleUnit *unit : *(_parent->getSave()->getUnits()))
			{
				if (unit->isOut())
					continue;
				if (!unit->getAIModule() || !unit->isBrutal() || unit->getFaction() != _unit->getFaction())
					continue;
				unit->checkForReactivation(_parent->getSave());
			}
		}

		if (unitSpotted && !_action.desperate && !_unit->getCharging() && !_falling)
		{
			if (_beforeFirstStep)
			{
				_preMovementCost = _preMovementCost * _unit->getTurnCost();
				_unit->spendTimeUnits(_preMovementCost);
			}
			if (Options::traceAI) { Log(LOG_INFO) << "Egads! A turn reveals new units! I must pause!"; }
			_unit->setHiding(false); // not hidden, are we...
			_unit->abortTurn(); //revert to a standing state.
			return cancelCurentMove();
		}
	}
}

/**
 * Aborts unit walking.
 */
void UnitWalkBState::cancel()
{
	if (_beforeFirstStep)
	{
		// cancel here would allow turning without spending any TUs
		return;
	}

	if (_parent->getSave()->getSide() == FACTION_PLAYER && _parent->getPanicHandled())
	_pf->abortPath();
}

/**
 * Handles some calculations when the path is finished.
 */
void UnitWalkBState::postPathProcedures()
{
	_action.clearTU();
	if (_unit->isAIControlled())
	{
		int dir = _action.finalFacing;
		if (_action.finalAction)
		{
			_unit->dontReselect();
		}
		if (_unit->getCharging() != 0)
		{
			dir = _parent->getTileEngine()->getDirectionTo(_unit->getPosition(), _unit->getCharging()->getPosition());
			if (_parent->getTileEngine()->validMeleeRange(_unit, _action.actor->getCharging(), dir))
			{
				BattleAction action;
				action.actor = _unit;
				action.target = _unit->getCharging()->getPosition();
				action.weapon = _unit->getUtilityWeapon(BT_MELEE);
				action.type = BA_HIT;
				action.targeting = true;
				action.updateTU();
				_unit->setCharging(0);
				_parent->statePushBack(new MeleeAttackBState(_parent, action));
			}
		}
		else if (_unit->isHiding())
		{
			dir = _unit->getDirection() + 4;
			_unit->setHiding(false);
			_unit->dontReselect();
		}
		if (dir != -1)
		{
			if (dir >= 8)
			{
				dir -= 8;
			}
			_unit->lookAt(dir);
			while (_unit->getStatus() == STATUS_TURNING)
			{
				_unit->turn();
				_parent->getTileEngine()->calculateFOV(_unit);
			}
		}
	}
	else if (!_parent->getPanicHandled())
	{
		//todo: set the unit to aggrostate and try to find cover?
		_unit->clearTimeUnits();
	}

	_terrain->calculateLighting(LL_UNITS, _unit->getPosition());
	_terrain->calculateFOV(_unit);
	bool unitSpotted = (!_action.ignoreSpottedEnemies && !_falling && !_action.desperate && _unit->getStatus() != STATUS_PANICKING && _numUnitsSpotted != _unit->getUnitsSpottedThisTurn().size());
	// If our friends have already passed, wake them up again:
	if (unitSpotted)
	{
		for (BattleUnit* unit : *(_parent->getSave()->getUnits()))
		{
			if (unit->isOut())
				continue;
			if (!unit->getAIModule() || !unit->isBrutal() || unit->getFaction() != _unit->getFaction())
				continue;
			unit->checkForReactivation(_parent->getSave());
		}
	}

	if (!_falling)
	{
		if (_grouped)
		{
			_groupDone = true;
		}
		else
		{
			_parent->popState();
		}
	}
}

/**
 * Handles some calculations when the walking is finished.
 */
void UnitWalkBState::setNormalWalkSpeed()
{
	if (_unit->getFaction() == FACTION_PLAYER)
		_parent->setStateInterval(Options::battleXcomSpeed);
	else
		_parent->setStateInterval(Options::battleAlienSpeed);
}


/**
 * Handles the stepping sounds.
 */
void UnitWalkBState::playMovementSound()
{
	int size = _unit->getArmor()->getSize() - 1;
	if ((!_unit->getVisible() && !_parent->getSave()->getDebugMode()) || !_parent->getMap()->getCamera()->isOnScreen(_unit->getPosition(), true, size, false)) return;

	Tile *tile = _unit->getTile();
	int sound = -1;
	int unitSound = _unit->getMoveSound();
	int tileSoundOffset = tile->getFootstepSound(_parent->getSave()->getBelowTile(tile));
	int tileSound = Mod::NO_SOUND;
	if (tileSoundOffset > -1)
	{
		// play footstep sound 1
		if (_unit->getWalkingPhase() == 3)
		{
			tileSound = Mod::WALK_OFFSET + (tileSoundOffset*2);
		}
		// play footstep sound 2
		if (_unit->getWalkingPhase() == 7)
		{
			tileSound = Mod::WALK_OFFSET + (tileSoundOffset*2) + 1;
		}
	}
	if (unitSound != Mod::NO_SOUND)
	{
		// if a sound is configured in the ruleset, play that one
		if (_unit->getWalkingPhase() == 0)
		{
			sound = unitSound;
		}
	}
	else
	{
		if (_unit->getStatus() == STATUS_WALKING)
		{
			if (tileSound > Mod::NO_SOUND) //TODO: it should be `!=` but its possbile that offset could get negative is based on mod data
			{
				sound = tileSound;
			}
		}
		else if (_unit->getMovementType() == MT_FLY)
		{
			// play default flying sound
			if (_unit->getWalkingPhase() == 1)
			{
				sound = Mod::FLYING_SOUND;
			}
		}
	}

	sound = ModScript::scriptFunc1<ModScript::SelectMoveSoundUnit>(
		_unit->getArmor(),
		sound,
		_unit, _unit->getWalkingPhase(), unitSound, tileSound, Mod::WALK_OFFSET, tileSoundOffset, Mod::FLYING_SOUND, _action.getMoveType()
	);
	if (sound >= 0)
	{
		_parent->getMod()->getSoundByDepth(_parent->getDepth(), sound)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition()));
	}
}

void UnitWalkBState::rtStop()
{
	_rtStopping = true;
	if (_unit && _unit->getStatus() == STATUS_TURNING)
	{
		_unit->abortTurn();
	}
	if (_pf)
	{
		_pf->abortPath();
	}
}

bool UnitWalkBState::groupFindWayAround(const BattleUnit* blocker)
{
	if (_groupWaysAround >= 3)
	{
		return false;
	}
	++_groupWaysAround;
	_parent->tbSetPathBlocker(blocker);
	_pf->calculate(_unit, _target, _action.getMoveType());
	_parent->tbSetPathBlocker(nullptr);
	if (_pf->getStartDirection() == -1)
	{
		return false;
	}
	_rtBlockedSteps = 0;
	_groupBlockedBy = nullptr;
	return true;
}

GroupWalkBState::GroupWalkBState(BattlescapeGame* parent, BattleAction action, const std::vector<BattleAction>& moves) : BattleState(parent, action), _moves(moves)
{
}


GroupWalkBState::~GroupWalkBState()
{
	for (auto* walker : _walkers)
	{
		_parent->rtReleasePathfinding(walker->getPathfinding());
		delete walker;
	}
}

void GroupWalkBState::init()
{
	if (!_walkers.empty())
	{
		return;
	}
	std::vector<const BattleUnit*> group;
	for (const auto& move : _moves)
	{
		group.push_back(move.actor);
	}
	_parent->tbSetMovingGroup(group);
	for (const auto& move : _moves)
	{
		if (!move.actor || move.actor->isOut())
		{
			continue;
		}
		Pathfinding* pf = _parent->rtAcquirePathfinding();
		pf->calculate(move.actor, move.target, move.getMoveType());
		if (pf->getStartDirection() == -1)
		{
			_parent->rtReleasePathfinding(pf);
			continue;
		}
		auto* walker = new UnitWalkBState(_parent, move);
		walker->setGroupMember(pf);
		walker->init();
		_walkers.push_back(walker);
	}
	if (_walkers.empty())
	{
		_parent->tbSetMovingGroup({});
		_parent->setGroupWalkers(nullptr);
		_parent->popState();
		return;
	}
	_parent->setGroupWalkers(&_walkers);
}


void GroupWalkBState::deinit()
{
	_parent->setGroupWalkers(nullptr);
	_parent->tbSetMovingGroup({});
	for (auto* walker : _walkers)
	{
		walker->deinit();
	}
	BattleUnit* selected = _parent->getSave()->getSelectedUnit();
	if (selected)
	{
		_parent->getSave()->getBattleState()->updateSoldierInfo();
	}
}

void GroupWalkBState::cancel()
{
	for (auto* walker : _walkers)
	{
		walker->rtStop();
	}
}

void GroupWalkBState::think()
{
	auto* fallingUnits = _parent->getSave()->getFallingUnits();
	if (_falling)
	{
		if (fallingUnits->empty())
		{
			_falling = false;
		}
		else
		{
			return;
		}
	}
	bool allDone = true;
	bool anyReacted = false;
	for (auto* walker : _walkers)
	{
		if (walker->groupDone())
		{
			continue;
		}
		walker->think();
		if (!fallingUnits->empty())
		{
			_falling = true;
			return;
		}
		if (walker->groupReacted())
		{
			anyReacted = true;
		}
		if (!walker->groupDone())
		{
			allDone = false;
		}
	}
	if (anyReacted)
	{
		for (auto* walker : _walkers)
		{
			if (!walker->groupDone())
			{
				walker->rtStop();
			}
		}
	}
	if (allDone)
	{
		_parent->popState();
	}
}

}
