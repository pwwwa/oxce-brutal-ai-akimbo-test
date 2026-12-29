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
#include "../Engine/InteractiveSurface.h"
#include "../Engine/Options.h"
#include "../Engine/Collections.h"
#include "../Mod/MapData.h"
#include "Position.h"
#include "Particle.h"
#include <vector>

namespace OpenXcom
{

class SavedBattleGame;
class Surface;
class SurfaceSet;
class BattleUnit;
class Projectile;
class Explosion;
class BattlescapeMessage;
class Camera;
class Timer;
class Text;
class Tile;
class UnitSprite;

enum CursorType { CT_NONE, CT_NORMAL, CT_AIM, CT_PSI, CT_WAYPOINT, CT_THROW };
enum TilePart : int;

/**
 * Helper class that returns all important data about the unit movement
 */
struct UnitWalkingOffset
{
	Position ScreenOffset;
	int NormalizedMovePhase;
	int TerrainLevelOffset;
};

/**
 * Interactive map of the battlescape.
 */
class Map : public InteractiveSurface
{
  private:
	std::vector<Uint8> _flashTileMap{}; // pWWWa: explosion & projectile flash tilemap "array"

	struct FloaterShadow
	{
		const BattleUnit* caster;
		Position shadowVoxel; // Smooth ellipse для плавного эллипса на полу
		Position casterTile;  // Unit shadow caster tile тайл летуна (для быстрой проверки юнитов)
		int groundTileZ;      // Shade z-level
		int shadeBoost;
		int radiusVoxels;
	};

	std::vector<FloaterShadow> _floaterShadows;
	/// Renders elliptical unit shadows onto the specified tile surface.
	void drawTileShadow(Surface* surface, const Tile* tile, const Position& mapPosition, const Position& screenPosition);
	bool _thisTileVisible;
	static const int SCROLL_INTERVAL = 15;
	static const int FADE_INTERVAL = 23;
	static const int NIGHT_VISION_SHADE = 4;
	static const int NIGHT_VISION_MAX_SHADE = 8;
	static const int BULLET_SPRITES = 35;
	Timer *_scrollMouseTimer, *_scrollKeyTimer, *_obstacleTimer;
	Timer *_fadeTimer;
	int _fadeShade;
	bool _nightVisionOn;
	int _debugVisionMode;
	int _nvColor;
	Game *_game;
	SavedBattleGame *_save;
	bool _isTFTD;
	Surface *_arrow, *_altArrow, *_scanArrow;
	Surface *_stunIndicator, *_woundIndicator, *_burnIndicator, *_shockIndicator;
	bool _anyIndicator, _isAltPressed, _isCtrlPressed;
	int _spriteWidth, _spriteHeight;
	int _selectorX, _selectorY;
	int _mouseX, _mouseY;
	CursorType _cursorType;
	int _cursorSize;
	int _cacheActiveWeaponUfopediaArticleUnlocked; // -1 = unknown, 0 = locked, 1 = unlocked
	bool _cacheIsCtrlPressed;
	bool _cacheIsKneeled = false;
	bool _cacheTargetSelf = false;
	Position _cacheCursorPosition;
	int _cacheHasLOS; // -1 = unknown, 0 = no LOS, 1 = has LOS
	int _cacheAccuracy; // -1 = unknown
	int _cacheAccuracyTextColor = -1;
	int _animFrame;
	bool _followProjectile;
	bool _projectileInFOV;
	std::vector<Projectile*> _projectiles {};
	std::vector<Projectile*> _strays {};
	Uint32 _strayTick = 0;
	Uint32 _explosionTick = 0;
	/// Updates off-map stray projectiles flying in the background.
	void moveStrays();
	/// Animate explosions animation(transfered from ExplosionBState::think())
	void animateExplosions();
	std::list<Explosion *> _explosions;
	std::vector<std::vector<Particle>> _vaporParticlesInit;
	std::vector<std::vector<Particle>> _vaporParticles;
	bool _explosionInFOV, _launch;
	BattlescapeMessage *_message;
	Camera *_camera;
	int _visibleMapHeight;
	std::vector<Position> _waypoints;
	bool _unitDying, _smoothCamera, _smoothingEngaged, _flashScreen;
	int _bgColor;
	bool _previewSettingArrows, _previewSettingTu, _previewSettingEnergy;
	Text *_txtAccuracy;
	SurfaceSet *_projectileSet;
	// Zoom-zoom
	int _viewWidth = 0;
	int _viewHeight = 0;
	Surface* _zoomSurface = nullptr;

