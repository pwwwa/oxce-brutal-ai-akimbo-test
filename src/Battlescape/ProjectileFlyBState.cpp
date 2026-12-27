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
#include <algorithm>
#include "ProjectileFlyBState.h"
#include "ExplosionBState.h"
#include "Projectile.h"
#include "TileEngine.h"
#include "Map.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/HitLog.h"
#include "../Mod/Mod.h"
#include "../Engine/Sound.h"
#include "../Engine/RNG.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleItem.h"
#include "../Engine/Options.h"
#include "AIModule.h"
#include "Camera.h"
#include "Explosion.h"
#include "BattlescapeState.h"
#include "../Savegame/BattleUnitStatistics.h"
#include "../fmath.h"

namespace OpenXcom
{

/**
 * Sets up an ProjectileFlyBState.
 */
ProjectileFlyBState::ProjectileFlyBState(BattlescapeGame* parent, BattleAction action, Position origin, int range) : BattleState(parent, action), _unit(0), _ammo(0), _ammoOp(0), _weaponAct(0), _weaponOp(0), _origin(origin), _originVoxel(-1, -1, -1), _range(range), _initialized(false), _targetFloor(false)
{
}

ProjectileFlyBState::ProjectileFlyBState(BattlescapeGame* parent, BattleAction action) : BattleState(parent, action), _unit(0), _ammo(0), _ammoOp(0), _weaponAct(0), _weaponOp(0), _origin(action.actor->getPosition()), _originVoxel(-1, -1, -1), _range(0), _initialized(false), _targetFloor(false)
{
}

/**
 * Deletes the ProjectileFlyBState.
 */
ProjectileFlyBState::~ProjectileFlyBState()
{
	cleanupGroup();
}

/**
 * Initializes the sequence:
 * - checks if the shot is valid,
 * - calculates the base accuracy.
 */
void ProjectileFlyBState::init()
{
	if (_initialized) return;
	_initialized = true;

	BattleItem *weapon = _action.weapon;

	if (!weapon) // can't shoot without weapon
	{
		_parent->popState();
		return;
	}

	if (!_parent->getSave()->getTile(_action.target)) // invalid target position
	{
		_parent->popState();
		return;
	}

	//test TU only on first lunch waypoint or normal shoot
	if (_range == 0 && !_action.haveTU(&_action.result))
	{
		_parent->popState();
		return;
	}

	_unit = _action.actor;

	bool reactionShoot = _unit->getFaction() != _parent->getSave()->getSide();
	if (_action.type != BA_THROW)
	{
		_ammo = _action.weapon->getAmmoForAction(_action.type, reactionShoot ? nullptr : &_action.result);
		if (!_ammo)
		{
			_parent->popState();
			return;
		}
	}

	if (_unit->isOut() || _unit->isOutThresholdExceed())
	{
		// something went wrong - we can't shoot when dead or unconscious, or if we're about to fall over.
		_parent->popState();
		return;
	}

	// reaction fire
	if (reactionShoot)
	{
		auto target = _parent->getSave()->getTile(_action.target)->getUnit();
		// target is dead: cancel the shot.
		if (!target || target->isOut() || target->isOutThresholdExceed() || target != _parent->getSave()->getSelectedUnit())
		{
			_parent->popState();
			return;
		}
		_unit->lookAt(_action.target, _unit->getTurretType() != -1);
		while (_unit->getStatus() == STATUS_TURNING)
		{
			_unit->turn(_unit->getTurretType() != -1);
		}
	}

	Tile *endTile = _parent->getSave()->getTile(_action.target);
	int distanceSq = _unit->distance3dToPositionSq(_action.target);
	bool isPlayer = _parent->getSave()->getSide() == FACTION_PLAYER;
	if (isPlayer) _parent->getMap()->resetObstacles();
	switch (_action.type)
	{
	case BA_SNAPSHOT:
	case BA_AIMEDSHOT:
	case BA_AUTOSHOT:
	case BA_LAUNCH:
		if (weapon->getRules()->isOutOfRange(distanceSq))
		{
			// out of range
			_action.result = "STR_OUT_OF_RANGE";
			_parent->popState();
			return;
		}
		break;
	case BA_THROW:
		if (!validThrowRange(&_action, _parent->getTileEngine()->getOriginVoxel(_action, 0), _parent->getSave()->getTile(_action.target), _parent->getSave()->getDepth()))
		{
			// out of range
			_action.result = "STR_OUT_OF_RANGE";
			_parent->popState();
			return;
		}
		if (endTile &&
			endTile->getTerrainLevel() == -24 &&
			endTile->getPosition().z + 1 < _parent->getSave()->getMapSizeZ())
		{
			_action.target.z += 1;
		}
		break;
	case BA_AKIMBOSHOT:
		if (_unit->isAkimbo())
		{	
			if (weapon == _unit->getLeftHandWeapon())
			{	// pWWWa: Define primary'n'secondary weapon for further akimbo weapon switching process
				_weaponAct = _unit->getLeftHandWeapon();
				_weaponOp = _unit->getRightHandWeapon();
			}
			else
			{
				_weaponAct = _unit->getRightHandWeapon();
				_weaponOp = _unit->getLeftHandWeapon();
			}
			
			if (_weaponAct->getRules()->isOutOfRange(distanceSq) || _weaponOp->getRules()->isOutOfRange(distanceSq))
			{	// pWWWa: Do not allow to fire when any weapon in hands is out of range
				_action.result = "STR_OUT_OF_RANGE";
				_parent->popState();
				return;
			}

			_ammoOp = _weaponOp->getAmmoForAction(_action.type, reactionShoot ? nullptr : &_action.result);

			if (!_ammoOp)
			{
				_action.result = "STR_NO_ROUNDS_LEFT";
				_parent->popState();
				return;
			}
		}
		else
		{
			_action.result = "STR_NO_ROUNDS_LEFT";
			_parent->popState();
			return;
		}
		break;
	default:
		_parent->popState();
		return;
	}

	// Check for close quarters combat
	if (_parent->getMod()->getEnableCloseQuartersCombat() && _action.type != BA_THROW && _action.type != BA_LAUNCH && _unit->getTurretType() == -1 && !_unit->getArmor()->getIgnoresMeleeThreat())
	{
		// Start by finding 'targets' for the check
		std::vector<BattleUnit*> closeQuartersTargetList;
		int surroundingTilePositions [8][2] = {
			{0, -1}, // north (-y direction)
			{1, -1}, // northeast
			{1, 0}, // east (+ x direction)
			{1, 1}, // southeast
			{0, 1}, // south (+y direction)
			{-1, 1}, // southwest
			{-1, 0}, // west (-x direction)
			{-1, -1}}; // northwest
		for (int dir = 0; dir < 8; dir++)
		{
			Position tileToCheck = _origin;
			tileToCheck.x += surroundingTilePositions[dir][0];
			tileToCheck.y += surroundingTilePositions[dir][1];

			if (_parent->getSave()->getTile(tileToCheck)) // Make sure the tile is in bounds
			{
				BattleUnit* closeQuartersTarget = _parent->getSave()->selectUnit(tileToCheck);
				// Variable for LOS check
				int checkDirection = _parent->getTileEngine()->getDirectionTo(tileToCheck, _unit->getPosition());
				if (closeQuartersTarget && _unit->getFaction() != closeQuartersTarget->getFaction() // Unit must exist and not be same faction
					&& closeQuartersTarget->getArmor()->getCreatesMeleeThreat() // Unit must be valid defender, 2x2 default false here
					&& closeQuartersTarget->getTimeUnits() >= _parent->getMod()->getCloseQuartersTuCostGlobal() // Unit must have enough TUs
					&& closeQuartersTarget->getEnergy() >= _parent->getMod()->getCloseQuartersEnergyCostGlobal() // Unit must have enough Energy
					&& _parent->getTileEngine()->validMeleeRange(closeQuartersTarget, _unit, checkDirection) // Unit must be able to see the unit attempting to fire
					&& !(_unit->getFaction() == FACTION_PLAYER && closeQuartersTarget->getFaction() == FACTION_NEUTRAL) // Civilians don't inhibit player
					&& !(_unit->getFaction() == FACTION_NEUTRAL && closeQuartersTarget->getFaction() == FACTION_PLAYER)) // Player doesn't inhibit civilians
				{
					if (RNG::percent(_parent->getMod()->getCloseQuartersSneakUpGlobal()))
					{
						if (_unit->getFaction() == FACTION_HOSTILE) // alien attacker (including mind-controlled xcom)
						{
							if (!closeQuartersTarget->hasVisibleUnit(_unit))
							{
								continue; // the xcom/civilian victim *DOES NOT SEE* the attacker and cannot defend itself
							}
						}
						else // xcom/civilian attacker (including mind-controlled aliens)
						{
							if (_unit->getTurnsSinceSpotted() > 1)
							{
								continue; // the aliens (as a collective) *ARE NOT AWARE* of the attacker and cannot defend themselves
							}
						}
					}
					closeQuartersTargetList.push_back(closeQuartersTarget);
				}
			}
		}

		if (!closeQuartersTargetList.empty())
		{
			int closeQuartersFailedResults[6] = {
				0,   // Fire straight down
				0,   // Fire straight up
				6,   // Fire left 90 degrees
				7,   // Fire left 45 degrees
				1,   // Fire right 45 degrees
				2 }; // Fire right 90 degrees

			for (auto* bu : closeQuartersTargetList)
			{
				BattleActionAttack attack;
				attack.type = BA_CQB;
				attack.attacker = _action.actor;
				attack.weapon_item = _action.weapon;
				attack.damage_item = _action.weapon;

				// Roll for the check
				if (!_parent->getTileEngine()->meleeAttack(attack, bu))
				{
					// Failed the check, roll again to see result
					if (_parent->getSave()->getSide() == FACTION_PLAYER) // Only show message during player's turn
					{
						_action.result = "STR_FAILED_CQB_CHECK";
					}
					int rng = RNG::generate(0, 5);
					Position closeQuartersFailedNewTarget = _unit->getPosition();
					if (rng == 1)
					{
						closeQuartersFailedNewTarget.z += 1;
					}
					else if (rng > 1)
					{
						int newFacing = (_unit->getDirection() + closeQuartersFailedResults[rng]) % 8;
						closeQuartersFailedNewTarget.x += surroundingTilePositions[newFacing][0];
						closeQuartersFailedNewTarget.y += surroundingTilePositions[newFacing][1];
					}

					// Make sure the new target is in bounds
					if (!_parent->getSave()->getTile(closeQuartersFailedNewTarget))
					{
						// Default to firing at our feet
						closeQuartersFailedNewTarget = _unit->getPosition();
					}

					// Turn to look at new target
					_action.target = closeQuartersFailedNewTarget;
					_unit->lookAt(_action.target, _unit->getTurretType() != -1);
					while (_unit->getStatus() == STATUS_TURNING)
					{
						_unit->turn(_unit->getTurretType() != -1);
					}

					// We're done, spend TUs and Energy; and don't check remaining CQB candidates anymore
					bu->spendTimeUnits(_parent->getMod()->getCloseQuartersTuCostGlobal());
					bu->spendEnergy(_parent->getMod()->getCloseQuartersEnergyCostGlobal());
					break;
				}
			}
		}
	}

	bool forceEnableObstacles = false;
	if (_action.type == BA_LAUNCH || (Options::forceFire && _parent->getSave()->isCtrlPressed(true) && isPlayer) || !_parent->getPanicHandled())
	{
		// target nothing, targets the middle of the tile
		_targetVoxel = _action.target.toVoxel() + TileEngine::voxelTileCenter;

        _originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));

