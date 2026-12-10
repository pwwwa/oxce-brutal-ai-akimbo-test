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

			_action.actWeaponShotQnty = _weaponAct->getActionConf(BA_AKIMBOSHOT)->shots;
			_action.opWeaponShotQnty = _weaponOp->getActionConf(BA_AKIMBOSHOT)->shots;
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

	_baseTargetVoxel = _targetVoxel;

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
	++_action.autoShotCounter;
	double accuracyDivider = !_parent->getPanicHandled() ? 200.0 : 100.0;

	// Special handling for "spray" auto attack, get target positions from the action's waypoints, starting from the back
	Position partnerTargetVoxel = _baseTargetVoxel;

	if (_action.sprayTargeting && !_action.waypoints.empty())
	{
		auto popNextSprayVoxel = [&](BattleItem* gun) -> Position
		{
			if (_action.waypoints.empty())
			{
				return _baseTargetVoxel;
			}

			Position vox = _action.waypoints.back();
			_action.waypoints.pop_back();
			Position targetPosition = vox.toTile();
			int distanceSq = _action.actor->distance3dToPositionSq(targetPosition);
			if (gun && gun->getRules()->isOutOfRange(distanceSq))
			{
				Position actorPosition = _action.actor->getPosition();
				int maxRange = gun->getRules()->getMaxRange();
				int distance = (int)std::ceil(sqrt(float(distanceSq)));
				vox = (actorPosition + (targetPosition - actorPosition) * maxRange / distance).toVoxel() + TileEngine::voxelTileCenter;
			}
			return vox;
		};

		if (_action.type != BA_AKIMBOSHOT || _action.actWeaponCounter < _action.actWeaponShotQnty)
		{
			_targetVoxel = _baseTargetVoxel = popNextSprayVoxel(_action.type == BA_AKIMBOSHOT ? _weaponAct : _action.weapon);
		}
		if (_action.type == BA_AKIMBOSHOT && _action.opWeaponCounter < _action.opWeaponShotQnty)
		{
			partnerTargetVoxel = popNextSprayVoxel(_weaponOp);
			if (_action.actWeaponCounter >= _action.actWeaponShotQnty)
			{
				_targetVoxel = _baseTargetVoxel = partnerTargetVoxel;
			}
		}
		else
		{
			partnerTargetVoxel = _baseTargetVoxel;
		}

		_unit->lookAt(partnerTargetVoxel.toTile(), _unit->getTurretType() != -1);
		while (_unit->getStatus() == STATUS_TURNING)
		{
			_unit->turn(_unit->getTurretType() != -1);
		}
	}

	cleanupGroup();

	if (_action.type == BA_THROW)
	{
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
				// vanilla compatibility (throwing anything anywhere gives throwing exp)
				_unit->addThrowingExp();
			}
			_group.push_back(GroupRound{projectile, impact, _action, nullptr, false});
		}
		else
		{
			// unable to throw here
			delete projectile;
			_parent->getMap()->clearProjectiles();
			_action.result = "STR_UNABLE_TO_THROW_HERE";
			_action.clearTU();
			_parent->popState();
			return false;
		}
	}
	else if (_action.type == BA_AKIMBOSHOT)
	{
		BattleItem* ammoAct = _weaponAct ? _weaponAct->getAmmoForAction(_action.type, _unit->getFaction() != _parent->getSave()->getSide() ? nullptr : &_action.result) : nullptr;
		BattleItem* ammoOp = _weaponOp ? _weaponOp->getAmmoForAction(_action.type, _unit->getFaction() != _parent->getSave()->getSide() ? nullptr : &_action.result) : nullptr;

		const bool canAct = _weaponAct && ammoAct && ammoAct->getAmmoQuantity() > 0 && _action.actWeaponCounter < _action.actWeaponShotQnty;
		const bool canOp = _weaponOp && ammoOp && ammoOp->getAmmoQuantity() > 0 && _action.opWeaponCounter < _action.opWeaponShotQnty;

		if (!canAct && !canOp)
		{
			_action.actWeaponCounter = _action.actWeaponShotQnty;
			_action.opWeaponCounter = _action.opWeaponShotQnty;
			return false;
		}

		_action.weapon = _weaponAct;
		_ammo = ammoAct;
		BattleAction partnerAction = _action;
		partnerAction.weapon = _weaponOp;
		_ammoOp = ammoOp;

		if (canAct)
		{
			++_action.actWeaponCounter;
			spawnGunShot(_action, _ammo, _baseTargetVoxel, accuracyDivider, true, _group);
		}
		if (canOp)
		{
			++_action.opWeaponCounter;
			spawnGunShot(partnerAction, _ammoOp, partnerTargetVoxel, accuracyDivider, true, _group);
		}
	}
	else
	{
		if (_action.type != BA_LAUNCH && (!_ammo || _ammo->getAmmoQuantity() == 0))
		{
			return false;
		}
		spawnGunShot(_action, _ammo, _baseTargetVoxel, accuracyDivider, false, _group);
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

	// set the speed of the state think cycle to 16 ms (roughly one think cycle per frame)
	_parent->setStateInterval(1000 / 60);
	if (_action.type != BA_THROW)
	{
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
	{
		bool hasFloor = _action.actor->haveNoFloorBelow() == false;
		bool unitCanFly = _action.actor->getMovementType() == MT_FLY;

		if ((_action.type != BA_AKIMBOSHOT
				 ? (_action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) && _ammo && _ammo->getAmmoQuantity() != 0)
				 : (_action.actWeaponCounter < _action.actWeaponShotQnty || _action.opWeaponCounter < _action.opWeaponShotQnty)) &&
			!_action.actor->isOut() && (hasFloor || unitCanFly))
		{
			createNewProjectile();
			if (_action.cameraPosition.z != -1)
			{
				_parent->getMap()->getCamera()->setMapOffset(_action.cameraPosition);
				_parent->getMap()->invalidate();
			}
		}
		else
		{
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
		for (GroupRound& round : _group)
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
	{
		// stop autoshots and akimbo shots when battle auto-ends
		_action.autoShotCounter = 1000;
		_action.actWeaponCounter = 1000;
		_action.opWeaponCounter = 1000;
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
	int zd = (origin.z)-((action->target.z * 24 + offset) - target->getTerrainLevel(target->getUnit()));
	int weight = action->weapon->getTotalWeight();
	double maxDistance = (getMaxThrowDistance(weight, action->actor->getBaseStats()->strength, zd) + 8) / 16.0;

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
 * Create projectile routine
 * @param gunAction current Battle Action.
 * @param gunAmmo ammo from current weapon.
 * @param aimVoxel ref to aiming position.
 * @param accuracyDivider accuracy divider (2x if unit is panicked).
 * @param useCustomOrigin shoud origin could be modified (akimbo left-right hand shift).
 * @param out projectile struct.
 * @return true if projectile is spawned
 */
bool ProjectileFlyBState::spawnGunShot(BattleAction &gunAction, BattleItem *gunAmmo, const Position &aimVoxel, double accuracyDivider, bool useCustomOrigin, std::vector<GroupRound> &out)
{
	if (useCustomOrigin)
	{
		gunAction.relativeOrigin = (gunAction.weapon == _unit->getLeftHandWeapon()) ? BattleActionOrigin::LEFT : BattleActionOrigin::RIGHT;
	}
	Projectile* proj = new Projectile(_parent->getMod(), _parent->getSave(), gunAction, _origin, aimVoxel, gunAmmo);
	auto attack = BattleActionAttack::GetAferShoot(gunAction, gunAmmo);

	int impact = V_EMPTY;
	if (gunAction.weapon->getArcingShot(gunAction.type))
	{
		impact = proj->calculateThrow(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider);
	}
	else if (_originVoxel != TileEngine::invalid)
	{
		impact = proj->calculateTrajectory(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider, _originVoxel, false);
	}
	else
	{
		impact = proj->calculateTrajectory(BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / accuracyDivider);
	}


	if (aimVoxel == TileEngine::invalid.toVoxel() || (impact == V_EMPTY && gunAction.type != BA_LAUNCH) || (gunAction.weapon->getArcingShot(gunAction.type) && impact == V_OUTOFBOUNDS))
	{
		delete proj;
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

	out.push_back(GroupRound{proj, impact, gunAction, gunAmmo, false});
	if (gunAmmo && gunAmmo->getRules()->getShotgunPellets() != 0)
	{
		traceGunPellets(gunAction, gunAmmo, aimVoxel, out);
	}
	return true;
}

/**
 * Shotgun pellets creating routine
 * @param gunAction current Battle Action.
 * @param gunAmmo ammo from current weapon.
 * @param aimVoxel ref to aiming position.
 * @param out projectile struct.
 */
void ProjectileFlyBState::traceGunPellets(BattleAction &gunAction, BattleItem *gunAmmo, const Position &aimVoxel, std::vector<GroupRound> &out)
{
	if (!gunAmmo)
		return;
	const int pellets = gunAmmo->getRules()->getShotgunPellets();
	if (pellets <= 1)
		return;

	auto attack = BattleActionAttack::GetAferShoot(gunAction, gunAmmo);
	const int behaviorType = gunAmmo->getRules()->getShotgunBehaviorType();
	const int spread = gunAmmo->getRules()->getShotgunSpread();
	const int choke = gunAction.weapon->getRules()->getShotgunChoke();

	Position target = aimVoxel;
	if (behaviorType == 1 && !out.empty())
	{
		const Position leadImpact = out.back().projectile->getPosition(-2);
		if (leadImpact != _parent->getSave()->getTileEngine()->getOriginVoxel(gunAction, _parent->getSave()->getTile(_origin)))
		{
			target = leadImpact;
		}
	}

	for (int i = 1; i < pellets; ++i)
	{
		Projectile* proj = new Projectile(_parent->getMod(), _parent->getSave(), gunAction, _origin, target, gunAmmo);
		int impact = V_EMPTY;
		if (behaviorType == 1)
		{
			impact = proj->calculateTrajectory(std::max(0.0, (1.0 - spread / 100.0) * choke / 100.0));
		}
		else
		{
			impact = proj->calculateTrajectory(std::max(0.0, (BattleUnit::getFiringAccuracy(attack, _parent->getMod()) / 100.0) - i * 5.0 * spread / 100.0));
		}
		if (impact == V_EMPTY)
		{
			delete proj;
			continue;
		}
		out.push_back(GroupRound{proj, impact, gunAction, gunAmmo, false});
	}
}
// 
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
 * Projectile landing(finishing fly) routine
 * @param round Projectile structure
*/
void ProjectileFlyBState::landGroupRound(GroupRound &round)
{
	round.landed = true;
	if (round.impact == V_OUTOFBOUNDS || !round.projectile)
		return;

	auto attack = BattleActionAttack::GetAferShoot(round.action, round.ammo);
	const int offset = (round.ammo->getRules()->getExplosionRadius(attack) != 0 && round.impact != V_UNIT) ? -2 : 0;
	const Position at = round.projectile->getPosition(offset);

	if (round.impact == V_UNIT)
	{
		projectileHitUnit(_parent, round.action, round.ammo, at);
	}

	const int power = round.action.weapon->getRules()->getIgnoreAmmoPower()
					? round.action.weapon->getRules()->getPowerBonus(attack) - round.action.weapon->getRules()->getPowerRangeReduction(round.projectile->getDistance())
					: round.ammo->getRules()->getPowerBonus(attack) - round.ammo->getRules()->getPowerRangeReduction(round.projectile->getDistance());

	_parent->getMap()->getExplosions()->push_back(new Explosion( at,
																 round.ammo->getRules()->getDamageType()->isDirect() ? round.ammo->getRules()->getHitAnimation() : 0,
																 0,
																 round.ammo->getRules()->getExplosionRadius(attack),
																 false,
																 round.ammo->getRules()->getHitAnimationFrames()));

	if (round.ammo->getRules()->getExplosionRadius(attack))
	{
		_parent->getTileEngine()->explode(attack, at, power, round.ammo->getRules()->getDamageType(), round.ammo->getRules()->getExplosionRadius(attack));
	}
	else
	{
		_parent->getSave()->getTileEngine()->hit(attack, at, power, round.ammo->getRules()->getDamageType());
		_parent->playSound(round.ammo->getRules()->getHitSound(), at);
	}
	_groupHits = true;
}

/**
 * Projectile group finalizing 'n' handling
 * @param carrier Main projectile
*/ 
void ProjectileFlyBState::endGroup(GroupRound *carrier)
{
	auto noMoreShotsToShoot = [this]()
	{
		return _action.type != BA_AKIMBOSHOT
				   ? (!_action.weapon->haveNextShotsForAction(_action.type, _action.autoShotCounter) || !_action.weapon->getAmmoForAction(_action.type))
				   : (_action.actWeaponCounter >= _action.actWeaponShotQnty && _action.opWeaponCounter >= _action.opWeaponShotQnty);
	};

	if (_action.type == BA_THROW && carrier && carrier->projectile)
	{
		_parent->getMap()->resetCameraSmoothing();
		Position pos = carrier->projectile->getPosition(Projectile::ItemDropVoxelOffset).toTile();
		if (pos.y > _parent->getSave()->getMapSizeY())
			pos.y--;
		if (pos.x > _parent->getSave()->getMapSizeX())
			pos.x--;

		_parent->getMod()->getSoundByDepth(_parent->getDepth(), Mod::ITEM_DROP)->play(-1, _parent->getMap()->getSoundAngle(pos));
		const RuleItem* ruleItem = _action.weapon->getRules();
		if (_action.weapon->fuseThrowEvent())
		{
			if (ruleItem->getBattleType() == BT_GRENADE || ruleItem->getBattleType() == BT_PROXIMITYGRENADE)
			{
				auto attack = BattleActionAttack::GetAferShoot(_action, nullptr);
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
				auto attack = BattleActionAttack::GetAferShoot(_action, nullptr);
				_parent->getTileEngine()->setDangerZone(pos, ruleItem->getExplosionRadius(attack), _action.actor);
			}
		}
		cleanupGroup();
		_parent->getMap()->clearProjectiles();
		return;
	}

	if (_action.type == BA_LAUNCH && _action.waypoints.size() > 1 && carrier && carrier->projectile && carrier->impact == V_EMPTY)
	{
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
		_parent->getMap()->clearProjectiles();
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

	if (carrier && carrier->projectile)
	{
		auto attack = BattleActionAttack::GetAferShoot(carrier->action, carrier->ammo);
		const int offset = (carrier->ammo->getRules()->getExplosionRadius(attack) != 0 && carrier->impact != V_UNIT) ? -2 : 0;
		const Position at = carrier->projectile->getPosition(offset);

		_parent->statePushFront(new ExplosionBState(_parent,
													carrier->projectile->getLastPositions(offset),
													attack,
													0,
													noMoreShotsToShoot(),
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
			_parent->checkForCasualties(_ammo ? _ammo->getRules()->getDamageType() : nullptr, attack);
			_parent->getSave()->reviveUnconsciousUnits(true);
			_parent->convertInfected();

			if (Tile* t = _parent->getSave()->getTileEngine()->checkForTerrainExplosions())
			{
				_parent->statePushBack(new ExplosionBState(_parent, t->getPosition().toVoxel() + Position(8, 8, 0), BattleActionAttack{BA_NONE, _unit}, t, false, 0, 0));
			}
		}
		if (noMoreShotsToShoot())
		{
			_unit->aim(false);
		}
	}

	_unit->nerfXP();

	// Pass rest projectiles without hitting to Map for finishing at background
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
	_parent->getMap()->clearProjectiles();
}

// Clear Projectile group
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

// Projectile fly proccessing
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
			{
				round.impact = (_action.type == BA_LAUNCH && _action.waypoints.size() > 1)
							 ? V_EMPTY
							 : (round.projectile->getPiercePower() > 0)
								   ? V_OUTOFBOUNDS
								   : _parent->getTileEngine()->voxelCheck(round.projectile->getPosition(), _unit);
			}
			if (round.ammo && round.ammo->getRules()->getMaxRangeEvent())
			{
				if (round.ammo->getRules()->isOutOfRange(_action.actor->distance3dToPositionSq(round.projectile->getPosition().toTile())) ||
					(_action.type == BA_LAUNCH && _action.waypoints.size() == 1 &&
					 _action.actor->distance3dToPositionSq(round.projectile->getPosition().toTile()) > _action.actor->distance3dToPositionSq(_action.target)))
				{
					switch (round.ammo->getRules()->getMaxRangeEvent())
					{
						case 1:	round.impact = V_EMPTY;	break;
						case 2:	round.impact = V_OUTOFBOUNDS;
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
		return false;

	GroupRound* carrier = nullptr;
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
			landGroupRound(*round);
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

}