	void drawUnit(UnitSprite &unitSprite, Tile *unitTile, Tile *currTile, Position tileScreenPosition, bool topLayer, BattleUnit* movingUnit = nullptr);
	void drawTerrain(Surface *surface);
	int getTerrainLevel(const Position& pos, int size) const;
	int getWallShade(TilePart part, Tile* tileFrot);
	int _iconHeight, _iconWidth, _messageColor;
	int _hostileBarColor, _neutralBarColor, _borderBarColor;
	const std::vector<Uint8> *_transparencies;
	bool _showObstacles;
	bool _showInfoOnCursor;
	int _oxceFOWColor;

	bool _rtBoxVisible = false;
	int _rtBoxX1 = 0, _rtBoxY1 = 0, _rtBoxX2 = 0, _rtBoxY2 = 0;
	std::vector<Position> _rtDrawnTiles;
	Surface* _rtGroupDigits[10] = {};
	/// Returns the real-time selection or group marker index for a unit.
	int rtSelectionMarker(const BattleUnit* unit) const;

	// unit group moveing marker
	Surface* _rtMarker = nullptr;
	/// Lazily creates and returns the semi-transparent diamond marker surface used to highlight target tiles during real - time group movement formation.
	Surface* rtGetMarker();

	// Unit silhoette
	std::vector<Uint16> _unitIdBuffer;
	int _unitIdW = 0;
	int _unitIdH = 0;
	void clearUnitIdMask(SurfaceRaw<const Uint8> sprite, int x, int y, bool half = false);
	void drawOccludedSilhouettes(Surface* surface);

  public:
	/// Creates a new map at the specified position and size.
	Map(Game* game, int width, int height, int x, int y, int visibleMapHeight);
	/// Cleans up the map.
	~Map();
	/// Initializes the map.
	void init();
	/// Handles timers.
	void think() override;
	/// Draws the surface.
	void draw() override;
	void refreshAIProgress(int progress);
	/// Sets the palette.
	void setPalette(const SDL_Color *colors, int firstcolor = 0, int ncolors = 256) override;
	void refreshHiddenMovementBackground();
	/// Special handling for mouse press.
	void mousePress(Action *action, State *state) override;
	/// Special handling for mouse release.
	void mouseRelease(Action *action, State *state) override;
	/// Special handling for mouse over
	void mouseOver(Action *action, State *state) override;
	/// Special handling for key presses.
	void keyboardPress(Action *action, State *state) override;
	/// Special handling for key releases.
	void keyboardRelease(Action *action, State *state) override;
	/// Rotates the tile frames 0-7
	void animate(bool redraw);
	/// Sets the battlescape selector position relative to mouse position.
	void setSelectorPosition(int mx, int my);
	/// Gets the currently selected position.
	void getSelectorPosition(Position *pos) const;
	/// Calculates the offset of a soldier, when it is walking in the middle of 2 tiles.
	UnitWalkingOffset calculateWalkingOffset(const BattleUnit *unit) const;
	/// Sets the 3D cursor type.
	void setCursorType(CursorType type, int size = 1);
	/// Gets the 3D cursor type.
	CursorType getCursorType() const;

	/// Sets active projectiles.
	void setProjectiles(std::vector<Projectile*> projectiles);
	/// Clears active projectiles.
	void clearProjectiles() { _projectiles.clear(); }
	/// Gets lead projectile (for compatibility with BattlescapeState).
	Projectile *getProjectile() const { return _projectiles.empty() ? nullptr : _projectiles.front(); }