		if (_action.type == BA_LAUNCH)
		{
			if (_targetFloor)
			{
				// launched missiles with two waypoints placed on the same tile: target the floor.
				_targetVoxel.z -= 10;
			}
			else
			{
				// launched missiles go slightly higher than the middle.
				_targetVoxel.z += 4;
			}
		}
	}
	else if (!_action.weapon->getArcingShot(_action.type))
	{
		// determine the target voxel.
		// aim at the center of the unit, the object, the walls or the floor (in that priority)
		// if there is no LOF to the center, try elsewhere (more outward).
		// Store this target voxel.
		Tile *targetTile = _parent->getSave()->getTile(_action.target);
		Position originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));
		bool foundLoF = false;
        bool selfShot = false;

		if (targetTile->getUnit() &&
			((_unit->getFaction() != FACTION_PLAYER) ||
			targetTile->getUnit()->getVisible()))
		{
			if (_origin == _action.target || targetTile->getUnit() == _unit)
			{
				// don't shoot at yourself but shoot at the floor
				_targetVoxel = _action.target.toVoxel() + Position(8, 8, 0);
                selfShot = true;
			}
			else if (Options::battleRealisticAccuracy)
			{
				std::vector<Position> exposedVoxels;
				OpenXcom::BattleActionOrigin bestOriginType;
				Position bestTargetPos;
				size_t bestExposedCount = 0;

				_parent->getTileEngine()->checkVoxelExposure(&originVoxel, targetTile, _unit, isPlayer, &exposedVoxels, nullptr, !isPlayer);

				if (!exposedVoxels.empty())
				{
					foundLoF = true;
					bestExposedCount = exposedVoxels.size();
					bestOriginType = BattleActionOrigin::CENTRE;
					bestTargetPos = exposedVoxels.at(0);
				}

				if (Options::oxceEnableOffCentreShooting) // Determine which shooting position is the best
				{
					for (auto& rel_pos : { BattleActionOrigin::LEFT, BattleActionOrigin::RIGHT })
					{
						exposedVoxels.clear();
						_action.relativeOrigin = rel_pos;
						originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));
						_parent->getTileEngine()->checkVoxelExposure(&originVoxel, targetTile, _unit, isPlayer, &exposedVoxels, nullptr, !isPlayer);

						if (exposedVoxels.size() <=  bestExposedCount) continue;

						foundLoF = true;
						bestExposedCount = exposedVoxels.size();
						bestOriginType = rel_pos;
						bestTargetPos = exposedVoxels.at(0);
					}
				}

				if (foundLoF) // Store the results
				{
					_targetVoxel = bestTargetPos;
					_action.relativeOrigin = bestOriginType;
				}
			}
			else // Classic Accuracy
			{
				foundLoF = _parent->getTileEngine()->canTargetUnit(&originVoxel, targetTile, &_targetVoxel, _unit, isPlayer);

				if (!foundLoF && Options::oxceEnableOffCentreShooting)
				{
					// If we can't target from the standard shooting position, try a bit left and right from the centre.
					for (auto& rel_pos : { BattleActionOrigin::LEFT, BattleActionOrigin::RIGHT })
					{
						_action.relativeOrigin = rel_pos;
						originVoxel = _parent->getTileEngine()->getOriginVoxel(_action, _parent->getSave()->getTile(_origin));
						foundLoF = _parent->getTileEngine()->canTargetUnit(&originVoxel, targetTile, &_targetVoxel, _unit, isPlayer);
						if (foundLoF)
						{
							break;
						}
					}
				}
			}

            if (!foundLoF && !selfShot)
			{
				// Failed to find LOF
				_action.relativeOrigin = BattleActionOrigin::CENTRE; // reset to the normal origin

				_targetVoxel = TileEngine::invalid.toVoxel(); // out of bounds, even after voxel to tile calculation.
				if (isPlayer)
				{
					forceEnableObstacles = true;
				}
			}
		}
		else
		{
			_targetVoxel = _parent->getTileEngine()->adjustTargetVoxelFromTileType(&originVoxel, targetTile, _unit, isPlayer);
		}
	}

	if (createNewProjectile())
	{
		auto conf = weapon->getActionConf(_action.type);
		if (_parent->getMap()->isAltPressed() || (conf && !conf->followProjectiles))
		{
			// temporarily turn off camera following projectiles to prevent annoying flashing effects (e.g. on minigun-like weapons)
			_parent->getMap()->setFollowProjectile(false);
		}
		if (_range == 0) _action.spendTU();
		_parent->getMap()->setCursorType(CT_NONE);
		_parent->getMap()->getCamera()->stopMouseScrolling();
		_parent->getMap()->disableObstacles();
		_unit->updateEnemyKnowledge(_parent->getSave()->getTileIndex(_unit->getPosition()), true);
	}
	else if (isPlayer && (_targetVoxel.z >= 0 || forceEnableObstacles))
	{
		_parent->getMap()->enableObstacles();
	}
}

/**
 * Tries to create a projectile sprite and add it to the map,
 * calculating its trajectory.
 * @return True, if the projectile was successfully created.
 */
bool ProjectileFlyBState::createNewProjectile()
{
	const int shotIndex = _action.autoShotCounter++;
	const double accuracyDivider = !_parent->getPanicHandled() ? 200.0 : 100.0;

	cleanupGroup();

	if (_action.type == BA_THROW)
	{	// pWWWa: "Fire in the hole" case
		Projectile* projectile = new Projectile(_parent->getMod(), _parent->getSave(), _action, _origin, _targetVoxel, nullptr);
		auto attack = BattleActionAttack::GetAferShoot(_action, nullptr);
		int impact = projectile->calculateThrow(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider);
		const RuleItem* ruleItem = _action.weapon->getRules();

		if (impact != V_OUTOFBOUNDS)
		{
			if (_unit->getFaction() != FACTION_PLAYER && ruleItem->isGrenadeOrProxy())
			{
				_action.weapon->setFuseTimer(ruleItem->getFuseTimerDefault());
			}
			_action.weapon->moveToOwner(nullptr);
			if (_action.weapon->getGlow())
			{
				_parent->getTileEngine()->calculateLighting(LL_UNITS, _unit->getPosition());
				_parent->getTileEngine()->calculateFOV(_unit->getPosition(), _action.weapon->getGlowRange(), false);
			}
			_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::ITEM_THROW)->play(-1, _parent->getMap()->getSoundAngle(_unit->getPosition()));
			if (!Mod::EXTENDED_EXPERIENCE_AWARD_SYSTEM)
			{
				_unit->addThrowingExp();
			}
			_group.push_back(GroupRound{projectile, impact, _action, nullptr, false});
		}
		else
		{
			delete projectile;
			_parent->getMap()->clearProjectiles();
			_action.result = "STR_UNABLE_TO_THROW_HERE";
			_action.clearTU();
			_parent->popState();
			return false;
		}
	}
	else
	{	//pWWWa: "Shot in the dark" (c)
		const bool isAkimbo = (_action.type == BA_AKIMBOSHOT);

		struct WeaponSet
		{	// Akimbo: collect proper weapon and ammo into solid set for each hand 
			BattleItem* weapon;
			BattleItem* &ammo;
		};

		WeaponSet sets[2] = { {isAkimbo ? _weaponAct : _action.weapon, _ammo},
							  {isAkimbo ? _weaponOp : nullptr, _ammoOp} };

		bool hasSprayTurn = false;

		for (WeaponSet &set : sets)
		{
			if (!set.weapon || !set.ammo)
				continue;

			const bool hasShot = (_action.type == BA_LAUNCH) || (set.weapon->haveNextShotsForAction(_action.type, shotIndex) && set.ammo->getAmmoQuantity() > 0);
			if (!hasShot)
				continue;

			if (_action.sprayTargeting && !_action.waypoints.empty())
			{
				_targetVoxel = prepareSprayTarget(set.weapon);
				hasSprayTurn = true;
			}

			BattleAction gunAction = _action;
			gunAction.weapon = set.weapon;
			spawnGunShot(gunAction, set.ammo, _targetVoxel, accuracyDivider);
		}

		if (hasSprayTurn)
		{
			_unit->lookAt(_targetVoxel.toTile(), _unit->getTurretType() != -1);
			while (_unit->getStatus() == STATUS_TURNING)
			{
				_unit->turn(_unit->getTurretType() != -1);
			}
		}
	}

	if (_group.empty())
	{
		if (_parent->getPanicHandled())
		{
			_action.result = _action.weapon->getArcingShot(_action.type) ? "STR_NO_TRAJECTORY" : "STR_NO_LINE_OF_FIRE";
		}
		_unit->abortTurn();
		_parent->popState();
		return false;
	}

	_parent->setStateInterval(1000 / 60);
	if (_action.type != BA_THROW)
	{	// pWWWa: cosmetic hand rising for shot 
		_unit->aim(true);
	}
	_groupHits = false;
	_unit->rememberXP();
	syncMapProjectiles();
	return true;
}