	/// Sets follow projectile flag.
	void setFollowProjectile(bool followProjectile) { _followProjectile = followProjectile; }
	/// Gets follow projectile flag.
	bool getFollowProjectile() const { return _followProjectile; }
	/// Hands off-map Shotgun pellets over to fly out on their own while the next turn or shot goes on.
	void addStrays(std::vector<Projectile*> &strays);
	/// Gets alt pressed flag.
	bool isAltPressed() const { return _isAltPressed; }
	/// Gets ctrl pressed flag.
	bool isCtrlPressed() const { return _isCtrlPressed; }
	/// Add new vapor particle.
	void addVaporParticle(Position pos, Particle particle);
	/// Get all vapor for tile.
	Collections::Range<const Particle*> getVaporParticle(const Tile* tile, int topLayer) const;
	/// Gets explosion set.
	std::list<Explosion*> *getExplosions();

	/// Gets the pointer to the camera.
	Camera *getCamera();
	/// Mouse-scrolls the camera.
	void scrollMouse();
	/// Keyboard-scrolls the camera.
	void scrollKey();
	/// fades in/out
	void fadeShade();
	/// Get waypoints vector.
	std::vector<Position> *getWaypoints();
	/// Set mouse-buttons' pressed state.
	void setButtonsPressed(Uint8 button, bool pressed);
	/// Sets the unitDying flag.
	void setUnitDying(bool flag);
	/// Refreshes the battlescape selector after scrolling.
	void refreshSelectorPosition();
	/// Special handling for updating map height.
	void setHeight(int height) override;
	/// Special handling for updating map width.
	void setWidth(int width) override;
	/// Get the vertical position of the hidden movement screen.
	int getMessageY() const;
	/// Get the icon height.
	int getIconHeight() const;
	/// Get the icon width.
	int getIconWidth() const;

	/// Sets virtual resolution of the map viewport (for independent map zoom).
	void setViewResolution(int viewW, int viewH, bool reset = false);
	int getViewWidth() const { return _viewWidth > 0 ? _viewWidth : getWidth(); }
	int getViewHeight() const { return _viewHeight > 0 ? _viewHeight : getHeight(); }
	int getVisibleMapHeight() const { return (_visibleMapHeight * getViewHeight()) / std::max(1, getHeight()); }
	int getViewIconHeight() const { return (_iconHeight * getViewHeight()) / std::max(1, getHeight()); }
	int getViewIconWidth() const { return (_iconWidth * getViewWidth()) / std::max(1, getWidth()); }
	double getZoomX() const { return (double)getWidth() / std::max(1, getViewWidth()); }
	double getZoomY() const { return (double)getHeight() / std::max(1, getViewHeight()); }

	/// Convert a map position to a sound angle.
	int getSoundAngle(const Position& pos) const;
	/// Reset the camera smoothing bool.
	void resetCameraSmoothing();
	/// Set whether the screen should "flash" or not.
	void setBlastFlash(bool flash);
	/// Check if the screen is flashing this.
	bool getBlastFlash() const;
	/// Modify shade for fading
	int reShade(Tile *tile) const;
	int reShadeMinimap(int maxShade) const;
	/// toggle the night-vision mode
	void enableNightVision();
	void toggleNightVision();
	void toggleDebugVisionMode();
	void persistToggles();
	/// Resets obstacle markers.
	void resetObstacles();
	/// Enables obstacle markers.
	void enableObstacles();
	/// Disables obstacle markers.
	void disableObstacles();

	/// Sets or hides the selection box drawn on the map.
	void setRtSelectionBox(bool visible, int x1 = 0, int y1 = 0, int x2 = 0, int y2 = 0);
	/// Sets the tiles drawn for a group move (empty to clear).
	void setRtDrawnTiles(const std::vector<Position>& tiles);
	/// Gets the screen position of a unit's center.
	bool getUnitScreenCenter(const BattleUnit* unit, int& x, int& y) const;
};

}