/**
 * Deinitialize the state.
 */
void ProjectileFlyBState::deinit()
{
	_parent->getMap()->setFollowProjectile(true); // turn back on when done shooting
	_parent->getMap()->clearProjectiles();
}

/**
 * Animates the projectile (moves to the next point in its trajectory).
 * If the animation is finished the projectile sprite is removed from the map,
 * and this state is finished.
 */
void ProjectileFlyBState::think()
{
	_parent->getSave()->getBattleState()->clearMouseScrollingState();
	if (_group.empty())
	{ // pWWWa: No projectiles - let check can unit shoot one more time
		bool hasFloor = _action.actor->haveNoFloorBelow() == false;
		bool unitCanFly = _action.actor->getMovementType() == MT_FLY;

		if (hasMoreShots() && !_action.actor->isOut() && (hasFloor || unitCanFly))
		{	// pWWWa: ready for shot again - let do it
			createNewProjectile();
			if (_action.cameraPosition.z != -1)
			{
				_parent->getMap()->getCamera()->setMapOffset(_action.cameraPosition);
				_parent->getMap()->invalidate();
			}
		}
		else
		{	// pWWWa: "No honey - no money"
			if (_action.cameraPosition.z != -1 && _action.waypoints.size() <= 1)
			{
				_parent->getMap()->getCamera()->setMapOffset(_action.cameraPosition);
				_parent->getMap()->invalidate();
			}
			if (!_parent->getSave()->getUnitsFalling() && _parent->getPanicHandled())
			{
				_parent->getTileEngine()->checkReactionFire(_unit, _action);
			}
			if (!_unit->isOut())
			{
				_unit->abortTurn();
			}
			if (_parent->getSave()->getSide() == FACTION_PLAYER || _parent->getSave()->getDebugMode())
			{
				_parent->setupCursor();
			}
			_parent->convertInfected();
			_parent->popState();
		}
	}
	else
	{
		flyGroup();
	}
}

/**
 * Flying projectiles cannot be cancelled,
 * but they can be "skipped".
 */
void ProjectileFlyBState::cancel()
{
	if (!_group.empty())
	{
		Position lastPos(-1, -1, -1);
		for (GroupRound &round : _group)
		{
			if (!round.landed && round.projectile)
			{
				round.projectile->skipTrajectory();
				lastPos = round.projectile->getPosition().toTile();
			}
		}
		if (lastPos.x != -1 && !_parent->getMap()->getCamera()->isOnScreen(lastPos, false, 0, false))
		{
			_parent->getMap()->getCamera()->centerOnPosition(lastPos);
		}
	}
	if (_parent->areAllEnemiesNeutralized())
	{	// stop autoshots and akimbo shots when battle auto-ends
		_action.autoShotCounter = 1000;
	}
}

/**
 * Validates the throwing range.
 * @param action Pointer to throw action.
 * @param origin Position to throw from.
 * @param target Tile to throw to.
 * @param depth Battlescape depth.
 * @return True when the range is valid.
 */
bool ProjectileFlyBState::validThrowRange(BattleAction *action, Position origin, Tile *target, int depth)
{
	// note that all coordinates and thus also distances below are in number of tiles (not in voxels).
	if (action->type != BA_THROW)
	{
		return true;
	}
	int xdiff = action->target.x - action->actor->getPosition().x;
	int ydiff = action->target.y - action->actor->getPosition().y;
	int realDistanceSq = (xdiff * xdiff) + (ydiff * ydiff);

	int compatibilityDistanceSq = action->actor->distance3dToPositionSq(action->target); // 3d distance for compatibility with Map::drawTerrain()
	if (action->weapon->getRules()->isOutOfThrowRange(compatibilityDistanceSq, depth))
	{
		// if out of item's throw range, stop... no need to check weight- and strength-based range
		return false;
	}

	double realDistance = sqrt((double)realDistanceSq);

	int offset = 2;
	int diffZ = (origin.z)-((action->target.z * 24 + offset) - target->getTerrainLevel(target->getUnit()));
	int weight = action->weapon->getTotalWeight();
	double maxDistance = (getMaxThrowDistance(weight, action->actor->getBaseStats()->strength, diffZ) + 8) / 16.0;

	if (depth > 0 && Mod::EXTENDED_UNDERWATER_THROW_FACTOR > 0)
	{
		maxDistance = maxDistance * (double)Mod::EXTENDED_UNDERWATER_THROW_FACTOR / 100.0;
	}

	return realDistance <= maxDistance;
}

/**
 * Validates the throwing range.
 * @param weight the weight of the object.
 * @param strength the strength of the thrower.
 * @param level the difference in height between the thrower and the target.
 * @return the maximum throwing range.
 */
int ProjectileFlyBState::getMaxThrowDistance(int weight, int strength, int level)
{
	double curZ = level + 0.5;
	double dz = 1.0;
	int dist = 0;
	while (dist < 4000) //just in case
	{
		dist += 8;
		if (dz<-1)
			curZ -= 8;
		else
			curZ += dz * 8;

		if (curZ < 0 && dz < 0) //roll back
		{
			dz = std::max(dz, -1.0);
			if (std::abs(dz)>1e-10) //rollback horizontal
				dist -= curZ / dz;
			break;
		}
		dz -= (double)(50 * weight / strength)/100;
		if (dz <= -2.0) //become falling
			break;
	}
	return dist;
}

/**
 * Set the origin voxel, used for the blaster launcher.
 * @param pos the origin voxel.
 */
void ProjectileFlyBState::setOriginVoxel(const Position& pos)
{
	_originVoxel = pos;
}

/**
 * Set the boolean flag to angle a blaster bomb towards the floor.
 */
void ProjectileFlyBState::targetFloor()
{
	_targetFloor = true;
}

/**
 * Updates hit/friendly-fire statistics, accuracy milestones, and AI enemy knowledge
 * when a projectile hits a unit.
 * @param parent Pointer to the active BattlescapeGame.
 * @param action The BattleAction that produced the shot.
 * @param ammo Pointer to the BattleItem used as ammunition.
 * @param pos Impact position in voxel space.
 */
void ProjectileFlyBState::projectileHitUnit(BattlescapeGame *parent, const BattleAction &action, BattleItem *ammo, Position pos)
{
	BattleUnit* unit = action.actor;
	BattleUnit* victim = parent->getSave()->getTile(pos.toTile())->getOverlappingUnit(parent->getSave());
	BattleUnit* targetVictim = parent->getSave()->getTile(action.target)->getUnit(); // Who we were aiming at (not necessarily who we hit)
	if (victim && !victim->isOut())
	{
		victim->getStatistics()->hitCounter++;
		if (unit->getOriginalFaction() == FACTION_PLAYER && victim->getOriginalFaction() == FACTION_PLAYER)
		{
			victim->getStatistics()->shotByFriendlyCounter++;
			unit->getStatistics()->shotFriendlyCounter++;
		}
		if (victim == targetVictim) // Hit our target
		{
			int distanceSq = action.actor->distance3dToUnitSq(victim);
			int distance = (int)std::ceil(sqrt(float(distanceSq)));
			int accuracy = BattleUnit::getFiringAccuracy(BattleActionAttack::GetAferShoot(action, ammo), parent->getMod());

			{
				int upperLimit, lowerLimit;
				int dropoff = action.weapon->getRules()->calculateLimits(upperLimit, lowerLimit, parent->getSave()->getDepth(), action.type);

				if (distance > upperLimit)
				{
					accuracy -= (distance - upperLimit) * dropoff;
				}
				else if (distance < lowerLimit)
				{
					accuracy -= (lowerLimit - distance) * dropoff;
				}
				if (accuracy < 0)
				{
					accuracy = 0;
				}
			}

			unit->getStatistics()->shotsLandedCounter++;
			if (distance > 30)
			{
				unit->getStatistics()->longDistanceHitCounter++;
			}
			if (accuracy < distance)
			{
				unit->getStatistics()->lowAccuracyHitCounter++;
			}
		}
		int turnBefore = victim->getTurnsSinceSeen(unit->getFaction());
		victim->updateEnemyKnowledge(parent->getSave()->getTileIndex(victim->getPosition()), true);
		if (turnBefore != victim->getTurnsSinceSeen(unit->getFaction()))
		{
			for (BattleUnit* bu : *(parent->getSave()->getUnits()))
			{
				if (bu->isOut())
					continue;
				if (!bu->getAIModule() || !bu->isBrutal())
					continue;
				bu->checkForReactivation(parent->getSave());
			}
		}
	}
}

/**
 * Create projectile routine ( createProjectile() extension)
 * @param gunAction current Battle Action.
 * @param gunAmmo ammo from current weapon.
 * @param aimVoxel ref to aiming position.
 * @param accuracyDivider accuracy divider (2x if unit is panicked).
 * @return true if projectile is spawned
 */
bool ProjectileFlyBState::spawnGunShot(BattleAction& gunAction, BattleItem* gunAmmo, const Position& aimVoxel, double accuracyDivider)
{
	if (aimVoxel == TileEngine::invalid.toVoxel())
	{
		return false;
	}

	auto attack = BattleActionAttack::GetAferShoot(gunAction, gunAmmo);
	const double firingAcc = BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider;
	const bool isArcing = gunAction.weapon->getArcingShot(gunAction.type);

	// Let emit projectile from proper side for Akimbo: origin hand -> center -> opposite hand
	BattleActionOrigin origins[3] = {gunAction.relativeOrigin, BattleActionOrigin::CENTRE, BattleActionOrigin::CENTRE};
	int originCount = 1;

	if (_action.type == BA_AKIMBOSHOT)
	{
		origins[0] = (gunAction.weapon == _unit->getLeftHandWeapon()) ? BattleActionOrigin::LEFT : BattleActionOrigin::RIGHT;
		origins[1] = BattleActionOrigin::CENTRE;
		origins[2] = (origins[0] == BattleActionOrigin::LEFT) ? BattleActionOrigin::RIGHT : BattleActionOrigin::LEFT;

		originCount = 3;
	}

	Projectile* proj = nullptr;
	int impact = V_EMPTY;

	for (int i = 0; i < originCount; ++i)
	{
		gunAction.relativeOrigin = origins[i];
		proj = new Projectile(_parent->getMod(), _parent->getSave(), gunAction, _origin, aimVoxel, gunAmmo);

		if (isArcing)
		{
			impact = proj->calculateThrow(firingAcc);
		}
		else if (_originVoxel != TileEngine::invalid)
		{
			impact = proj->calculateTrajectory(firingAcc, _originVoxel, false);
		}
		else
		{
			impact = proj->calculateTrajectory(firingAcc);
		}

		if ((impact != V_EMPTY || gunAction.type == BA_LAUNCH) && (!isArcing || impact != V_OUTOFBOUNDS))
		{
			break;
		}

		delete proj;
		proj = nullptr;
	}

	if (!proj)
	{
		return false;
	}

	if (gunAmmo && gunAmmo->getRules()->getFireSound() != Mod::NO_SOUND)
	{
		_parent->getMod()->getSoundByDepth(_parent->getDepth(), gunAmmo->getRules()->getFireSound())->play(-1, _parent->getMap()->getSoundAngle(proj->getOrigin()));
	}
	else if (gunAction.weapon->getRules()->getFireSound() != Mod::NO_SOUND)
	{
		_parent->getMod()->getSoundByDepth(_parent->getDepth(), gunAction.weapon->getRules()->getFireSound())->play(-1, _parent->getMap()->getSoundAngle(proj->getOrigin()));
	}

	if (gunAction.type != BA_LAUNCH)
	{
		gunAction.weapon->spendAmmoForAction(gunAction.type, _parent->getSave());
		_unit->getStatistics()->shotsFiredCounter++;
	}
	if (_action.actor)
	{
		_parent->getSave()->appendToHitLog(HITLOG_NEW_SHOT, _action.actor->getFaction());
	}

	_group.push_back(GroupRound{proj, impact, gunAction, gunAmmo, false});
	if (gunAmmo && gunAmmo->getRules()->getShotgunPellets() != 0)
	{
		traceGunPellets(gunAction, gunAmmo, aimVoxel);
	}
	return true;
}

/**
 * Shotgun additional pellets creating routine
 * @param gunAction current Battle Action.
 * @param gunAmmo ammo from current weapon.
 * @param aimVoxel ref to aiming position.
 */

void ProjectileFlyBState::traceGunPellets(BattleAction& gunAction, BattleItem* gunAmmo, const Position& aimVoxel)
{
	if (!gunAmmo)
	{
		return;
	}

	const int pellets = gunAmmo->getRules()->getShotgunPellets();
	if (pellets <= 1)
	{
		return;
	}

	auto attack = BattleActionAttack::GetAferShoot(gunAction, gunAmmo);
	const int behaviorType = gunAmmo->getRules()->getShotgunBehaviorType();
	const int spread = gunAmmo->getRules()->getShotgunSpread();
	const int choke = gunAction.weapon->getRules()->getShotgunChoke();
	const bool isArcing = gunAction.weapon->getArcingShot(gunAction.type);

	Position target = aimVoxel;
	if (!isArcing && behaviorType == 1 && !_group.empty())
	{
		const Position leadImpact = _group.back().projectile->getPosition();
		if (leadImpact != _parent->getSave()->getTileEngine()->getOriginVoxel(gunAction, _parent->getSave()->getTile(_origin)))
		{
			target = leadImpact;
		}
	}

	gunAction.autoShotCounter = std::max(2, gunAction.autoShotCounter); // do not check other pellets for valididty again

	for (int i = 1; i < pellets; ++i)
	{
		Projectile* proj = new Projectile(_parent->getMod(), _parent->getSave(), gunAction, _origin, target, gunAmmo);
		double pelletAcc = (behaviorType == 1)
						 ? std::max(0.0, (1.0 - spread / 100.0) * choke / 100.0)
						 : std::max(0.0, (BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / 100.0) - i * 5.0 * spread / 100.0);

		const int impact = isArcing ? proj->calculateThrow(pelletAcc) : proj->calculateTrajectory(pelletAcc);
		_group.push_back(GroupRound{proj, impact, gunAction, gunAmmo, false});
	}
}



/**
 * Collect landed (which already hit or will flay away from map) projectiles from the group and pass them
 * to the Map for "background rendering".
 */
void ProjectileFlyBState::syncMapProjectiles()
{
	std::vector<Projectile*> flying;
	flying.reserve(_group.size());
	for (const GroupRound& round : _group)
	{
		if (!round.landed && round.projectile)
		{
			flying.push_back(round.projectile);
		}
	}
	_parent->getMap()->setProjectiles(std::move(flying));
}

/**
 * Projectile landing routine. Hit processing during fly.
 * @param round Projectile structure
*/
void ProjectileFlyBState::landGroupRound(GroupRound& round)
{
	round.landed = true;
	if (round.impact == V_OUTOFBOUNDS || !round.projectile)
		return;

	auto attack = BattleActionAttack::GetAferShoot(round.action, round.ammo);
	auto ammoRule = round.ammo->getRules();
	const int radius = ammoRule->getExplosionRadius(attack);
	const bool isBig = (radius > 0);
	const int offset = (isBig && round.impact != V_UNIT) ? -2 : 0;
	const Position at = round.projectile->getPosition(offset);

	if (round.impact == V_UNIT)
	{
		projectileHitUnit(_parent, round.action, round.ammo, at);
	}

	const int power = round.action.weapon->getRules()->getIgnoreAmmoPower()
					? round.action.weapon->getRules()->getPowerBonus(attack) - round.action.weapon->getRules()->getPowerRangeReduction(round.projectile->getDistance())
					: ammoRule->getPowerBonus(attack) - ammoRule->getPowerRangeReduction(round.projectile->getDistance());

	int hitSound = ammoRule->getHitSound();
	int frame = 0;
	int frameCount = ammoRule->getHitAnimationFrames();
	int spawnCount = 1;
	int spread = 0;
	int delayStep = 1;

	if (isBig)
	{	// pWWWa: borrowed ExplosionBState routine part for handling projectiles hits on the fly
		const int powerForAnimation = ammoRule->getPowerForAnimation() > 0 ? ammoRule->getPowerForAnimation() : power;
		frame = ammoRule->getHitAnimation() > 0 ? ammoRule->getHitAnimation() : Mod::EXPLOSION_OFFSET;

		if (_parent->getDepth() > 0)
		{
			frame -= (frameCount > 0 ? frameCount : Explosion::EXPLODE_FRAMES);
		}

		spawnCount = std::max(1, powerForAnimation / 5);
		spread = powerForAnimation / 2;
		delayStep = std::max(1, spawnCount / 5);
		hitSound = power <= 80 ? Mod::SMALL_EXPLOSION : Mod::LARGE_EXPLOSION;

		if (ammoRule->getExplosionHitSound() != -1)
		{
			hitSound = ammoRule->getExplosionHitSound();
		}

		_parent->getMap()->setBlastFlash(true);
		_parent->getTileEngine()->explode(attack, at, power, ammoRule->getDamageType(), radius);
	}
	else
	{
		if (ammoRule->getDamageType()->isDirect())
		{
			frame = ammoRule->getHitAnimation();
		}
		if (!ammoRule->getPierceType())
		{	// pWWWa: avoid extra damage for pierce pellets at final destination
			_parent->getSave()->getTileEngine()->hit(attack, at, power, ammoRule->getDamageType());
		}
	}

	int frameDelay = 0;
	for (int i = 0; i < spawnCount; ++i)
	{	// pWWWa: unified loop for direct'n'AoE hit animation routine
		Position p = at;
		if (spread > 0)
		{
			p.x += RNG::generate(-spread, spread);
			p.y += RNG::generate(-spread, spread);
		}
		_parent->getMap()->getExplosions()->push_back(new Explosion(p, frame, frameDelay, isBig, false, frameCount));
		if (i > 0 && i % delayStep == 0)
		{
			frameDelay++;
		}
	}
		/** /
		static Uint32 lastBlastSoundTick = 0;
		const Uint32 now = SDL_GetTicks();
		if (!lastBlastSoundTick || now - lastBlastSoundTick >= 50)
		{
			lastBlastSoundTick = now;
			_parent->playSound(sound, at);
		}
		/**/
	_parent->playSound(hitSound, at);
	_groupHits = true;
}

/**
 * Projectile group finalizing 'n' handling, when "carrier" reached final destination
 * @param carrier Main projectile
 */
void ProjectileFlyBState::endGroup(GroupRound* carrier)
{
	if (_action.type == BA_THROW)
	{
		if (carrier && carrier->projectile)
		{
			_parent->getMap()->resetCameraSmoothing();
			Position pos = carrier->projectile->getPosition(Projectile::ItemDropVoxelOffset).toTile();

			if (pos.y >= _parent->getSave()->getMapSizeY()) pos.y--;

			if (pos.x >= _parent->getSave()->getMapSizeX()) pos.x--;

			_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::ITEM_DROP)->play(-1, _parent->getMap()->getSoundAngle(pos));
			const RuleItem* ruleItem = _action.weapon->getRules();
			auto attack = BattleActionAttack::GetAferShoot(_action, nullptr);

			if (_action.weapon->fuseThrowEvent())
			{
				if (ruleItem->getBattleType() == BT_GRENADE || ruleItem->getBattleType() == BT_PROXIMITYGRENADE)
				{
					_parent->statePushFront(new ExplosionBState(_parent, carrier->projectile->getLastPositions(Projectile::ItemDropVoxelOffset), attack));
				}
				else
				{
					_parent->getSave()->removeItem(_action.weapon);
				}
			}
			else
			{
				_parent->dropItem(pos, _action.weapon);
				if (_unit->isAIControlled() && ruleItem->isGrenadeOrProxy())
				{
					_parent->getTileEngine()->setDangerZone(pos, ruleItem->getExplosionRadius(attack), _action.actor);
				}
			}
		}
		cleanupGroup();
		return;
	}

	if (advanceMissileWaypoint(carrier))
	{
		return;
	}

	auto tmpUnit = _parent->getSave()->getTile(_action.target)->getUnit();
	if (tmpUnit && tmpUnit != _unit)
	{
		tmpUnit->getStatistics()->shotAtCounter++;
	}
	_parent->getMap()->resetCameraSmoothing();
	if (_action.type == BA_LAUNCH)
	{
		_action.weapon->spendAmmoForAction(_action.type, _parent->getSave());
	}

	const bool noMoreShots = !hasMoreShots();

	if (carrier && carrier->projectile)
	{
		auto attack = BattleActionAttack::GetAferShoot(carrier->action, carrier->ammo);
		const int offset = (carrier->ammo->getRules()->getExplosionRadius(attack) != 0 && carrier->impact != V_UNIT) ? -2 : 0;
		const Position at = carrier->projectile->getPosition(offset);
		_parent->statePushFront(new ExplosionBState(_parent,
													carrier->projectile->getLastPositions(offset),
													attack,
													0,
													noMoreShots,
													_range + carrier->projectile->getDistance()));

		if (carrier->impact == V_UNIT)
		{
			projectileHitUnit(_parent, carrier->action, carrier->ammo, at);
		}
	}
	else
	{
		if (_groupHits)
		{
			BattleAction hitAction = _action;
			BattleItem* hitAmmo = _ammo;
			if (!hitAmmo && _ammoOp)
			{
				hitAction.weapon = _weaponOp;
				hitAmmo = _ammoOp;
			}

			auto attack = BattleActionAttack::GetAferShoot(hitAction, hitAmmo);
			_parent->checkForCasualties(hitAmmo ? hitAmmo->getRules()->getDamageType() : nullptr, attack);
			_parent->getSave()->reviveUnconsciousUnits(true);
			_parent->convertInfected();

			if (Tile* t = _parent->getSave()->getTileEngine()->checkForTerrainExplosions())
			{
				_parent->statePushBack(new ExplosionBState(_parent, t->getPosition().toVoxel() + Position(8, 8, 0), BattleActionAttack{BA_NONE, _unit}, t, false, 0, 0));
			}
		}
		if (noMoreShots)
		{
			_unit->aim(false);
		}
	}

	_unit->nerfXP();

	// Pass rest projectiles without hitting result to Map for finishing at background
	std::vector<Projectile*> strays;
	for (GroupRound &round : _group)
	{
		if (!round.landed && round.projectile && round.impact == V_OUTOFBOUNDS)
		{
			strays.push_back(round.projectile);
			round.projectile = nullptr;
		}
	}
	if (!strays.empty())
	{
		_parent->getMap()->addStrays(strays);
	}

	cleanupGroup();
}

/**
 * Clears active projectiles from the Map, deletes all remaining Projectile
 * instances owned by the group, and resets group state flags.
 */
void ProjectileFlyBState::cleanupGroup()
{
	if (_parent && _parent->getMap())
	{
		_parent->getMap()->clearProjectiles();
	}
	for (GroupRound &round : _group)
	{
		delete round.projectile;
	}
	_group.clear();
	_groupHits = false;
}

/**
 * Advances all active projectiles in the group by one tick, processes early
 * impacts via landGroupRound(), and finalizes the volley via endGroup()
 * once no projectiles remain in flight inside the map.
 * @return True if at least one projectile in the group finished its trajectory this tick.
 */
bool ProjectileFlyBState::flyGroup()
{
	std::vector<GroupRound*> landing {};
	bool laterInMap = false;

	for (GroupRound &round : _group)
	{
		if (round.landed || !round.projectile)
		{
			continue;
		}

		const bool isPierce = round.ammo && round.ammo->getRules()->getPierceType();
		if (!round.projectile->move())
		{
			if (isPierce)
			{	// pWWWa: pierceType projectile final destination handling
				round.impact = (_action.type == BA_LAUNCH && _action.waypoints.size() > 1)
							 ? V_EMPTY
							 : (round.projectile->getPiercePower() > 0)
								   ? V_OUTOFBOUNDS
								   : _parent->getTileEngine()->voxelCheck(round.projectile->getPosition(), _unit); // pWWWa: spawn dummy hit animation with zero damage and handle via ExplosionBState
			}

			if (round.ammo && round.ammo->getRules()->getMaxRangeEvent())
			{	// pWWWa: projectile MaxRangeEvent handling
				if (round.ammo->getRules()->isOutOfRange(_action.actor->distance3dToPositionSq(round.projectile->getPosition().toTile())) ||
					(_action.type == BA_LAUNCH && _action.waypoints.size() == 1 &&
					 _action.actor->distance3dToPositionSq(round.projectile->getPosition().toTile()) > _action.actor->distance3dToPositionSq(_action.target)))
				{
					switch (round.ammo->getRules()->getMaxRangeEvent())
					{
						case 1:	round.impact = V_EMPTY;	break; // create hit animation / explosion
						case 2:	round.impact = V_OUTOFBOUNDS;  // vanish
					}
				}
			}
			landing.push_back(&round);
		}
		else if (round.impact != V_OUTOFBOUNDS || isPierce)
		{
			laterInMap = true;
		}
	}

	if (landing.empty())
	{
		return false;
	}

	GroupRound *carrier = nullptr;
	if (!laterInMap)
	{
		for (auto it = landing.rbegin(); it != landing.rend(); ++it)
		{
			if ((*it)->impact != V_OUTOFBOUNDS || _action.type == BA_THROW)
			{
				carrier = *it;
				break;
			}
		}
	}

	for (GroupRound *round : landing)
	{
		if (round != carrier)
		{
			landGroupRound(*round);
		}
	}

	if (!laterInMap)
	{
		endGroup(carrier);
	}
	else
	{
		syncMapProjectiles();
	}
	return true;
}

/**
 * Checks if any weapon in the current action still has shots and ammo left.
 */
bool ProjectileFlyBState::hasMoreShots() const
{
	if (_action.type != BA_AKIMBOSHOT)
	{
		return _action.weapon && _action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _ammo && _ammo->getAmmoQuantity() != 0;
	}
	const bool actReady = _weaponAct && _weaponAct->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _ammo && _ammo->getAmmoQuantity() != 0;
	const bool opReady = _weaponOp && _weaponOp->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _ammoOp && _ammoOp->getAmmoQuantity() != 0;
	return actReady || opReady;
}

/**
 * Pops the next waypoint for spray targeting and clamps it to weapon range.
 */
Position ProjectileFlyBState::prepareSprayTarget(BattleItem* gun)
{
	if (_action.waypoints.empty())
	{
		return _targetVoxel;
	}

	Position vox = _action.waypoints.back();
	_action.waypoints.pop_back();

	const Position targetPosition = vox.toTile();
	const int distanceSq = _action.actor->distance3dToPositionSq(targetPosition);

	if (gun && gun->getRules()->isOutOfRange(distanceSq))
	{
		Position actorPosition = _action.actor->getPosition();
		int maxRange = gun->getRules()->getMaxRange();
		int distance = (int)std::ceil(sqrt(float(distanceSq)));
		vox = (actorPosition + (targetPosition - actorPosition) * maxRange / distance).toVoxel() + TileEngine::voxelTileCenter;
	}
	return vox;
}

/**
 * Queues the next waypoint segment for guided missiles (BA_LAUNCH).
 * @return True if the next waypoint state was pushed.
 */
bool ProjectileFlyBState::advanceMissileWaypoint(GroupRound* carrier)
{
	if (_action.type != BA_LAUNCH || _action.waypoints.size() <= 1 || !carrier || !carrier->projectile || carrier->impact != V_EMPTY)
	{
		return false;
	}

	_action.piercePower = carrier->projectile->getPiercePower();
	_origin = _action.waypoints.front();
	_action.waypoints.pop_front();
	_action.target = _action.waypoints.front();

	ProjectileFlyBState* nextWaypoint = new ProjectileFlyBState(_parent, _action, _origin, _range + carrier->projectile->getDistance());
	nextWaypoint->setOriginVoxel(carrier->projectile->getPosition(-1));

	if (_origin == _action.target)
	{
		nextWaypoint->targetFloor();
	}

	_parent->statePushNext(nextWaypoint);
	cleanupGroup();
	return true;
}

}
