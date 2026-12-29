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
#include "Map.h"
#include "Camera.h"
#include "UnitSprite.h"
#include "ItemSprite.h"
#include "Pathfinding.h"
#include "TileEngine.h"
#include "Projectile.h"
#include "Explosion.h"
#include "BattlescapeState.h"
#include "Particle.h"
#include "../Mod/Mod.h"
#include "../Engine/Action.h"
#include "../Engine/SurfaceSet.h"
#include "../Engine/Timer.h"
#include "../Engine/Language.h"
#include "../Engine/Palette.h"
#include "../Engine/Game.h"
#include "../Engine/Screen.h"
#include "../Engine/ShaderDraw.h"
#include "../Engine/ShaderMove.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "../Savegame/BattleItem.h"
#include "../Ufopaedia/Ufopaedia.h"
#include "../Mod/RuleItem.h"
#include "../Mod/RuleInterface.h"
#include "../Mod/MapDataSet.h"
#include "../Mod/MapData.h"
#include "../Mod/Armor.h"
#include "../Mod/RuleEnviroEffects.h"
#include "BattlescapeMessage.h"
#include "../Savegame/SavedGame.h"
#include "../Interface/NumberText.h"
#include "../Interface/Text.h"
#include "../fmath.h"
#include <climits>


/*
  1) Map origin is top corner.
  2) X axis goes downright. (width of the map)
  3) Y axis goes downleft. (length of the map
  4) Z axis goes up (height of the map)

           0,0
            /\
           /  \
        y+ \  / x+
            \/

  Compass directions

         W  /\  N
           /  \
           \  /
         S  \/  E

  Unit directions

         6  /\  0
           /  \
           \  /
         4  \/  2

  Big units parts

            /\
           /0 \
          /\  /\
         /2 \/1 \
         \  /\  /
          \/3 \/
           \  /
            \/
 */

namespace OpenXcom
{

/**
 * Sets up a map with the specified size and position.
 * @param game Pointer to the core game.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param x X position in pixels.
 * @param y Y position in pixels.
 * @param visibleMapHeight Current visible map height.
 */
Map::Map(Game *game, int width, int height, int x, int y, int visibleMapHeight) : InteractiveSurface(width, height, x, y),
	_game(game), _isTFTD(false), _arrow(0), _altArrow(0), _scanArrow(0), _anyIndicator(false), _isAltPressed(false), _isCtrlPressed(false),
	_selectorX(0), _selectorY(0), _mouseX(0), _mouseY(0), _cursorType(CT_NORMAL), _cursorSize(1), _animFrame(0),
	_followProjectile(true), _projectileInFOV(false), _explosionInFOV(false), _launch(false), _visibleMapHeight(visibleMapHeight),
	_unitDying(false), _smoothingEngaged(false), _flashScreen(false), _bgColor(15), _projectileSet(0), _showObstacles(false), _showInfoOnCursor(false),
	_viewWidth(width), _viewHeight(height), _zoomSurface(nullptr)
{
	// TODO: extract to a better place later
	for (const auto& pair : Options::mods)
	{
		if (pair.second)
		{
			if (pair.first == "xcom2")
			{
				_isTFTD = true;
				break;
			}
		}
	}

	_oxceFOWColor = Options::oxceFOWColor == 1 && _isTFTD ? 13 : Options::oxceFOWColor; // pWWWa: 1 is default and unified, which defines "silver gray" color for UFO and TFTD 
	_iconHeight = _game->getMod()->getInterface("battlescape")->getElement("icons")->h;
	_iconWidth = _game->getMod()->getInterface("battlescape")->getElement("icons")->w;
	_messageColor = _game->getMod()->getInterface("battlescape")->getElement("messageWindows")->color;

	auto* itf = _game->getMod()->getInterface("battlescape")->getElement("thinkingProgressBar");
	_hostileBarColor = itf->color;
	_neutralBarColor = itf->color2;
	_borderBarColor = itf->border;

	PathPreview previewSetting = Options::battleNewPreviewPath;
	_smoothCamera = Options::battleSmoothCamera;
	if (Options::traceAI)
	{
		// turn everything on because we want to see the markers.
		previewSetting = PATH_ARROW_TU;
	}
	_previewSettingArrows = previewSetting & PATH_ARROWS;
	_previewSettingTu     = previewSetting & PATH_TU_COST;
	_previewSettingEnergy = previewSetting & PATH_ENERGY_COST;

	_save = _game->getSavedGame()->getSavedBattle();
	if ((int)(_game->getMod()->getLUTs()->size()) > _save->getDepth())
	{
		_transparencies = &_game->getMod()->getLUTs()->at(_save->getDepth());
	}
	else
	{
		const static std::vector<Uint8> dummy;
		_transparencies = &dummy;
	}

	_spriteWidth = _game->getMod()->getSurfaceSet("BLANKS.PCK")->getFrame(0)->getWidth();
	_spriteHeight = _game->getMod()->getSurfaceSet("BLANKS.PCK")->getFrame(0)->getHeight();
	_message = new BattlescapeMessage(320, (visibleMapHeight < 200)? visibleMapHeight : 200, 0, 0);
	_message->setX(_game->getScreen()->getDX());
	_message->setY((visibleMapHeight - _message->getHeight()) / 2);
	_message->setTextColor(_messageColor);
	_camera = new Camera(_spriteWidth, _spriteHeight, _save->getMapSizeX(), _save->getMapSizeY(), _save->getMapSizeZ(), this, visibleMapHeight);
	_scrollMouseTimer = new Timer(SCROLL_INTERVAL);
	_scrollMouseTimer->onTimer((SurfaceHandler)&Map::scrollMouse);
	_scrollKeyTimer = new Timer(SCROLL_INTERVAL);
	_scrollKeyTimer->onTimer((SurfaceHandler)&Map::scrollKey);
	_camera->setScrollTimer(_scrollMouseTimer, _scrollKeyTimer);
	_obstacleTimer = new Timer(2500);
	_obstacleTimer->stop();
	_obstacleTimer->onTimer((SurfaceHandler)&Map::disableObstacles);

	_showInfoOnCursor = (Options::oxceShowAccuracyOnCrosshair == 1 && Options::battleUFOExtenderAccuracy) || Options::oxceShowAccuracyOnCrosshair == 2;
	_txtAccuracy = new Text(44, 18, 0, 0);
	_txtAccuracy->setSmall();
	_txtAccuracy->setPalette(_game->getScreen()->getPalette());
	_txtAccuracy->setHighContrast(true);
	_txtAccuracy->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_cacheActiveWeaponUfopediaArticleUnlocked = -1;
	_cacheIsCtrlPressed = false;
	_cacheCursorPosition = TileEngine::invalid;
	_cacheHasLOS = -1;
	_cacheAccuracy = -1;

	_thisTileVisible = false;
	_nightVisionOn = false;
	if (Options::oxceToggleNightVisionType == 2)
	{
		// persisted per campaign
		_nightVisionOn = _game->getSavedGame()->getToggleNightVision();
	}
	else if (Options::oxceToggleNightVisionType == 1)
	{
		// persisted per battle
		_nightVisionOn = _save->getToggleNightVision();
	}

	_debugVisionMode = 0;
	if (Options::oxceToggleBrightnessType == 2)
	{
		// persisted per campaign
		_debugVisionMode = _game->getSavedGame()->getToggleBrightness();
	}
	else if (Options::oxceToggleBrightnessType == 1)
	{
		// persisted per battle
		_debugVisionMode = _save->getToggleBrightness();
	}

	_save->setToggleNightVisionTemp(false);
	_save->setToggleNightVisionColorTemp(0);
	_save->setToggleBrightnessTemp(_debugVisionMode);

	_fadeShade = 16;
	_nvColor = 0;
	_fadeTimer = new Timer(FADE_INTERVAL);
	_fadeTimer->onTimer((SurfaceHandler)&Map::fadeShade);
	_fadeTimer->start();

	auto* enviro = _save->getEnviroEffects();
	if (enviro)
	{
		_bgColor = enviro->getMapBackgroundColor();
	}

	_stunIndicator = _game->getMod()->getSurface("FloorStunIndicator", false);
	_woundIndicator = _game->getMod()->getSurface("FloorWoundIndicator", false);
	_burnIndicator = _game->getMod()->getSurface("FloorBurnIndicator", false);
	_shockIndicator = _game->getMod()->getSurface("FloorShockIndicator", false);
	_anyIndicator = _stunIndicator || _woundIndicator || _burnIndicator || _shockIndicator;

	if (enviro)
	{
		if (!enviro->getMapShockIndicator().empty())
		{
			_shockIndicator = _game->getMod()->getSurface(enviro->getMapShockIndicator(), false);
		}
	}

	_vaporParticlesInit.resize(_camera->getMapSizeY() * _camera->getMapSizeX());
	_vaporParticles.resize(_camera->getMapSizeY() * _camera->getMapSizeX());
}

/**
 * Deletes the map.
 */
Map::~Map()
{
	delete _scrollMouseTimer;
	delete _scrollKeyTimer;
	delete _fadeTimer;
	delete _obstacleTimer;
	delete _arrow;
	delete _message;
	delete _camera;
	delete _txtAccuracy;
	delete _rtMarker;

	if (_game && _game->getScreen())
	{
		_game->getScreen()->setMapSurface(nullptr);
	}
	delete _zoomSurface;

	for (Projectile* stray : _strays)
	{
		delete stray;
	}

	for (int d = 0; d < 10; ++d)
	{
		delete _rtGroupDigits[d];
	}
}

/**
 * Initializes the map.
 */
void Map::init()
{
	// load the tiny arrow into a surface
	int f = Palette::blockOffset(1); // yellow
	int b = 15; // black
	int pixels[81] = {0, 0, b, b, b, b, b, 0, 0,
					  0, 0, b, f, f, f, b, 0, 0,
					  0, 0, b, f, f, f, b, 0, 0,
					  b, b, b, f, f, f, b, b, b,
					  b, f, f, f, f, f, f, f, b,
					  0, b, f, f, f, f, f, b, 0,
					  0, 0, b, f, f, f, b, 0, 0,
					  0, 0, 0, b, f, b, 0, 0, 0,
					  0, 0, 0, 0, b, 0, 0, 0, 0 };

		_arrow = new Surface(9, 9);
		_arrow->setPalette(this->getPalette());
		_arrow->lock();
	for (int y = 0; y < 9;++y)
			for (int x = 0; x < 9; ++x)
			_arrow->setPixel(x, y, pixels[x+(y*9)]);
		_arrow->unlock();

	// pWWWa: unhardcode arrow images for unit selection and for scanner spotting
	_altArrow = _game->getMod()->getSurface("arrow", false) ? _game->getMod()->getSurface("arrow", false) : _arrow;
	_scanArrow = _game->getMod()->getSurface("scanArrow", false) ? _game->getMod()->getSurface("scanArrow", false) : _arrow;

	static const char* const groupDigitGlyphs[10][5] =
		{
			{"lll", "l.l", "l.l", "l.l", "lll"}, // 0 (group 10)
			{".l.", "ll.", ".l.", ".l.", "lll"}, // 1
			{"lll", "..l", "lll", "l..", "lll"}, // 2
			{"lll", "..l", ".ll", "..l", "lll"}, // 3
			{"l.l", "l.l", "lll", "..l", "..l"}, // 4
			{"lll", "l..", "lll", "..l", "lll"}, // 5
			{"lll", "l..", "lll", "l.l", "lll"}, // 6
			{"lll", "..l", "..l", ".l.", ".l."}, // 7
			{"lll", "l.l", "lll", "l.l", "lll"}, // 8
			{"lll", "l.l", "lll", "..l", "lll"}, // 9
		};
	for (int d = 0; d < 10; ++d)
	{
		_rtGroupDigits[d] = new Surface(5, 7);
		_rtGroupDigits[d]->setPalette(this->getPalette());
		_rtGroupDigits[d]->lock();
		for (int y = 0; y < 7; ++y)
		{
			for (int x = 0; x < 5; ++x)
			{
				bool lit = false;
				for (int dy = -1; dy <= 1 && !lit; ++dy)
				{
					for (int dx = -1; dx <= 1 && !lit; ++dx)
					{
						int gx = x - 1 + dx, gy = y - 1 + dy;
						if (gx >= 0 && gx < 3 && gy >= 0 && gy < 5 && groupDigitGlyphs[d][gy][gx] == 'l')
							lit = true;
					}
				}
				if (lit)
					_rtGroupDigits[d]->setPixel(x, y, b);
			}
		}
		for (int gy = 0; gy < 5; ++gy)
		{
			for (int gx = 0; gx < 3; ++gx)
			{
				if (groupDigitGlyphs[d][gy][gx] == 'l')
					_rtGroupDigits[d]->setPixel(gx + 1, gy + 1, f);
			}
		}
		_rtGroupDigits[d]->unlock();
	}

	_projectiles.clear();
	if (_save->getDepth() == 0)
	{
		_projectileSet = _game->getMod()->getSurfaceSet("Projectiles");
	}
	else
	{
		_projectileSet = _game->getMod()->getSurfaceSet("UnderwaterProjectiles");
	}

	//_shadeTileMap.assign(_save->getMapSizeXYZ(), 0);
	_flashTileMap.assign(_save->getMapSizeXYZ(), 0);

	if (Mod::DESYNC_TILE_ANIMATION)
	{ // pWWWa: desync tile animation
		int mapSize = _save->getMapSizeXYZ();
		for (int i = 0; i < mapSize; ++i)
		{
			Tile* tile = _save->getTile(i);
			if (tile)
			{
				int startOffset = i % 8;
				for (int step = 0; step < startOffset; ++step)
				{
					tile->animate();
				}
			}
		}
	}
}

/**
 * Keeps the animation timers running.
 */
void Map::think()
{
	_scrollMouseTimer->think(0, this);
	_scrollKeyTimer->think(0, this);
	_fadeTimer->think(0, this);
	_obstacleTimer->think(0, this);
	animateExplosions();
}

/**
 * Draws the whole map, part by part.
 */
void Map::draw()
{
	if (!_strays.empty())
	{
		moveStrays();
		if (!_strays.empty())
		{
			_redraw = true;
		}
	}

	if (!_redraw)
	{
		return;
	}

	// normally we'd call for a Surface::draw();
	// but we don't want to clear the background with colour 0, which is transparent (aka black)
	// we use colour 15 because that actually corresponds to the colour we DO want in all variations of the xcom and tftd palettes.
	// Note: un-hardcoded the color from 15 to ruleset value, default 15
	_redraw = false;


	if (_zoomSurface)
	{
		// pWWWa: Set unique color marker RGB (1,0,1) on 253 index for map background dif and black color of UI (15 index) for OpenGL (32 bit). TODO: redux to 0 index ?
		SDL_Color marker = {1, 0, 1, 0};
		SDL_SetColors(this->getSurface(), &marker, 253, 1);

		ShaderDrawFunc(
			[](Uint8& dest, Uint8 color)
			{
				dest = color;
			},
			ShaderSurface(this),
			ShaderScalar<Uint8>(253));
		_game->getScreen()->setMapSurface(_zoomSurface->getSurface());
	}
	else
	{
		_game->getScreen()->setMapSurface(nullptr);
	}

	Surface* targetSurface = _zoomSurface ? _zoomSurface : this;
	ShaderDrawFunc(
		[](Uint8& dest, Uint8 color)
		{
			dest = color;
		},
		ShaderSurface(targetSurface),
		ShaderScalar<Uint8>(Palette::blockOffset(0) + _bgColor));

	Tile *t;

	_projectileInFOV = _save->getDebugMode();
	auto checkBulletFOV = [&](const Projectile* p)
	{
		if (!p)
			return;

		Position tilePos(p->getPosition(0).toTile());
		if (tilePos.z >= _save->getMapSizeZ())
		{ // pwWWa: clamp Z coord to prevent camera junp over the map during barabola projectile journey
			tilePos.z = _save->getMapSizeZ() - 1;
		}

		Tile* pt = _save->getTile(tilePos); //_save->getTile(p->getPosition(0).toTile());
		if (_save->getSide() == FACTION_PLAYER || (pt && pt->getVisible()))
		{
			_projectileInFOV = true;
		}
	};

	for (const Projectile* proj : _projectiles)
	{
		checkBulletFOV(proj);
	}

	_explosionInFOV = _save->getDebugMode();
	if (!_explosions.empty())
	{
		for (auto* explosion : _explosions)
		{
			if (explosion->isBig())
			{
				_explosionInFOV = true;
				break;
			}
			t = _save->getTile(explosion->getPosition().toTile());
			if (t && t->getVisible())
			{
				_explosionInFOV = true;
				break;
			}
		}
	}

	if ((_save->getSelectedUnit() && _save->getSelectedUnit()->getVisible()) || _unitDying || _save->getSide() == FACTION_PLAYER || _save->getDebugMode() || _projectileInFOV || _explosionInFOV)
	{
		drawTerrain(targetSurface);
	}
	else
	{
		if (_zoomSurface)
		{
			_game->getScreen()->setMapSurface(nullptr);
		}
		_message->blit(this->getSurface());
	}

	// pWWWa: draw selection drag box
	if (_rtBoxVisible)
	{
		int x1 = std::min(_rtBoxX1, _rtBoxX2);
		int y1 = std::min(_rtBoxY1, _rtBoxY2);
		int x2 = std::max(_rtBoxX1, _rtBoxX2);
		int y2 = std::max(_rtBoxY1, _rtBoxY2);
		x1 = std::max(0, std::min(targetSurface->getWidth() - 1, x1));
		y1 = std::max(0, std::min(targetSurface->getHeight() - 1, y1));
		x2 = std::max(0, std::min(targetSurface->getWidth() - 1, x2));
		y2 = std::max(0, std::min(targetSurface->getHeight() - 1, y2));
		if (x2 > x1 && y2 > y1)
		{
			Uint8 boxColor = Palette::blockOffset(1);
			targetSurface->drawRect(x1, y1, x2 - x1 + 1, 1, boxColor);
			targetSurface->drawRect(x1, y2, x2 - x1 + 1, 1, boxColor);
			targetSurface->drawRect(x1, y1, 1, y2 - y1 + 1, boxColor);
			targetSurface->drawRect(x2, y1, 1, y2 - y1 + 1, boxColor);
		}
	}

}

void Map::refreshAIProgress(int progress)
{
	if (_save->getSide() == FACTION_NEUTRAL)
	{
		_message->setProgressBarColor(_neutralBarColor, _borderBarColor);
	}
	else
	{
		_message->setProgressBarColor(_hostileBarColor, _borderBarColor);
	}
	_message->setProgressValue(progress);
}

/**
 * Replaces a certain amount of colors in the surface's palette.
 * @param colors Pointer to the set of colors.
 * @param firstcolor Offset of the first color to replace.
 * @param ncolors Amount of colors to replace.
 */
void Map::setPalette(const SDL_Color *colors, int firstcolor, int ncolors)
{
	Surface::setPalette(colors, firstcolor, ncolors);

	for (auto* mds : *_save->getMapDataSets())
	{
		mds->getSurfaceset()->setPalette(colors, firstcolor, ncolors);
	}
	_message->setPalette(colors, firstcolor, ncolors);
	refreshHiddenMovementBackground();
	_message->initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	_message->setText(_game->getLanguage()->getString("STR_HIDDEN_MOVEMENT"), _game->getLanguage()->getString("STR_THINKING"));

	if (_zoomSurface)
	{
		_zoomSurface->setPalette(colors, firstcolor, ncolors);
	}

	if (_rtMarker)
	{
		_rtMarker->setPalette(colors, firstcolor, ncolors);
	}
}

void Map::refreshHiddenMovementBackground()
{
	_message->setBackground(_game->getMod()->getSurface(_save->getHiddenMovementBackground()));
}

/**
 * Get shade of wall.
 * @param part For what wall do calculations.
 * @param tileFrot Tile of wall.
 * @return Current shade of wall.
 */
int Map::getWallShade(TilePart part, Tile* tileFrot)
{
	int shade;
	if (tileFrot->isDiscovered(O_FLOOR))
	{
		shade = reShade(tileFrot);
	}
	else
	{
		shade = 16;
	}
	if (part)
	{
		if ((tileFrot->isDoor(part) || tileFrot->isUfoDoor(part)) && tileFrot->isDiscovered(part))
		{
			Position offset =
				part == O_NORTHWALL ? Position(1,0,0) :
				part == O_WESTWALL ? Position(0,1,0) :
					throw Exception("Unsupported tile part for wall shade");

			Tile *tileBehind = _save->getTile(tileFrot->getPosition() - offset);

			shade = std::min(reShade(tileFrot), tileBehind ? tileBehind->getShade() + 5 : 16);
		}
	}
	return shade;
}

/**
 * Check two positions if have same XY cords
 */
static bool positionHaveSameXY(Position a, Position b)
{
	return a.x == b.x && a.y == b.y;
}

/**
 * Check two positions if have same XY cords
 */
static bool positionInRangeXY(Position a, Position b, int diff)
{
	return std::abs(a.x - b.x) <= diff && std::abs(a.y - b.y) <= diff;
}

namespace
{
static const std::vector<std::string> shootingRelativeOriginsDesc = {"Center view", "Left shift", "Right shift"};
static const int TXT_GREEN	= Palette::blockOffset(Pathfinding::green - 1) - 1;
static const int TXT_YELLOW	= Palette::blockOffset(Pathfinding::yellow - 1) - 1;
static const int TXT_RED	= Palette::blockOffset(Pathfinding::red - 1) - 1;
static const int TXT_BROWN	= Palette::blockOffset(Pathfinding::brown - 1) - 1;
static const int TXT_WHITE	= Palette::blockOffset(Pathfinding::white - 1) - 1;

static const int ArrowBobOffsets[8] = {0,1,2,1,0,1,2,1};

static const int ArrowColorsUFO[4]  = { 6,  3, 14, 4 }; // white,    red, blue, green
static const int ArrowColorsTFTD[4] = { 4, 11, 16, 6 }; // white, orange, blue, green

int getArrowBobForFrame(int frame)
{
	return ArrowBobOffsets[frame % 8];
}

int getShadePulseForFrame(int shade, int frame)
{
	/** /
	shade = Clamp(shade, 6, 10);
	shade += (ArrowBobOffsets[frame % 8] - 1);
	/**/
	if (shade > 7) shade = 7;
	if (shade < 2) shade = 2;
	shade += (ArrowBobOffsets[frame % 8] * 2 - 2);
	return shade;
}

}

void Map::clearUnitIdMask(SurfaceRaw<const Uint8> sprite, int x, int y, bool half)
{
	if (!_isAltPressed || !sprite || _unitIdBuffer.empty())
	{
		return;
	}

	const int w = sprite.getWidth();
	const int h = sprite.getHeight();
	const int startX = half ? (w / 2) : 0;

	const int dstX0 = std::max(0, x + startX);
	const int dstY0 = std::max(0, y);
	const int dstX1 = std::min(_unitIdW, x + w);
	const int dstY1 = std::min(_unitIdH, y + h);

	if (dstX0 >= dstX1 || dstY0 >= dstY1)
	{
		return;
	}

	for (int dy = dstY0; dy < dstY1; ++dy)
	{
		const Uint8* srcRow = sprite.getBuffer() + (dy - y) * sprite.getPitch();
		Uint16* idRow = _unitIdBuffer.data() + dy * _unitIdW;
		for (int dx = dstX0; dx < dstX1; ++dx)
		{
			if (srcRow[dx - x] != 0)
			{
				idRow[dx] = 0;
			}
		}
	}
}

/**
 * Draw part of unit graphic that overlap current tile.
 * @param surface
 * @param unitTile
 * @param currTile
 * @param currTileScreenPosition
 * @param shade
 * @param obstacleShade
 * @param topLayer
 */
void Map::drawUnit(UnitSprite &unitSprite, Tile *unitTile, Tile *currTile, Position currTileScreenPosition, bool topLayer, BattleUnit* movingUnit)
{
	const int tileFoorWidth = 32;
	const int tileFoorHeight = 16;
	const int tileHeight = 40;

	if (!unitTile)
	{
		return;
	}
	BattleUnit* bu = unitTile->getOverlappingUnit(_save, TUO_ALWAYS);
	Position unitOffset;
	bool unitFromBelow = false;
	bool unitFromAbove = false;
	if (bu)
	{
		if (bu != unitTile->getUnit())
		{
			unitFromBelow = true;
		}
	}
	else if (movingUnit && unitTile == currTile)
	{
		auto* upperTile = _save->getAboveTile(unitTile);
		if (upperTile && upperTile->hasNoFloor(_save))
		{
			bu = upperTile->getUnit();
		}
		if (bu != movingUnit)
		{
			return;
		}
		unitFromAbove = true;
	}
	else
	{
		return;
	}

	if (!(bu->getVisible() || _save->getDebugMode()))
	{
		return;
	}

	unitOffset.x = unitTile->getPosition().x - bu->getPosition().x;
	unitOffset.y = unitTile->getPosition().y - bu->getPosition().y;
	int part = unitOffset.x + unitOffset.y*2;

	bool moving = bu->getStatus() == STATUS_WALKING || bu->getStatus() == STATUS_FLYING;
	int bonusWidth = moving ? 0 : tileFoorWidth;
	int topMargin = 0;
	int bottomMargin = 0;

	//if unit is from below then we draw only part that in in tile
	if (unitFromBelow)
	{
		bottomMargin = -tileFoorHeight / 2;
		topMargin = tileFoorHeight;
	}
	else if (topLayer)
	{
		topMargin = 2 * tileFoorHeight;
	}
	else
	{
		const Tile *top = _save->getAboveTile(unitTile);
		if (top && top->getOverlappingUnit(_save, TUO_ALWAYS) == bu)
		{
			topMargin = -tileFoorHeight / 2;
		}
		else
		{
			topMargin = tileFoorHeight;
		}
	}

	GraphSubset mask = GraphSubset(tileFoorWidth + bonusWidth, tileHeight + topMargin + bottomMargin).offset(currTileScreenPosition.x - bonusWidth / 2, currTileScreenPosition.y - topMargin);

	if (moving)
	{
		GraphSubset leftMask = mask.offset(-tileFoorWidth/2, 0);
		GraphSubset rightMask = mask.offset(+tileFoorWidth/2, 0);
		int direction = bu->getDirection();
		Position partCurr = currTile->getPosition();
		Position partDest = bu->getDestination() + unitOffset;
		Position partLast = bu->getLastPosition() + unitOffset;
		bool isTileDestPos = positionHaveSameXY(partDest, partCurr);
		bool isTileLastPos = positionHaveSameXY(partLast, partCurr);

		if (unitFromAbove && partLast != unitTile->getPosition())
		{
			//this tile is below moving unit and it do not change levels, nothing to draw
			return;
		}

		//adjusting mask
		if (positionHaveSameXY(partLast, partDest))
		{
			if (currTile == unitTile)
			{
				//no change
			}
			else
			{
				//nothing to draw
				return;
			}
		}
		else if (isTileDestPos)
		{
			//unit is moving to this tile
			switch (direction)
			{
			case 0:
			case 1:
				mask = GraphSubset::intersection(mask, rightMask);
				break;
			case 2:
				//no change
				break;
			case 3:
				//no change
				break;
			case 4:
				//no change
				break;
			case 5:
			case 6:
				mask = GraphSubset::intersection(mask, leftMask);
				break;
			case 7:
				//nothing to draw
				return;
			}
		}
		else if (isTileLastPos)
		{
			//unit is exiting this tile
			switch (direction)
			{
			case 0:
				//no change
				break;
			case 1:
			case 2:
				mask = GraphSubset::intersection(mask, leftMask);
				break;
			case 3:
				//nothing to draw
				return;
			case 4:
			case 5:
				mask = GraphSubset::intersection(mask, rightMask);
				break;
			case 6:
				//no change
				break;
			case 7:
				//no change
				break;
			}
		}
		else
		{
			Position leftPos = partCurr + Position(-1, 0, 0);
			Position rightPos = partCurr + Position(0, -1, 0);
			if (!topLayer && (partDest.z > partCurr.z || partLast.z > partCurr.z))
			{
				//unit change layers, it will be drawn by upper layer not lower.
				return;
			}
			else if (
				(direction == 1 && (partDest == rightPos || partLast == leftPos)) ||
				(direction == 5 && (partDest == leftPos || partLast == rightPos)))
			{
				mask = GraphSubset(tileFoorWidth, tileHeight + 2 * tileFoorHeight).offset(currTileScreenPosition.x, currTileScreenPosition.y - 2 * tileFoorHeight);
			}
			else
			{
				//unit is not moving close to tile
				return;
			}
		}
	}
	else if (unitTile != currTile || unitFromAbove)
	{
		return;
	}

	Position tileScreenPosition;
	_camera->convertMapToScreen(unitTile->getPosition() + Position(0,0, (-unitFromBelow) + (+unitFromAbove)), &tileScreenPosition);
	tileScreenPosition += _camera->getMapOffset();

	//get shade helpers
	auto getTileShade = [&](Tile* tile)
	{
		return tile ? (tile->isDiscovered(O_FLOOR) ? reShade(tile) : 16) : 16;
	};
	auto getMixedTileShade = [&](Tile* tile, int heightOffset, bool below)
	{
		int shadeLower = 0;
		int shadeUpper = 0;
		if (below)
		{
			shadeLower = getTileShade(_save->getBelowTile(tile));
			shadeUpper = getTileShade(tile);
		}
		else
		{
			shadeLower = getTileShade(tile);
			shadeUpper = getTileShade(_save->getAboveTile(tile));
		}

		return Interpolate(shadeLower, shadeUpper, -heightOffset, Position::TileZ);
	};

	// draw unit
	int shade = 0;
	UnitWalkingOffset offsets = calculateWalkingOffset(bu);
	if (moving)
	{
		const Position start = bu->getPosition();
		const Position end = bu->getDestination();
		const auto minLevel = std::min(start.z, end.z); // Sint16
		const int startShade = getMixedTileShade(_save->getTile(start), start.z == minLevel ? offsets.TerrainLevelOffset : 0, false);
		const int endShade = getMixedTileShade(_save->getTile(end), end.z == minLevel ? offsets.TerrainLevelOffset : 0, false);
		shade = Interpolate(startShade, endShade, offsets.NormalizedMovePhase, 16);
	}
	else
	{
		shade = getMixedTileShade(currTile, offsets.TerrainLevelOffset, unitFromBelow);
		if (_showObstacles && unitTile->getObstacle(4))
		{
			shade = getShadePulseForFrame(shade, _animFrame);
		}
	}
		if (_debugVisionMode == 1)
	{
		shade = std::min(+NIGHT_VISION_SHADE, shade);
	}

	/***************************************************\
	* pWWWa: Bob floaters and cast shadow to below unit *
	\***************************************************/
	if (Options::floatUnitBobNShade)
	{
		if (Options::floatUnitBobNShade > 1 && !_floaterShadows.empty())
		{
			const Position pos = unitTile->getPosition();
			for (const auto& sh : _floaterShadows)
			{
				if (sh.caster != bu && pos.z >= sh.groundTileZ && pos.z < sh.casterTile.z)
				{
					const int size = sh.caster->getArmor()->getSize();
					if (pos.x >= sh.casterTile.x && pos.x < sh.casterTile.x + size &&
						pos.y >= sh.casterTile.y && pos.y < sh.casterTile.y + size)
					{
						shade = std::min(15, shade + sh.shadeBoost);
						break;
					}
				}
			}
		}

		if (Options::floatUnitBobNShade != 2 && bu->isFloating() && bu->getArmor()->canFloatBob())
		{
			offsets.ScreenOffset.y += getArrowBobForFrame((_animFrame + bu->getId()) * (bu->isSmallUnit() ? 0.5 : 0.45)) - 1;
		}
	}
	unitSprite.draw(bu, part, tileScreenPosition.x + offsets.ScreenOffset.x, tileScreenPosition.y + offsets.ScreenOffset.y, shade, mask, _isAltPressed && !_isCtrlPressed);

	if (Options::unitSilhouette && _isAltPressed && !_unitIdBuffer.empty())
	{	// pWWWa: draw unit silhouette
		static Surface idStamp(64, 80);
		idStamp.clear();
		// Draw raw unit image (rawOpaque = true) for shape equality
		UnitSprite stampSprite(&idStamp, _game->getMod(), _save, _animFrame, _save->getDepth() != 0, 0, 0);
		const int stampAnchorX = 16;
		const int stampAnchorY = 16;
		stampSprite.draw(bu, part, stampAnchorX, stampAnchorY, 0, GraphSubset(64, 80), false, true);

		const int baseX = tileScreenPosition.x + offsets.ScreenOffset.x - stampAnchorX;
		const int baseY = tileScreenPosition.y + offsets.ScreenOffset.y - stampAnchorY;

		const int x0 = std::max({0, mask.beg_x, baseX});
		const int y0 = std::max({0, mask.beg_y, baseY});
		const int x1 = std::min({_unitIdW, mask.end_x, baseX + 64});
		const int y1 = std::min({_unitIdH, mask.end_y, baseY + 80});

		const Uint16 uid = static_cast<Uint16>(bu->getId() + 1);
		idStamp.lock();
		for (int sy = y0; sy < y1; ++sy)
		{
			const Uint8* stRow = idStamp.getRaw(0, sy - baseY);
			Uint16* idRow = _unitIdBuffer.data() + sy * _unitIdW;
			for (int sx = x0; sx < x1; ++sx)
			{
				if (stRow[sx - baseX] != 0)
				{
					idRow[sx] = uid;
				}
			}
		}
		idStamp.unlock();
	}
}

/**
 * Draw the terrain.
 * Keep this function as optimised as possible. It's big to minimise overhead of function calls.
 * @param surface The surface to draw on.
 */
void Map::drawTerrain(Surface *surface)
{
	if (Options::oxceFOW)
		_save->updateVisibleTiles();

	_isAltPressed = _game->isAltPressed(true);
	_isCtrlPressed = _game->isCtrlPressed(true);

	if (Options::unitSilhouette && _isAltPressed && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode()))
	{
		_unitIdW = surface->getWidth();
		_unitIdH = surface->getHeight();
		_unitIdBuffer.assign(static_cast<size_t>(_unitIdW) * _unitIdH, 0);
	}
	else
	{
		_unitIdBuffer.clear();
	}

	/// Blit tilepart lambda helper. Can to combine unit silhouete and proper tile part image.
	 auto blitTilePart = [&](SurfaceRaw<const Uint8> spr, int x, int y, int shade, bool half = false)
	{
		if (!spr)
			return;
		Surface::blitRaw(surface, spr, x, y, shade, half, _nvColor);
		clearUnitIdMask(spr, x, y, half);
	};

	int frameNumber = 0;
	SurfaceRaw<const Uint8> tmpSurface;
	Tile *tile;
	int beginX = 0, endX = _save->getMapSizeX() - 1;
	int beginY = 0, endY = _save->getMapSizeY() - 1;
	int beginZ = 0, endZ = _save->getMapSizeZ() - 1;
	Position mapPosition, screenPosition, bulletPositionScreen, movingUnitPosition;
	int bulletLowX=16000, bulletLowY=16000, bulletLowZ=16000, bulletHighX=0, bulletHighY=0, bulletHighZ=0;
	int dummy;
	BattleUnit *movingUnit = _save->getTileEngine()->getMovingUnit();
	int tileShade, tileColor, obstacleShade;
	UnitSprite unitSprite(surface, _game->getMod(), _save, _animFrame, _save->getDepth() != 0,
		_isTFTD ? ArrowColorsTFTD[1] : ArrowColorsUFO[1], _isTFTD ? ArrowColorsTFTD[2] : ArrowColorsUFO[2]);
	ItemSprite itemSprite(surface, _game->getMod(), _save, _animFrame);
	int colorBeforeFoW = _nvColor;

	const int halfAnimFrame = (_animFrame / 2) % 4;
	const int halfAnimFrameRest = (_animFrame % 2);

	NumberText *_numWaypid = 0;

	/*************************************\  
	* pWWWa: FLOATING UNITS SHADOW CASTING * 
	\*************************************/
	_floaterShadows.clear();
	if (Options::floatUnitBobNShade > 1)
	{
		for (const BattleUnit* unit : *_save->getUnits())
		{
			if (!unit || unit->isOut() || !(unit->getVisible() || _save->getDebugMode()))
			{
				continue;
			}

			const int size = unit->getArmor()->getSize();
			Position centerVoxel = unit->getPosition().toVoxel() + Position(8 * size, 8 * size, unit->getFloatHeight());
			// Smoother shade following to the moveing unit
			if (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)
			{
				const int phase = unit->getWalkingPhase() + unit->getDiagonalWalkingPhase();
				const int endphase = 8 + 8 * (unit->getDirection() % 2);
				const Position destVoxel = unit->getDestination().toVoxel() + Position(8 * size, 8 * size, unit->getFloatHeight());
				centerVoxel.x = Interpolate(centerVoxel.x, destVoxel.x, phase, endphase);
				centerVoxel.y = Interpolate(centerVoxel.y, destVoxel.y, phase, endphase);
			}
			// Start ray casting at 8  voxels higher then unit for catching obstacle at floor and stairs
			const int groundZ = _save->getTileEngine()->castedShade(centerVoxel + Position(0, 0, 8), const_cast<BattleUnit*>(unit));
			const int diffZ = std::max(0, centerVoxel.z - groundZ);
			/** / int radius = (diffZ <= 24) ? (9 * size + diffZ / 12) : std::max(4 * size, 7 * size - (diffZ - 24) / 24); /**/
			int radius = (diffZ <= 24)
					   ? (10 * size - diffZ / 10)
					   : std::max(6 * size, 10 * size - (diffZ - 10) / 10);

			int shadeBoost = (diffZ <= 24) ? 2 : 1;
			if (Options::floatUnitBobNShade == 4 && unit->isFloating() && unit->getArmor()->canFloatBob())
			{
				const int bob = getArrowBobForFrame((_animFrame + unit->getId()) * (unit->isSmallUnit() ? 0.5 : 0.45)) + 1;
				radius = std::max(6 * size, radius + bob);
				shadeBoost = bob; // std::max(1, shadeBoost + (bob - 1));
			}
			_floaterShadows.push_back({unit, Position(centerVoxel.x, centerVoxel.y, groundZ), unit->getPosition(), groundZ / Position::TileZ, shadeBoost, radius});
		}
	}
	
	/*********************************************\
	* pWWWa: EXPLOSION & PROJECTILE FLASH'N'LIGHT *
	\*********************************************/
	if (Options::dynamicFlash)
	{
		std::memset(_flashTileMap.data(), 0, _flashTileMap.size()); // std::fill(_flashTileMap.begin(), _flashTileMap.end(), 0);
		auto handleLight = [&](int radius, Position pos)
		{
			if (_save->getGlobalShade() < 3)
				radius /= 2; // Too much of light, let smooth flashing

			for (int dz = -radius; dz < radius; ++dz)
			{
				for (int dy = -radius; dy < radius; ++dy)
				{
					for (int dx = -radius; dx < radius; ++dx)
					{
						Position lightPos(pos.x + dx, pos.y + dy, pos.z + dz);

						if (_save->getTile(lightPos))
						{
							const int distance = round(Position::distance(lightPos, pos));
							const int lightPower = radius - distance;
							const int tileIndex = _save->getTileIndex(lightPos);

							if (_flashTileMap[tileIndex] < lightPower) _flashTileMap[tileIndex] = lightPower;
						}
					}
				}
			}
		};
		
		if (_explosionInFOV && !_explosions.empty())
		{	// Explosion Flash'n'Light
			for (const auto* explosion : _explosions)
			{
				const Position expTilePos = explosion->getPosition().toTile();
				const int currentFrame = std::max(0, (explosion->isBig() || explosion->isHit()) ? explosion->getCurrentFrame() : explosion->getCurrentFrame() - 6);
				const int explFrames = std::max(explosion->getFrames(), explosion->isBig() ? explosion->EXPLODE_FRAMES : (explosion->isHit() ? explosion->HIT_FRAMES : explosion->BULLET_FRAMES));
				const int animStep = (currentFrame % explFrames); // / 2;
				const int radius = std::max(1, (explosion->isBig() ? explFrames + 2 : explFrames / 2) - animStep);

				handleLight(radius, expTilePos);			
			}
		}
		
		if (Options::dynamicFlash > 1 && !_projectiles.empty() && _projectileInFOV)
		{	// Projectile light. thowing flares are included. Should to add any throwing items too ?
			auto lightProjectile = [&](const Projectile* proj)
			{
				if (!proj)	return;

				const bool ammoGlow = proj->getAmmo() && proj->getAmmo()->getRules()->getFlashRadius();
				const bool isFlare = proj->getItem() && proj->getItem()->getRules()->getBattleType() == BT_FLARE;

				if (ammoGlow || isFlare)
				{
					const Position projTilePos = proj->getPosition().toTile();
					const int radius = isFlare ? (int)(proj->getItem()->getRules()->getPower() * 0.25) : proj->getAmmo()->getRules()->getFlashRadius();
					handleLight(radius, projTilePos);
				}
			};

			for (const Projectile* proj : _projectiles)
			{
				lightProjectile(proj);
			}
		}
	}
	
	auto applyLight = [&](int& shadeValue, int& obstacleValue, TilePart tp)
	{	// pWWWa: Unified Light'n'Shade "lambada"
		if (!tile->isDiscovered(tp))
		{
			return;
		}
		
		if ((Options::dynamicFlash && _explosionInFOV) || (Options::dynamicFlash > 1 && _projectileInFOV))
		{	// "Give me delight" (c)
			shadeValue = std::max(0, shadeValue - _flashTileMap[_save->getTileIndex(mapPosition)]);
			if (tp == O_FLOOR)
				obstacleValue = std::max(0, obstacleValue - _flashTileMap[_save->getTileIndex(mapPosition)]);
		}
	};

	// if we got bullet, follow the lead projectile with the camera
	if (!_projectiles.empty())
	{
		Projectile* lead = _projectiles.front();
		int part = lead->getItem() ? 0 : BULLET_SPRITES - 1;
		for (int i = 0; i <= part; ++i)
		{
			if (lead->getPosition(1 - i).x < bulletLowX)
				bulletLowX = lead->getPosition(1 - i).x;
			if (lead->getPosition(1 - i).y < bulletLowY)
				bulletLowY = lead->getPosition(1 - i).y;
			if (lead->getPosition(1 - i).z < bulletLowZ)
				bulletLowZ = lead->getPosition(1 - i).z;
			if (lead->getPosition(1 - i).x > bulletHighX)
				bulletHighX = lead->getPosition(1 - i).x;
			if (lead->getPosition(1 - i).y > bulletHighY)
				bulletHighY = lead->getPosition(1 - i).y;
			if (lead->getPosition(1 - i).z > bulletHighZ)
				bulletHighZ = lead->getPosition(1 - i).z;
		}
		bulletLowX /= 16;
		bulletLowY /= 16;
		bulletLowZ /= 24;
		bulletHighX /= 16;
		bulletHighY /= 16;
		bulletHighZ = Clamp(bulletHighZ / 24, 0, _save->getMapSizeZ() - 1); // /= 24;

		_camera->convertVoxelToScreen(lead->getPosition(), &bulletPositionScreen);

		if (_projectileInFOV && _followProjectile)
		{
			Position newCam = _camera->getMapOffset();
			if (newCam.z != bulletHighZ)
			{
				newCam.z = bulletHighZ;
				_camera->setMapOffset(newCam);
				_camera->convertVoxelToScreen(lead->getPosition(), &bulletPositionScreen);
			}

			int visHeight = getVisibleMapHeight();
			if (_smoothCamera)
			{
				if (_launch)
				{
					_launch = false;
					if ((bulletPositionScreen.x < 1 || bulletPositionScreen.x > surface->getWidth() - 1 ||
						 bulletPositionScreen.y < 1 || bulletPositionScreen.y > visHeight - 1))
					{
						_camera->centerOnPosition(Position(bulletLowX, bulletLowY, bulletHighZ), false);
						_camera->convertVoxelToScreen(lead->getPosition(), &bulletPositionScreen);
					}
				}
				if (!_smoothingEngaged)
				{
					if (bulletPositionScreen.x < 1 || bulletPositionScreen.x > surface->getWidth() - 1 ||
						bulletPositionScreen.y < 1 || bulletPositionScreen.y > visHeight - 1)
					{
						_smoothingEngaged = true;
					}
				}
				else
				{
					_camera->jumpXY(surface->getWidth() / 2 - bulletPositionScreen.x, visHeight / 2 - bulletPositionScreen.y);
				}
			}
			else
			{
				bool enough;
				do
				{
					enough = true;
					if (bulletPositionScreen.x < 0)
					{
						_camera->jumpXY(+surface->getWidth(), 0);
						enough = false;
					}
					else if (bulletPositionScreen.x > surface->getWidth())
					{
						_camera->jumpXY(-surface->getWidth(), 0);
						enough = false;
					}
					else if (bulletPositionScreen.y < 0)
					{
						_camera->jumpXY(0, + visHeight);
						enough = false;
					}
					else if (bulletPositionScreen.y > visHeight)
					{
						_camera->jumpXY(0, - visHeight);
						enough = false;
					}
					_camera->convertVoxelToScreen(lead->getPosition(), &bulletPositionScreen);
				} while (!enough);
			}
		}
	}
	// pWWWa: projectiles pouch drawing
	struct BulletSpan
	{
		const Projectile* bullet;
		int lowX, lowY, highX, highY;
	};
	std::vector<BulletSpan> bulletsToDraw;
	auto addBulletSpan = [&](const Projectile* b)
	{
		if (!b || b->getItem())
			return;
		BulletSpan span{b, 16000, 16000, 0, 0};
		for (int i = 0; i < BULLET_SPRITES; ++i)
		{
			const Position p = b->getPosition(1 - i);
			span.lowX = std::min(span.lowX, (int)p.x);
			span.lowY = std::min(span.lowY, (int)p.y);
			span.highX = std::max(span.highX, (int)p.x);
			span.highY = std::max(span.highY, (int)p.y);
		}
		span.lowX /= 16;
		span.lowY /= 16;
		span.highX /= 16;
		span.highY /= 16;
		bulletsToDraw.push_back(span);
	};

	for (const Projectile* proj : _projectiles)
	{
		addBulletSpan(proj);
	}

	for (const Projectile* stray : _strays)
	{
		addBulletSpan(stray);
	}

	// get corner map coordinates to give rough boundaries in which tiles to redraw are
	_camera->convertScreenToMap(0, 0, &beginX, &dummy);
	_camera->convertScreenToMap(surface->getWidth(), 0, &dummy, &beginY);
	_camera->convertScreenToMap(surface->getWidth() + _spriteWidth, surface->getHeight() + _spriteHeight, &endX, &dummy);
	_camera->convertScreenToMap(0, surface->getHeight() + _spriteHeight, &dummy, &endY);
	beginY -= (_camera->getViewLevel() * 2);
	beginX -= (_camera->getViewLevel() * 2);
	if (beginX < 0)
		beginX = 0;
	if (beginY < 0)
		beginY = 0;

	if (!_camera->getShowAllLayers())
	{
		endZ = std::min(endZ, _camera->getViewLevel());
	}
	if (_camera->getShowSingleLayer())
	{
		beginZ = _camera->getViewLevel();
		endZ = _camera->getViewLevel();
	}


	bool pathfinderTurnedOn = _save->getPathfinding()->isPathPreviewed();

	if (!_waypoints.empty() || (pathfinderTurnedOn && (_previewSettingTu || _previewSettingEnergy)))
	{
		_numWaypid = new NumberText(15, 15, 20, 30);
		_numWaypid->setPalette(getPalette());
		_numWaypid->setColor(pathfinderTurnedOn ? _messageColor + 1 : Palette::blockOffset(1));
	}

	if (movingUnit)
	{
		movingUnitPosition = movingUnit->getPosition();

		//Update FOW if player unit moving
		if (Options::oxceFOW)
			if (movingUnit->getFaction() == FACTION_PLAYER)
				_save->updateVisibleTiles();
	}

	surface->lock();
	const Position cameraPos = _camera->getMapOffset();
	for (int itZ = beginZ; itZ <= endZ; itZ++)
	{
		bool topLayer = itZ == endZ;
		for (int itY = beginY; itY < endY; itY++)
		{
			mapPosition = Position(beginX, itY, itZ);
			tile = _save->getTile(mapPosition);
			for (int itX = beginX; itX < endX; itX++, mapPosition.x++, tile++)
			{
				_camera->convertMapToScreen(mapPosition, &screenPosition);
				screenPosition += cameraPos;

				// only render cells that are inside the surface
				if (screenPosition.x > -_spriteWidth && screenPosition.x < surface->getWidth() + _spriteWidth &&
					screenPosition.y > -_spriteHeight && screenPosition.y < surface->getHeight() + _spriteHeight )
				{
					bool isUnitMovingNearby = movingUnit && positionInRangeXY(movingUnitPosition, mapPosition, 2);
					if (!isUnitMovingNearby && _save->getSide() == FACTION_PLAYER)
					{
						for (const BattleUnit* u : *_save->getUnits())
						{
							if (!u->isOut() && (u->getStatus() == STATUS_WALKING || u->getStatus() == STATUS_FLYING) && positionInRangeXY(u->getPosition(), mapPosition, 2))
							{
								isUnitMovingNearby = true;
								break;
							}
						}
					}


					int oxceFOWshade = 0; // needs to be zero if FOW is off
					if (Options::oxceFOW > 0)
					{
						oxceFOWshade = 4;
						if (Options::oxceFOW == 1)
						{
							if (tile->getLastExplored(FACTION_PLAYER) == _save->getTurn())
								_thisTileVisible = true;
							else
								_thisTileVisible = false;
						}
						else
							_thisTileVisible = _save->isTileVisible(tile);
						if (_thisTileVisible)
						{
							tileShade = reShade(tile);
							_nvColor = colorBeforeFoW; // reset if previous tile was FOW
							obstacleShade = tileShade;
							if (_showObstacles)
							{
								if (tile->isObstacle())
								{
									obstacleShade = getShadePulseForFrame(tileShade, _animFrame);
								}
							}
						}
						else if (tile->isDiscovered(O_FLOOR))
						{
							tileShade = reShade(tile) + oxceFOWshade; // make non visible tiles darker
							_nvColor = _oxceFOWColor;                 // set FOW color.
							if (tileShade > 15)
								tileShade = 15;
							obstacleShade = tileShade;
							if (_showObstacles)
								if (tile->isObstacle())
									obstacleShade = getShadePulseForFrame(tileShade, _animFrame) + oxceFOWshade;
						}
						else
						{
							_nvColor = colorBeforeFoW; // reset if previous tile was FOW... just in case
							tileShade = 16;
							obstacleShade = 16;
						}
					}
					else // No Fog of War - normal shade behavior below -
					{
						if (tile->isDiscovered(O_FLOOR))
						{
							tileShade = reShade(tile);
							obstacleShade = tileShade;
							if (_showObstacles)
							{
								if (tile->isObstacle())
								{
									obstacleShade = getShadePulseForFrame(tileShade, _animFrame);
								}
							}
						}
						else
						{
							tileShade = 16;
							obstacleShade = 16;
						}
					} 
					tileColor = tile->getMarkerColor();

					// Draw floor

					applyLight(tileShade, obstacleShade, O_FLOOR); // pWWWa: shade'n'light to floor (and object too)

					tmpSurface = tile->getSprite(O_FLOOR);
					if (tmpSurface)
					{
						blitTilePart(tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_FLOOR),
									 tile->getObstacle(O_FLOOR) ? obstacleShade : tileShade);
					}

					if (!_rtDrawnTiles.empty() && std::find(_rtDrawnTiles.begin(), _rtDrawnTiles.end(), mapPosition) != _rtDrawnTiles.end())
					{
						int level = tile->getTerrainLevel();
						if (level < -16)
							level = -16;
						Surface* marker = rtGetMarker();
						const int cx = screenPosition.x + _spriteWidth / 2;
						const int cy = screenPosition.y + _spriteHeight - _spriteWidth / 4 + level;
						marker->blitNShade(surface, cx - marker->getWidth() / 2, cy - marker->getHeight() / 2, 0); // pWWWa: apply opacity for group marker
					}

					auto* unit = tile->getUnit();

					// Draw cursor back
					if (_cursorType != CT_NONE && _selectorX > itX - _cursorSize && _selectorY > itY - _cursorSize && _selectorX < itX+1 && _selectorY < itY+1 && !_save->getBattleState()->getMouseOverIcons())
					{
						if (_camera->getViewLevel() == itZ)
						{
							if (_cursorType != CT_AIM)
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = halfAnimFrameRest; // yellow box
								else
									frameNumber = 0; // red box
							}
							else
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = 7 + halfAnimFrame; // yellow animated crosshairs
								else
									frameNumber = 6; // red static crosshairs
							}
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
						}
						else if (_camera->getViewLevel() > itZ)
						{
							frameNumber = 2; // blue box
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
						}
					}

					if (isUnitMovingNearby)
					{
						// special handling for a moving unit in background of tile.
						constexpr static Position backPos[] =
						{
							Position(0, -1, 0),
							Position(-1, -1, 0),
							Position(-1, 0, 0),
						};

						for (size_t b = 0; b < std::size(backPos); ++b)
						{
							drawUnit(unitSprite, _save->getTile(mapPosition + backPos[b]), tile, screenPosition, topLayer);
						}
					}

					// Draw walls
					{
						// Draw west wall
						tmpSurface = tile->getSprite(O_WESTWALL);
						if (tmpSurface)
						{
							int wallShade = getWallShade(O_WESTWALL, tile);
							applyLight(wallShade, obstacleShade, O_WESTWALL);
							const int finalShade = tile->getObstacle(O_WESTWALL) ? obstacleShade : (_thisTileVisible ? wallShade : wallShade + oxceFOWshade);
							blitTilePart(tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_WESTWALL), finalShade);
						}
						// Draw north wall
						tmpSurface = tile->getSprite(O_NORTHWALL);
						if (tmpSurface)
						{
							auto wallShade = getWallShade(O_NORTHWALL, tile);
							applyLight(wallShade, obstacleShade, O_NORTHWALL);
							const int finalShade = tile->getObstacle(O_NORTHWALL) ? obstacleShade : (_thisTileVisible ? wallShade : wallShade + oxceFOWshade);
							blitTilePart(tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_NORTHWALL), finalShade, bool(tile->getSprite(O_WESTWALL)));
						}
						// Draw backTile object
						tmpSurface = tile->getSprite(O_OBJECT);
						if (tmpSurface && tile->isBackTileObject(O_OBJECT))
						{
							blitTilePart(tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_OBJECT),
										 tile->getObstacle(O_OBJECT) ? obstacleShade : tileShade);
						}

						// draw an item on top of the floor (if any)
						BattleItem* item = tile->getTopItem();
						if (item)
						{
							itemSprite.draw(item,
								screenPosition.x,
								screenPosition.y + tile->getTerrainLevel(),
								tileShade
							);
							if (_anyIndicator)
							{
								BattleUnit *itemUnit = item->getUnit();
								if (itemUnit && tile->isDiscovered(O_FLOOR) && itemUnit->getStatus() == STATUS_UNCONSCIOUS && itemUnit->indicatorsAreEnabled())
								{
									// pWWWa: animated unit state indicators.
									const int pulsate[8] = {0, 1, 2, 3, 4, 3, 2, 1}; // pWWWa: let animate indicators at battlescape too
									const int desync = _animFrame + itemUnit->getId();  
									int bobY = 0;
									int indicatorShade = tileShade;

									switch (Options::animateIndicators)
									{
										case 1: indicatorShade = 0; 					  break;
										case 2: indicatorShade = pulsate[desync/2 % 8];	  break;
										case 3:
										{
											bobY = getArrowBobForFrame(desync * 0.5);
											indicatorShade = pulsate[desync % 8];
										}
									}

									if (_burnIndicator && itemUnit->getFire() > 0)
									{
										_burnIndicator->blitNShade(surface,
											screenPosition.x,
											screenPosition.y + tile->getTerrainLevel(),
											indicatorShade);
									}
									else if (_woundIndicator && itemUnit->getFatalWounds() > 0)
									{
										_woundIndicator->blitNShade(surface,
											screenPosition.x,
											screenPosition.y + tile->getTerrainLevel() + bobY,
											indicatorShade);
									}
									else if (_shockIndicator && itemUnit->hasNegativeHealthRegen())
									{
										_shockIndicator->blitNShade(surface,
											screenPosition.x,
											screenPosition.y + tile->getTerrainLevel(),
											indicatorShade);
									}
									else if (_stunIndicator)
									{
										_stunIndicator->blitNShade(surface,
											screenPosition.x + bobY,
											screenPosition.y + tile->getTerrainLevel() + bobY,
											indicatorShade);
									}
								}
							}
						}
					}
					// pWWWa: draw unit shade
					if (!_floaterShadows.empty())
					{
						drawTileShadow(surface, tile, mapPosition, screenPosition);
					}

					// check if we got bullet && it is in Field Of View
					if ((!_projectiles.empty() || !_strays.empty()) && _projectileInFOV)
					{
						tmpSurface = nullptr;
						for (const Projectile* proj : _projectiles)
						{
							BattleItem* item = proj->getItem();
							if (!item)
								continue;

							Position voxelPos = proj->getPosition();
							// draw shadow on the floor
							voxelPos.z = _save->getTileEngine()->castedShade(voxelPos);
							if (voxelPos.x / 16 >= itX &&
								voxelPos.y / 16 >= itY &&
								voxelPos.x / 16 <= itX + 1 &&
								voxelPos.y / 16 <= itY + 1 &&
								voxelPos.z / 24 == itZ &&
								_save->getTileEngine()->isVoxelVisible(voxelPos))
							{
								_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);
								itemSprite.drawShadow(item, bulletPositionScreen.x - 16, bulletPositionScreen.y - 26);
							}

							voxelPos = proj->getPosition();
							// draw thrown object
							if (voxelPos.x / 16 >= itX &&
								voxelPos.y / 16 >= itY &&
								voxelPos.x / 16 <= itX + 1 &&
								voxelPos.y / 16 <= itY + 1 &&
								voxelPos.z / 24 == itZ &&
								_save->getTileEngine()->isVoxelVisible(voxelPos))
							{
								_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);
								itemSprite.draw(item, bulletPositionScreen.x - 16, bulletPositionScreen.y - 26, tileShade);
							}
						}

						if (!bulletsToDraw.empty())
						{
							auto drawBullet = [&](const Projectile* bullet)
							{
								int begin = 0;
								int end = BULLET_SPRITES;
								int direction = 1;
								if (bullet->isReversed())
								{
									begin = BULLET_SPRITES - 1;
									end = -1;
									direction = -1;
								}
								for (int i = begin; i != end; i += direction)
								{
									tmpSurface = _projectileSet->getFrame(bullet->getParticle(i));
									if (tmpSurface)
									{
										Position voxelPos = bullet->getPosition(1 - i);
										// draw shadow on the floor
										voxelPos.z = _save->getTileEngine()->castedShade(voxelPos);
										if (voxelPos.x / 16 == itX &&
											voxelPos.y / 16 == itY &&
											voxelPos.z / 24 == itZ &&
											_save->getTileEngine()->isVoxelVisible(voxelPos))
										{
											_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);
											bulletPositionScreen.x -= tmpSurface.getWidth() / 2;
											bulletPositionScreen.y -= tmpSurface.getHeight() / 2;
											Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x, bulletPositionScreen.y, 16, false, _nvColor);
										}

										// draw bullet itself
										voxelPos = bullet->getPosition(1 - i);
										if (voxelPos.x / 16 == itX &&
											voxelPos.y / 16 == itY &&
											voxelPos.z / 24 == itZ &&
											_save->getTileEngine()->isVoxelVisible(voxelPos))
										{
											_camera->convertVoxelToScreen(voxelPos, &bulletPositionScreen);
											bulletPositionScreen.x -= tmpSurface.getWidth() / 2;
											bulletPositionScreen.y -= tmpSurface.getHeight() / 2;
											Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x, bulletPositionScreen.y, 0, false, _nvColor);
										}
									}
								}
							};

							for (const BulletSpan& span : bulletsToDraw)
							{
								if (itX >= span.lowX && itX <= span.highX && itY >= span.lowY && itY <= span.highY)
								{
									drawBullet(span.bullet);
								}
							}
						}
					}

					//draw particle clouds
					int pixelMaskArray[] = { 0, 2, 1, 3 };
					SurfaceRaw<int> pixelMask(pixelMaskArray, 2, 2);
					const int vaporScreenOriginX = screenPosition.x + _spriteWidth / 2;
					const int vaporScreenOriginY = screenPosition.y + _spriteHeight / 2 + tile->getPosition().toVoxel().z; // Original: screenPosition.y + _spriteHeight - _spriteWidth / 2 + tile->getPosition().toVoxel().z;
					const Uint8* const transparetPtr = _transparencies->data();

					//draw particle clouds behind solder
					for (const Particle& p : getVaporParticle(tile, 0))
					{
						int vaporX = vaporScreenOriginX + p.getOffsetX();
						int vaporY = vaporScreenOriginY + p.getOffsetY();
						auto transparetOffsets = transparetPtr
							+ (p.getColor() * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
							+ (p.getOpacity() * Mod::TransparenciesPaletteColors);

						ShaderDrawFunc(
							[&](Uint8& dest, int size)
							{
								if (p.getSize() <= size)
								{
									dest = transparetOffsets[dest];
								}
							},
							ShaderSurface(surface),
							ShaderMove(pixelMask, vaporX, vaporY)
						);
					}

					unit = tile->getUnit();
					// Draw soldier from this tile, below or above
					BattleUnit* tileMovingUnit = (unit && (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)) ? unit : movingUnit;
					drawUnit(unitSprite, tile, tile, screenPosition, topLayer, isUnitMovingNearby ? tileMovingUnit : nullptr);

					if (isUnitMovingNearby)
					{
						// special handling for a moving unit in foreground of tile.
						constexpr static Position frontPos[] =
						{
							Position(-1, +1, 0),
							Position(0, +1, 0),
							Position(+1, +1, 0),
							Position(+1, 0, 0),
							Position(+1, -1, 0),
						};

						for (size_t f = 0; f < std::size(frontPos); ++f)
						{
							drawUnit(unitSprite, _save->getTile(mapPosition + frontPos[f]), tile, screenPosition, topLayer);
						}
					}

					// Draw smoke/fire
					if (tile->getSmoke() && tile->isDiscovered(O_FLOOR))
					{
						frameNumber = 0;
						int shade = 0;
						if (!tile->getFire())
						{
							if (_save->getDepth() > 0)
							{
								frameNumber += Mod::UNDERWATER_SMOKE_OFFSET;
							}
							else
							{
								frameNumber += Mod::SMOKE_OFFSET;
							}
							if (Mod::EXTENDED_SMOKE_OFFSET == 0)
							{
								frameNumber += int(floor((tile->getSmoke() / 6.0) - 0.1)); // see http://www.ufopaedia.org/images/c/cb/Smoke.gif
							}
							else if (Mod::EXTENDED_SMOKE_OFFSET == 1)
							{
								frameNumber += int(floor((tile->getSmoke() / 6.0) - 0.1)) * 4;
							}
							else // if (Mod::EXTENDED_SMOKE_OFFSET == 2)
							{
								frameNumber += (tile->getSmoke() - 1) / 5 * 4;
							}
							shade = tileShade;
						}

						if (halfAnimFrame + tile->getAnimationOffset() > 3)
						{
							frameNumber += halfAnimFrame + tile->getAnimationOffset() - 4;
						}
						else
						{
							frameNumber += halfAnimFrame + tile->getAnimationOffset();
						}
						tmpSurface = _game->getMod()->getSurfaceSet("SMOKE.PCK")->getFrame(frameNumber);
						Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, shade, false, _nvColor);
					}

					//draw particle clouds on front of solder
					for (const Particle& p : getVaporParticle(tile, topLayer ? 3 : 1))
					{
						int vaporX = vaporScreenOriginX + p.getOffsetX();
						int vaporY = vaporScreenOriginY + p.getOffsetY();
						auto transparetOffsets = transparetPtr
							+ (p.getColor() * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
							+ (p.getOpacity() * Mod::TransparenciesPaletteColors);

						ShaderDrawFunc(
							[&](Uint8& dest, int size)
							{
								if (p.getSize() <= size)
								{
									dest = transparetOffsets[dest];
								}
							},
							ShaderSurface(surface),
							ShaderMove(pixelMask, vaporX, vaporY)
						);
					}

					// Draw Path Preview
					if (_previewSettingArrows && tile->getPreview() != -1 && tile->isDiscovered(O_FLOOR))
					{
						if (itZ > 0 && tile->hasNoFloor(_save))
						{
							tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(11);
							if (tmpSurface)
							{
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y+2, 0, false, tile->getMarkerColor());
							}
						}
						tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(tile->getPreview());
						if (tmpSurface)
						{
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y + tile->getTerrainLevel(), 0, false, tileColor);
						}
					}

					{
						// Draw frontTile object
						tmpSurface = tile->getSprite(O_OBJECT);
						if (tmpSurface && !tile->isBackTileObject(O_OBJECT))
						{
							blitTilePart(tmpSurface, screenPosition.x, screenPosition.y - tile->getYOffset(O_OBJECT),
										 tile->getObstacle(O_OBJECT) ? obstacleShade : tileShade);
						}
					}
					// Draw cursor front
					if (_cursorType != CT_NONE && _selectorX > itX - _cursorSize && _selectorY > itY - _cursorSize && _selectorX < itX+1 && _selectorY < itY+1 && !_save->getBattleState()->getMouseOverIcons())
					{
						if (_camera->getViewLevel() == itZ)
						{
							if (_cursorType != CT_AIM)
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = 3 + halfAnimFrameRest; // yellow box
								else
									frameNumber = 3; // red box
							}
							else
							{
								if (unit && (unit->getVisible() || _save->getDebugMode()))
									frameNumber = 7 + halfAnimFrame; // yellow animated crosshairs
								else
									frameNumber = 6; // red static crosshairs
							}
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);

							bool disableRA = false;
							int targetSize = 1;
							if (unit && unit->getVisible()) targetSize = unit->getArmor()->getSize();

							// Display adjusted accuracy value on crosshair in real-time.
							if (_cursorType >= CT_AIM && _showInfoOnCursor && (_cursorType != CT_THROW || !Options::oxceDisableInfoOnThrowCursor))
							{
								BattleAction *action = _save->getBattleGame()->getCurrentAction();
								const RuleItem *weapon = action->weapon->getRules();
								std::ostringstream ss;
								auto attack = BattleActionAttack::GetBeforeShoot(*action);
								int distance = 0; // Will be calculated differently for each mode

								if (!Options::battleRealisticAccuracy) // Classic Accuracy
								{
									int distanceSq = action->actor->distance3dToPositionSq(Position(itX, itY,itZ));
									distance = (int)std::ceil(sqrt(float(distanceSq)));

									if (_cursorType == CT_AIM || _cursorType == CT_THROW)
									{
										int accuracy = BattleUnit::getFiringAccuracy(attack, _game->getMod());

										int upperLimit, lowerLimit;
										int dropoff = weapon->calculateLimits(upperLimit, lowerLimit, _save->getDepth(), action->type);

										// at this point, let's assume the shot is adjusted and set the text amber.
										_txtAccuracy->setColor(Palette::blockOffset(Pathfinding::yellow - 1) - 1);

										if (distance > upperLimit)
										{
											accuracy -= (distance - upperLimit) * dropoff;
										}
										else if (distance < lowerLimit)
										{
											accuracy -= (lowerLimit - distance) * dropoff;
										}
										else
										{
											// no adjustment made? set it to green.
											_txtAccuracy->setColor(Palette::blockOffset(Pathfinding::green - 1) - 1);
										}

										// Include LOS penalty for tiles in the unit's current view range
										// Don't recalculate LOS for outside of the current FOV
										int noLOSAccuracyPenalty = weapon->getNoLOSAccuracyPenalty(_game->getMod());
										if (noLOSAccuracyPenalty != -1)
										{
											bool hasLOS = false;
											if (Position(itX, itY, itZ) == _cacheCursorPosition && _isCtrlPressed == _cacheIsCtrlPressed && _cacheHasLOS != -1)
											{
												// use cached result
												hasLOS = (_cacheHasLOS == 1);
											}
											else
											{
												// recalculate
												if (unit && (unit->getVisible() || _save->getDebugMode()))
												{
													hasLOS = _save->getTileEngine()->visible(action->actor, tile);
												}
												else
												{
													hasLOS = _save->getTileEngine()->isTileInLOS(action, tile, true);
												}
												// remember
												_cacheIsCtrlPressed = _isCtrlPressed;
												_cacheCursorPosition = Position(itX, itY, itZ);
												_cacheHasLOS = hasLOS ? 1 : 0;
											}

											if (!hasLOS)
											{
												accuracy = accuracy * noLOSAccuracyPenalty / 100;
												_txtAccuracy->setColor(Palette::blockOffset(Pathfinding::yellow - 1) - 1);
											}
										}

										bool outOfRange = (action->type == BA_THROW)
														? weapon->isOutOfThrowRange(distanceSq, _save->getDepth())
														: !(action->type == BA_AKIMBOSHOT && action->actor->isAkimbo())
														? weapon->isOutOfRange(distanceSq)
														: action->actor->getLeftHandWeapon()->getRules()->isOutOfRange(distanceSq) || action->actor->getRightHandWeapon()->getRules()->isOutOfRange(distanceSq);

										// zero accuracy or out of range: set it red.
										if (accuracy <= 0 || outOfRange)
										{
											accuracy = 0;
											_txtAccuracy->setColor(Palette::blockOffset(Pathfinding::red - 1) - 1);
										}

										// replace accuracy number by chance-to-hit
										if (Options::useChanceToHit)
										{
											accuracy = Projectile::getHitChance(distance, accuracy, _game->getMod()->getHitChancesTable(targetSize));
										}

										ss << accuracy << "%";
									}
								}
								else // Realistic Accuracy
								{
									const bool isCtrlPressed = _game->isCtrlPressed(true);
									const bool isKneeled = action->actor->isKneeled();
									int accuracyInteger = 0;
									double accuracy = 0.0;
									bool targetSelf = false;
									double maxExposure = 0.0;
									double distanceFloat = 0.0;
									int maxVoxels = 0;

									if (Position(itX, itY, itZ) == _cacheCursorPosition && isCtrlPressed == _cacheIsCtrlPressed && isKneeled == _cacheIsKneeled && _cacheAccuracy != -1 && _cacheAccuracyTextColor != -1)
									{
										accuracyInteger = _cacheAccuracy;
										_txtAccuracy->setColor(_cacheAccuracyTextColor);
										targetSelf = _cacheTargetSelf;
									}
									else
									{
										BattleUnit* shooterUnit = action->actor;
										const Mod::AccuracyModConfig *AccuracyMod = _game->getMod()->getAccuracyModConfig();
										int distanceVoxels = 0;

										auto* ammo = attack.damage_item;
										const RuleItem *ammoRule = (ammo != nullptr) ? ammo->getRules() : nullptr;

										bool isShotgun = ammoRule && ammoRule->getShotgunPellets();
										bool isArcingShot = action->weapon->getArcingShot(action->type);
										bool isSpray = action->sprayTargeting;
										disableRA = isShotgun || isArcingShot || isSpray;

										if (unit && unit == shooterUnit)
										{
											targetSelf = true;
										}
										else
										{
											Tile *targetTile = nullptr;
											std::vector<Position> exposedVoxels;

											if (unit && unit->getVisible()) // Targeting a unit
											{
												targetSize = unit->getArmor()->getSize();
												targetTile = unit->getTile();
												exposedVoxels.reserve((1 + BattleUnit::BIG_MAX_RADIUS * 2) * TileEngine::voxelTileSize.z / 2);

												// This is needed inside getOriginVoxel() to get direction
												action->target = unit->getPosition();

												Position selectedOrigin = TileEngine::invalid;
												std::vector<BattleActionOrigin> originTypes;
												originTypes.push_back(BattleActionOrigin::CENTRE);
												if (Options::oxceEnableOffCentreShooting)
												{
													originTypes.push_back(BattleActionOrigin::LEFT);
													originTypes.push_back(BattleActionOrigin::RIGHT);
												}

												// Find shooting point with best target's exposure
												for (const auto &relPos : originTypes)
												{
													exposedVoxels.clear();
													action->relativeOrigin = relPos;
													Position origin = _save->getTileEngine()->getOriginVoxel(*action, shooterUnit->getTile());
													double exposure = _save->getTileEngine()->checkVoxelExposure(&origin, targetTile, shooterUnit, false, &exposedVoxels, nullptr, false);

													// Save default values for center origin
													// Overwrite if better results are found for shifted origins
													if (relPos == BattleActionOrigin::CENTRE || (int)exposedVoxels.size() > maxVoxels)
													{
														selectedOrigin = origin;
														maxVoxels = exposedVoxels.size();
														maxExposure = exposure;
													}
												}
												action->relativeOrigin = BattleActionOrigin::CENTRE; // Reset to default! It's used elsewhere
												distanceVoxels = unit->distance3dToPositionPrecise(selectedOrigin) - shooterUnit->getRadiusVoxels();
											}
											else if (shooterUnit->getTile()) // Targeting an empty tile
											{
												action->relativeOrigin = BattleActionOrigin::CENTRE;
												action->target = Position{itX, itY, itZ};
												Position targetPos = action->target.toVoxel();
												Position origin = _save->getTileEngine()->getOriginVoxel(*action, shooterUnit->getTile());
												targetTile = _save->getTile(action->target);
												bool isPlayer = (shooterUnit->getFaction() == FACTION_PLAYER);
												targetPos = _save->getTileEngine()->adjustTargetVoxelFromTileType(&origin, targetTile, shooterUnit, isPlayer);
												distanceVoxels = Position::distance(origin, targetPos) - shooterUnit->getRadiusVoxels();
											}

											accuracy = static_cast<double>(BattleUnit::getFiringAccuracy(attack, _game->getMod()));
											distanceFloat = (double)distanceVoxels / Position::TileXY;

											int upperLimit, lowerLimit;
											int dropoff = weapon->calculateLimits(upperLimit, lowerLimit, _save->getDepth(), action->type);

											_txtAccuracy->setColor(TXT_YELLOW);
											if (distanceFloat > upperLimit)
											{
												accuracy -= (distanceFloat - upperLimit) * dropoff;
											}
											else if (distanceFloat < lowerLimit)
											{
												accuracy -= (lowerLimit - distanceFloat) * dropoff;
											}
											else
											{
												_txtAccuracy->setColor(TXT_GREEN);
											}

											int noLOSAccuracyPenalty = weapon->getNoLOSAccuracyPenalty(_game->getMod());
											if (noLOSAccuracyPenalty != -1)
											{
												bool hasLOS = false;
												if (Position(itX, itY, itZ) == _cacheCursorPosition && isCtrlPressed == _cacheIsCtrlPressed && _cacheHasLOS != -1)
												{
													hasLOS = (_cacheHasLOS == 1);
												}
												else
												{
													if (unit && (unit->getVisible() || _save->getDebugMode()))
													{
														hasLOS = _save->getTileEngine()->visible(action->actor, tile);
													}
													else
													{
														hasLOS = _save->getTileEngine()->isTileInLOS(action, tile, false);
													}
													_cacheHasLOS = hasLOS ? 1 : 0;
												}

												if (!hasLOS)
												{
													accuracy *= (double)noLOSAccuracyPenalty / 100.0;
													_txtAccuracy->setColor(TXT_YELLOW);
												}
											}

											int snipingBonus = (round(accuracy) > 100 ? round((accuracy - 100) / 2) : 0);
											bool isSniperShot = (snipingBonus > 0  && !disableRA);

											bool coverHasEffect = AccuracyMod->coverEfficiency[(int)Options::battleRealisticCoverEfficiency];
											if (unit && maxVoxels > 0 && coverHasEffect && !disableRA)
											{
												// Apply the exposure
												double coverEfficiencyCoeff = AccuracyMod->coverEfficiency[(int)Options::battleRealisticCoverEfficiency] / 100.0;
												accuracy = accuracy * coverEfficiencyCoeff * maxExposure + accuracy * (1.0 - coverEfficiencyCoeff);
											}

											accuracyInteger = round(accuracy);
											distance = round(distanceFloat);
											if (distance < 1) distance = 1;

											accuracyInteger = Projectile::getHitChance(distance, accuracyInteger, _game->getMod()->getHitChancesTable(targetSize));

											if (Options::battleRealisticImprovedAimed && isSniperShot)
											{
												accuracyInteger += snipingBonus;
											}

											int distanceSq = action->actor->distance3dToPositionSq(Position(itX, itY, itZ));
											bool outOfRange = !(action->type == BA_AKIMBOSHOT && action->actor->isAkimbo())
															? weapon->isOutOfRange(distanceSq)
															: action->actor->getLeftHandWeapon()->getRules()->isOutOfRange(distanceSq) || action->actor->getRightHandWeapon()->getRules()->isOutOfRange(distanceSq);

											if (isSniperShot)
											{
												_txtAccuracy->setColor(TXT_WHITE);
											}

											if (outOfRange)
											{
												accuracyInteger = 0;
												_txtAccuracy->setColor(TXT_BROWN);
											}
											else if (unit && (unit->getVisible() || _save->getDebugMode()) && maxVoxels == 0)
											{
												_txtAccuracy->setColor(TXT_BROWN);
											}
										}

										_cacheCursorPosition = Position(itX, itY, itZ);
										_cacheAccuracyTextColor = _txtAccuracy->getColor();
										_cacheAccuracy = accuracyInteger;
										_cacheIsKneeled = isKneeled;
										_cacheTargetSelf = targetSelf;
									}

									if (isCtrlPressed && maxVoxels > 0)
									{
										int currentColor = TXT_RED;
										if (disableRA) currentColor = TXT_BROWN;
										else if (maxExposure > 0.65) currentColor = TXT_GREEN;
										else if (maxExposure > 0.35) currentColor = TXT_YELLOW;
										_txtAccuracy->setColor(currentColor);
										ss << "> " << std::round(maxExposure * 100) << "% <";
									}
									else if (targetSelf)
									{
										ss.str("");
										ss.clear();
									}
									else
									{
										ss << accuracyInteger << "%";
									}
								}

								//TODO: merge this code with `InventoryState::calculateCurrentDamageTooltip` as 90% is same or should be same
								// display additional damage and psi-effectiveness info
								if (_isAltPressed)
								{
									// step 1: determine rule
									const RuleItem *rule;
									if (weapon->getBattleType() == BT_PSIAMP)
									{
										rule = weapon;
									}
									else if (action->weapon->needsAmmoForAction(action->type))
									{
										auto* ammo = attack.damage_item;
										rule = (ammo != nullptr) ? ammo->getRules() : nullptr;
									}
									else
									{
										rule = weapon;
									}

									// step 2: check if unlocked
									if (_cacheActiveWeaponUfopediaArticleUnlocked == -1)
									{
										_cacheActiveWeaponUfopediaArticleUnlocked = 0;
										if (_game->getSavedGame()->getMonthsPassed() == -1)
										{
											_cacheActiveWeaponUfopediaArticleUnlocked = 1; // new battle mode
										}
										else if (rule)
										{
											_cacheActiveWeaponUfopediaArticleUnlocked = 1; // assume unlocked
											ArticleDefinition *article = _game->getMod()->getUfopaediaArticle(rule->getType(), false);
											if (article && !Ufopaedia::isArticleAvailable(_game->getSavedGame(), article))
											{
												_cacheActiveWeaponUfopediaArticleUnlocked = 0; // ammo/weapon locked
											}
											if (rule->getType() != weapon->getType())
											{
												article = _game->getMod()->getUfopaediaArticle(weapon->getType(), false);
												if (article && !Ufopaedia::isArticleAvailable(_game->getSavedGame(), article))
												{
													_cacheActiveWeaponUfopediaArticleUnlocked = 0; // weapon locked
												}
											}
										}
									}

									// step 3: calculate and draw
									if (rule && _cacheActiveWeaponUfopediaArticleUnlocked == 1)
									{
										if (rule->getBattleType() == BT_PSIAMP)
										{
											float attackStrength = BattleUnit::getPsiAccuracy(attack);
											float defenseStrength = 30.0f; // indicator ignores: +victim->getArmor()->getPsiDefence(victim);

											float dis = Position::distance(action->actor->getPosition().toVoxel(), Position(itX, itY, itZ).toVoxel());
											int min = attackStrength - defenseStrength - rule->getPsiAccuracyRangeReduction(dis);
											int max = min + 55;
											if (max <= 0)
											{
												ss << "0%";
											}
											else
											{
												ss << min << "-" << max << "%";
											}
										}
										if (rule->getBattleType() != BT_PSIAMP || action->type == BA_USE)
										{
											int totalDamage = 0;
											if (weapon->getIgnoreAmmoPower())
											{
												totalDamage += weapon->getPowerBonus(attack);
												totalDamage -= weapon->getPowerRangeReduction(distance * 16);
											}
											else
											{
												totalDamage += rule->getPowerBonus(attack);
												totalDamage -= rule->getPowerRangeReduction(distance * 16);
											}
											if (totalDamage < 0) totalDamage = 0;
											if (_cursorType != CT_WAYPOINT)
												ss << "\n";
											ss << rule->getDamageType()->getRandomDamage(totalDamage, 1);
											ss << "-";
											ss << rule->getDamageType()->getRandomDamage(totalDamage, 2);
											if (rule->getDamageType()->RandomType == DRT_UFO_WITH_TWO_DICE)
												ss << "*";
										}
									}
									else
									{
										ss << "\n?-?";
									}
								}

								_txtAccuracy->setText(ss.str());
								_txtAccuracy->draw();
								_txtAccuracy->blitNShade(surface, screenPosition.x, screenPosition.y, 0);
							}
						}
						else if (_camera->getViewLevel() > itZ)
						{
							frameNumber = 5; // blue box
							tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frameNumber);
							Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
						}
						if (!_isAltPressed && _cursorType > CT_AIM && _camera->getViewLevel() == itZ)
						{
							bool ignore = false;
							if (_cursorType == CT_PSI || _cursorType == CT_WAYPOINT)
							{
								BattleAction* action = _save->getBattleGame()->getCurrentAction();
								int distanceSq = action->actor->distance3dToPositionSq(Position(itX, itY, itZ));
								if (action->weapon->getRules()->isOutOfRange(distanceSq))
								{
									// weapon doesn't work at this distance, just draw a normal cursor with a red 0% hint text
									ignore = true;
									_txtAccuracy->setColor(Palette::blockOffset(Pathfinding::red - 1) - 1);
									_txtAccuracy->setText("0%");
									_txtAccuracy->draw();
									_txtAccuracy->blitNShade(surface, screenPosition.x, screenPosition.y, 0);
								}
							}
							if (!ignore)
							{
								int frame[6] = { 0, 0, 0, 11, 13, 15 };
								tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(frame[_cursorType] + (_animFrame / 4) % 2);
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
							}
						}
					}

					// Draw waypoints if any on this tile
					int waypid = 1;
					int waypXOff = 2;
					int waypYOff = 2;

					for (const auto& waypoint : _waypoints)
					{
						if (waypoint == mapPosition)
						{
							if (waypXOff == 2 && waypYOff == 2)
							{
								tmpSurface = _game->getMod()->getSurfaceSet("CURSOR.PCK")->getFrame(7);
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y, 0);
							}
							if (_save->getBattleGame()->getCurrentAction()->type == BA_LAUNCH || _save->getBattleGame()->getCurrentAction()->sprayTargeting)
							{
								_numWaypid->setValue(waypid);
								_numWaypid->setBordered(true); // OXCE, not configurable
								_numWaypid->draw();
								_numWaypid->blitNShade(surface, screenPosition.x + waypXOff, screenPosition.y + waypYOff, 0);

								waypXOff += waypid > 9 ? 10 : 6; // OXCE
								if (waypXOff >= 26)
								{
									waypXOff = 2;
									waypYOff += 8;
								}
							}
						}
						waypid++;
					}
				}
			}
		}
	}
	_nvColor = colorBeforeFoW;

	if (Options::unitSilhouette && _isAltPressed && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode()))
	{	// pWWWa: draw silhouette for sadly visible units
		drawOccludedSilhouettes(surface);
	}

	if (pathfinderTurnedOn)
	{
		if (_numWaypid)
		{
			_numWaypid->setBordered(true); // give it a border for the pathfinding display, makes it more visible on snow, etc.
		}
		for (int itZ = beginZ; itZ <= endZ; itZ++)
		{
			for (int itX = beginX; itX <= endX; itX++)
			{
				for (int itY = beginY; itY <= endY; itY++)
				{
					mapPosition = Position(itX, itY, itZ);
					_camera->convertMapToScreen(mapPosition, &screenPosition);
					screenPosition += _camera->getMapOffset();

					// only render cells that are inside the surface
					if (screenPosition.x > -_spriteWidth && screenPosition.x < surface->getWidth() + _spriteWidth &&
						screenPosition.y > -_spriteHeight && screenPosition.y < surface->getHeight() + _spriteHeight )
					{
						tile = _save->getTile(mapPosition);
						if (!tile || !tile->isDiscovered(O_FLOOR) || tile->getPreview() == -1)
							continue;
						int adjustment = -tile->getTerrainLevel();
						if (_previewSettingArrows)
						{
							if (itZ > 0 && tile->hasNoFloor(_save))
							{
								tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(23);
								if (tmpSurface)
								{
									Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y+2, 0, false, tile->getMarkerColor());
								}
							}
							int overlay = tile->getPreview() + 12;
							tmpSurface = _game->getMod()->getSurfaceSet("Pathfinding")->getFrame(overlay);
							if (tmpSurface)
							{
								Surface::blitRaw(surface, tmpSurface, screenPosition.x, screenPosition.y - adjustment, 0, false, tile->getMarkerColor());
							}
						}

						if ((_previewSettingTu || _previewSettingEnergy) && (tile->getTUMarker() > -1 || tile->getEnergyMarker() > -1))
						{
							int off = tile->getTUMarker() > 9 ? 5 : 3;
							int offE = tile->getEnergyMarker() > 9 ? 5 : 3;
							int mcolor = _previewSettingArrows ? 0 : tile->getMarkerColor();
							if (_previewSettingArrows)
							{
								adjustment += 7;
							}
							if (_save->getSelectedUnit() && _save->getSelectedUnit()->isBigUnit())
							{
								adjustment += 1;
								if (!_previewSettingArrows)
								{
									adjustment += 7;
								}
							}
							if (_previewSettingTu)
							{
								_numWaypid->setValue(tile->getTUMarker());
								_numWaypid->draw();
								if (_previewSettingEnergy)
								{
									// TU
									_numWaypid->blitNShade(surface, screenPosition.x + 16 - off, screenPosition.y + (22 - adjustment), 0, false, mcolor);
									// and Energy
									_numWaypid->setValue(tile->getEnergyMarker());
									_numWaypid->draw();
									_numWaypid->blitNShade(surface, screenPosition.x + 16 - offE, screenPosition.y + (29 - adjustment), 0, false, mcolor);
								}
								else
								{
									// only TU
									_numWaypid->blitNShade(surface, screenPosition.x + 16 - off, screenPosition.y + (29 - adjustment), 0, false, mcolor);
								}
							}
							else if (_previewSettingEnergy)
							{
								// only Energy
								_numWaypid->setValue(tile->getEnergyMarker());
								_numWaypid->draw();
								_numWaypid->blitNShade(surface, screenPosition.x + 16 - offE, screenPosition.y + (29 - adjustment), 0, false, mcolor);
							}
						}
					}
				}
			}
		}
		if (_numWaypid)
		{
			_numWaypid->setBordered(false); // make sure we remove the border in case it's being used for missile waypoints.
		}
	}

	int arrowShade = Options::altArrowScheme ? getArrowBobForFrame(_animFrame) : 0;
	auto* selectedUnit = _save->getSelectedUnit();

	if (selectedUnit && (_save->getSide() == FACTION_PLAYER || _save->getDebugMode()) && selectedUnit->getPosition().z <= _camera->getViewLevel())
	{	// pWWWa: draw arrow on selected unit
		_camera->convertMapToScreen(selectedUnit->getPosition(), &screenPosition);
		screenPosition += _camera->getMapOffset();
		Position offset = calculateWalkingOffset(selectedUnit).ScreenOffset;
		if (selectedUnit->isBigUnit())
		{
			offset.y += 4;
		}
		offset.y += Position::TileZ - (selectedUnit->getHeight() + selectedUnit->getFloatHeight());
		if (selectedUnit->isKneeled())
		{
			offset.y -= 2;
		}

		if (getCursorType() != CT_NONE)
		{
			for (auto* unit : *_save->getUnits())
			{
				if (unit->isOut() || unit->getPosition().z > _camera->getViewLevel())
					continue;
				const int marker = rtSelectionMarker(unit);
				if (marker == 0)
					continue;
				_camera->convertMapToScreen(unit->getPosition(), &screenPosition);
				screenPosition += _camera->getMapOffset();
				Position offset = calculateWalkingOffset(unit).ScreenOffset;
				if (unit->isBigUnit())
				{
					offset.y += 4;
				}
				offset.y += Position::TileZ - (unit->getHeight() + unit->getFloatHeight());
				if (unit->isKneeled())
				{
					offset.y -= 2;
				}
				Surface* sprite = marker < 0 || !_save->isAltPressed(true) ? _altArrow : _rtGroupDigits[marker % 10];
				sprite->blitNShade(surface, screenPosition.x + offset.x + (_spriteWidth / 2) - (sprite->getWidth() / 2), screenPosition.y + offset.y - sprite->getHeight() + getArrowBobForFrame(_animFrame), unit == selectedUnit ? arrowShade : arrowShade + 2);
			}
		}
	}

	// Draw motion scanner arrows
	if (_isAltPressed && _save->getSide() == FACTION_PLAYER && this->getCursorType() != CT_NONE)
	{
		for (auto* myUnit : *_save->getUnits())
		{
			arrowShade = (Options::altArrowScheme) ? getArrowBobForFrame(_animFrame) + (myUnit->getPosition().z == _camera->getViewLevel() ? 0 : 6) : 0;
			Position temp;
			if (myUnit->getFaction() != FACTION_PLAYER && !myUnit->isOut())
			{
				if (myUnit->getTileLastSpotted(FACTION_PLAYER) && myUnit->getTurnsSinceSeen(FACTION_PLAYER) <= 1)
				{
					temp = _save->getTileCoords(myUnit->getTileLastSpotted(FACTION_PLAYER));
					if (temp.z == _camera->getViewLevel())
					{
						_camera->convertMapToScreen(temp, &screenPosition);
						screenPosition += _camera->getMapOffset();
						Position offset;
						// calculateWalkingOffset(myUnit, &offset);
						if (myUnit->isBigUnit())
						{
							offset.y += 4;
						}
						offset.y += 24 - myUnit->getHeight();
						if (myUnit->isKneeled())
						{
							offset.y -= 2;
						}
						_scanArrow->blitNShade(
							surface,
							screenPosition.x + offset.x + (_spriteWidth / 2) - (_scanArrow->getWidth() / 2),
							screenPosition.y + offset.y - _scanArrow->getHeight() + getArrowBobForFrame(_animFrame),
							arrowShade, false, 3);
					}
				}
				if (myUnit->getScannedTurn() == _save->getTurn())
				{
					temp = myUnit->getPosition();
					temp.z = _camera->getViewLevel();
					_camera->convertMapToScreen(temp, &screenPosition);
					screenPosition += _camera->getMapOffset();
					Position offset;
					// calculateWalkingOffset(myUnit, &offset);
					if (myUnit->isBigUnit())
					{
						offset.y += 4;
					}
					offset.y += 24 - myUnit->getHeight(); // Was: 3 (24 - 21); // no spoilers. pWWWa: really, what about height difference with scanner arrow ?
					if (myUnit->isKneeled())
					{
						offset.y -= 2;
					}

					_scanArrow->blitNShade(
						surface,
						screenPosition.x + offset.x + (_spriteWidth / 2) - (_scanArrow->getWidth() / 2),
						screenPosition.y + offset.y - _scanArrow->getHeight() + getArrowBobForFrame(_animFrame),
						arrowShade);
				}
			}
		}
	}
	delete _numWaypid;

	// Draw craft deployment preview arrows
	if (_isAltPressed && _save->isPreview() && this->getCursorType() != CT_NONE)
	{
		for (auto& pos : _save->getCraftTiles())
		{
			if (pos.z == _camera->getViewLevel())
			{
				_camera->convertMapToScreen(pos, &screenPosition);
				screenPosition += _camera->getMapOffset();
				screenPosition.y += 2; // based on vanilla soldier standHeight
				_arrow->blitNShade(
					surface,
					screenPosition.x + (_spriteWidth / 2) - (_arrow->getWidth() / 2),
					screenPosition.y - _arrow->getHeight() + getArrowBobForFrame(_animFrame),
					0);
			}
		}
	}

	// check if we got big explosions
	if (_explosionInFOV)
	{
		// big explosions cause the screen to flash as bright as possible before any explosions are actually drawn.
		// this causes everything to look like EGA for a single frame.
		if (_flashScreen)
		{
			for (int x = 0, y = 0; x < surface->getWidth() && y < surface->getHeight();)
			{
				Uint8 pixel = surface->getPixel(x, y);
				if (pixel)
				{
					pixel = (pixel & 0xF0) + 1; //avoid 0 pixel
					surface->setPixelIterative(&x, &y, pixel);
				}
			}
			_flashScreen = false;
		}
		else
		{
			for (const auto* explosion : _explosions)
			{
				_camera->convertVoxelToScreen(explosion->getPosition(), &bulletPositionScreen);
				if (explosion->isBig())
				{
					if (explosion->getCurrentFrame() >= 0)
					{
						tmpSurface = _game->getMod()->getSurfaceSet("X1.PCK")->getFrame(explosion->getCurrentFrame());
						Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x - (tmpSurface.getWidth() / 2), bulletPositionScreen.y - (tmpSurface.getHeight() / 2), 0, false, _nvColor);
					}
				}
				else if (explosion->isHit())
				{
					tmpSurface = _game->getMod()->getSurfaceSet("HIT.PCK")->getFrame(explosion->getCurrentFrame());
					Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x - 15, bulletPositionScreen.y - 25, 0, false, _nvColor);
				}
				else
				{
					tmpSurface = _game->getMod()->getSurfaceSet("SMOKE.PCK")->getFrame(explosion->getCurrentFrame());
					Surface::blitRaw(surface, tmpSurface, bulletPositionScreen.x - 15, bulletPositionScreen.y - 15, 0, false, _nvColor);
				}
			}
		}
	}

	surface->unlock();
}

/**
 * Handles mouse presses on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mousePress(Action *action, State *state)
{
	InteractiveSurface::mousePress(action, state);
	_camera->mousePress(action, state);
}

/**
 * Handles mouse releases on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mouseRelease(Action *action, State *state)
{
	InteractiveSurface::mouseRelease(action, state);
	_camera->mouseRelease(action, state);
}

/**
 * Handles keyboard presses on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::keyboardPress(Action *action, State *state)
{
	InteractiveSurface::keyboardPress(action, state);
	_camera->keyboardPress(action, state);
}

/**
 * Handles map vision toggle mode.
 */

void Map::enableNightVision()
{
	_nightVisionOn = true;
	_debugVisionMode = 0;
	persistToggles();
}

void Map::toggleNightVision()
{
	_nightVisionOn = !_nightVisionOn;
	_debugVisionMode = 0;
	persistToggles();
}

void Map::toggleDebugVisionMode()
{
	_debugVisionMode = (_debugVisionMode + 1) % 3;
	_nightVisionOn = false;
	persistToggles();
}

void Map::persistToggles()
{
	if (Options::oxceToggleNightVisionType == 2)
	{
		// persisted per campaign
		_game->getSavedGame()->setToggleNightVision(_nightVisionOn);
	}
	else if (Options::oxceToggleNightVisionType == 1)
	{
		// persisted per battle
		_save->setToggleNightVision(_nightVisionOn);
	}

	if (Options::oxceToggleBrightnessType == 2)
	{
		// persisted per campaign
		_game->getSavedGame()->setToggleBrightness(_debugVisionMode);
	}
	else if (Options::oxceToggleBrightnessType == 1)
	{
		// persisted per battle
		_save->setToggleBrightness(_debugVisionMode);
	}

	_save->setToggleBrightnessTemp(_debugVisionMode);
}

/**
 * Handles fade-in and fade-out shade modification
 * @param original tile/item/unit shade
 */

int Map::reShade(Tile *tile) const
{
	// when modders just don't know where to stop...
	if (_debugVisionMode > 0)
	{
		if (_debugVisionMode == 1)
		{
			// Reaver's tests
			return tile->getShade() / 2;
		}
		// Meridian's debug helper
		return 0;
	}

	// no night vision
	if (_nvColor == 0)
	{
		return tile->getShade();
	}

	// already bright enough
	if ((tile->getShade() <= NIGHT_VISION_SHADE))
	{
		return tile->getShade();
	}

	// hybrid night vision (local)
	for (const auto* bu : *_save->getUnits())
	{
		if (bu->getFaction() == FACTION_PLAYER && !bu->isOut())
		{
			if (Position::distance2dSq(tile->getPosition(), bu->getPosition()) <= bu->getMaxViewDistanceAtDarkSquared())
			{
				return tile->getShade() > _fadeShade ? _fadeShade : tile->getShade();
			}
		}
	}

	// hybrid night vision (global)
	return std::min(+NIGHT_VISION_MAX_SHADE, tile->getShade());
}

int Map::reShadeMinimap(int maxShade) const
{
	if (_debugVisionMode > 0)
	{
		if (_debugVisionMode == 1)
		{
			return maxShade / 2;
		}
		return 0;
	}

	if (_nvColor == 0)
	{
		return maxShade;
	}

	return std::min(+NIGHT_VISION_MAX_SHADE / 2, maxShade);
}

/**
 * Handles keyboard releases on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::keyboardRelease(Action *action, State *state)
{
	InteractiveSurface::keyboardRelease(action, state);
	_camera->keyboardRelease(action, state);
}

/**
 * Handles mouse over events on the map.
 * @param action Pointer to an action.
 * @param state State that the action handlers belong to.
 */
void Map::mouseOver(Action *action, State *state)
{
	InteractiveSurface::mouseOver(action, state);
	_camera->mouseOver(action, state);
	_mouseX = (int)action->getAbsoluteXMouse();
	_mouseY = (int)action->getAbsoluteYMouse();
	setSelectorPosition(_mouseX, _mouseY);
}


/**
 * Sets the selector to a certain tile on the map.
 * @param mx mouse x position.
 * @param my mouse y position.
 */
void Map::setSelectorPosition(int mx, int my)
{
	int oldX = _selectorX, oldY = _selectorY;
	const int vx = (mx * getViewWidth()) / std::max(1, getWidth());
	const int vy = (my * getViewHeight()) / std::max(1, getHeight());

	_camera->convertScreenToMap(vx, vy + _spriteHeight/4, &_selectorX, &_selectorY);

	if (oldX != _selectorX || oldY != _selectorY)
	{
		_redraw = true;
	}
}

/**
 * Handles animating tiles. 8 Frames per animation.
 * @param redraw Redraw the battlescape?
 */
void Map::animate(bool redraw)
{
	_save->nextAnimFrame();
	_animFrame = _save->getAnimFrame();

	// random ambient sounds
	{
		if (!_save->getAmbienceRandom().empty())
		{
			_save->decreaseCurrentAmbienceDelay();
			if (_save->getCurrentAmbienceDelay() <= 0)
			{
				_save->resetCurrentAmbienceDelay();
				_save->playRandomAmbientSound();
			}
		}
	}

	// animate tiles
	for (int i = 0; i < _save->getMapSizeXYZ(); ++i)
	{
		_save->getTile(i)->animate();
	}

	// animate vapor
	for (auto i : Collections::rangeValueLess(_vaporParticles.size()))
	{
		auto& v = _vaporParticles[i];
		int posX = i % _camera->getMapSizeX();
		int posY = i / _camera->getMapSizeX();

		Collections::removeIf(
			v,
			[&](Particle& p)
			{
				if (p.animate())
				{
					Position tileOffset = p.updateScreenPosition();
					if (tileOffset != Position(0,0,0))
					{
						addVaporParticle(Position(posX,posY,0) + tileOffset, p);
						return true;
					}
					return false;
				}
				else
				{
					return true;
				}
			}
		);
	}

	// init vapor vector
	for (auto i : Collections::rangeValueLess(_vaporParticlesInit.size()))
	{
		auto& vi = _vaporParticlesInit[i];
		auto& vDest = _vaporParticles[i];
		if (vi.empty())
		{
			continue;
		}

		if (vDest.empty())
		{
			vi.swap(vDest);
		}
		else
		{
			vDest.insert(std::begin(vDest), std::begin(vi), std::end(vi));
		}


		Collections::removeAll(vi);
	}

	for (auto& tilePar : _vaporParticles)
	{
		if (tilePar.empty())
		{
			Collections::removeAll(tilePar);
		}
		else
		{
			std::sort(std::begin(tilePar), std::end(tilePar), [](const Particle& a, const Particle& b){ return a.getLayerZ() < b.getLayerZ(); });
		}
	}

	// animate certain units (large flying units have a propulsion animation)
	for (auto* bu : *_save->getUnits())
	{
		const Position pos = bu->getPosition();

		// skip units that do not have position
		if (pos == TileEngine::invalid)
		{
			continue;
		}

		if (_save->getDepth() > 0)
		{
			bu->setFloorAbove(false);

			// make sure this unit isn't obscured by the floor above him, otherwise it looks weird.
			if (_camera->getViewLevel() > pos.z)
			{
				for (int z = std::min(_camera->getViewLevel(), _save->getMapSizeZ() - 1); z != pos.z; --z)
				{
					if (!_save->getTile(Position(pos.x, pos.y, z))->hasNoFloor(0))
					{
						bu->setFloorAbove(true);
						break;
					}
				}
			}
		}

		bu->breathe();
	}

	if (redraw) _redraw = true;
}

/**
 * Draws the rectangle selector.
 * @param pos Pointer to a position.
 */
void Map::getSelectorPosition(Position *pos) const
{
	pos->x = _selectorX;
	pos->y = _selectorY;
	pos->z = _camera->getViewLevel();
}

/**
 * Calculates the offset of a soldier, when it is walking in the middle of 2 tiles.
 * @param unit Pointer to BattleUnit.
 * @param offset Pointer to the offset to return the calculation.
 */
UnitWalkingOffset Map::calculateWalkingOffset(const BattleUnit *unit) const
{
	UnitWalkingOffset result = { };

	int offsetX[8] = { 1, 1, 1, 0, -1, -1, -1, 0 };
	int offsetY[8] = { 1, 0, -1, -1, -1, 0, 1, 1 };
	int phase = unit->getWalkingPhase() + unit->getDiagonalWalkingPhase();
	int dir = unit->getDirection();
	int midphase = 4 + 4 * (dir % 2);
	int endphase = 8 + 8 * (dir % 2);
	int size = unit->getArmor()->getSize();

	result.ScreenOffset.x = 0;
	result.ScreenOffset.y = 0;

	if (size > 1)
	{
		if (dir < 1 || dir > 5)
			midphase = endphase;
		else if (dir == 5)
			midphase = 12;
		else if (dir == 1)
			midphase = 5;
		else
			midphase = 1;
	}
	if (unit->getVerticalDirection())
	{
		midphase = 4;
		endphase = 8;
	}
	else if ((unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING))
	{
		if (phase < midphase)
		{
			result.ScreenOffset.x = phase * 2 * offsetX[dir];
			result.ScreenOffset.y = - phase * offsetY[dir];
		}
		else
		{
			result.ScreenOffset.x = (phase - endphase) * 2 * offsetX[dir];
			result.ScreenOffset.y = - (phase - endphase) * offsetY[dir];
		}
	}

	result.NormalizedMovePhase = endphase == 16 ? phase : phase * 2;

	// If we are walking in between tiles, interpolate it's terrain level.
	if (unit->getStatus() == STATUS_WALKING || unit->getStatus() == STATUS_FLYING)
	{
		const Position posCurr = unit->getPosition();
		const Position posDest = unit->getDestination();
		const Position posLast = unit->getLastPosition();
		if (phase < midphase)
		{
			int fromLevel = getTerrainLevel(posCurr, size);
			int toLevel = getTerrainLevel(posDest, size);
			if (posCurr.z > posDest.z)
			{
				// going down a level, so toLevel 0 becomes +24, -8 becomes  16
				toLevel += Position::TileZ*(posCurr.z - posDest.z);
			}
			else if (posCurr.z < posDest.z)
			{
				// going up a level, so toLevel 0 becomes -24, -8 becomes -16
				toLevel = -Position::TileZ*(posDest.z - posCurr.z) + abs(toLevel);
			}
			result.TerrainLevelOffset = Interpolate(fromLevel, toLevel, phase, endphase);
		}
		else
		{
			// from phase 4 onwards the unit behind the scenes already is on the destination tile
			// we have to get it's last position to calculate the correct offset
			int fromLevel = getTerrainLevel(posLast, size);
			int toLevel = getTerrainLevel(posDest, size);
			if (posLast.z > posDest.z)
			{
				// going down a level, so fromLevel 0 becomes -24, -8 becomes -32
				fromLevel -= Position::TileZ*(posLast.z - posDest.z);
			}
			else if (posLast.z < posDest.z)
			{
				// going up a level, so fromLevel 0 becomes +24, -8 becomes 16
				fromLevel = Position::TileZ*(posDest.z - posLast.z) - abs(fromLevel);
			}
			result.TerrainLevelOffset = Interpolate(fromLevel, toLevel, phase, endphase);
		}
	}
	else
	{
		result.TerrainLevelOffset = getTerrainLevel(unit->getPosition(), size);
	}
	result.ScreenOffset.y += result.TerrainLevelOffset;
	return result;
}


/**
  * Terrainlevel goes from 0 to -24. For a larger sized unit, we need to pick the highest terrain level, which is the lowest number...
  * @param pos Position.
  * @param size Size of the unit we want to get the level from.
  * @return terrainlevel.
  */
int Map::getTerrainLevel(const Position& pos, int size) const
{
	int lowestlevel = 0;

	for (int x = 0; x < size; x++)
	{
		for (int y = 0; y < size; y++)
		{
			int l = _save->getTile(pos + Position(x,y,0))->getTerrainLevel();
			if (l < lowestlevel)
				lowestlevel = l;
		}
	}

	return lowestlevel;
}

/**
 * Sets the 3D cursor to selection/aim mode.
 * @param type Cursor type.
 * @param size Size of cursor.
 */
void Map::setCursorType(CursorType type, int size)
{
	// reset cursor indicator cache
	_cacheActiveWeaponUfopediaArticleUnlocked = -1;
	_cacheIsCtrlPressed = false;
	_cacheCursorPosition = TileEngine::invalid;
	_cacheHasLOS = -1;

	_cursorType = type;
	if (_cursorType == CT_NORMAL)
		_cursorSize = size;
	else
		_cursorSize = 1;
}

/**
 * Gets the cursor type.
 * @return cursor type.
 */
CursorType Map::getCursorType() const
{
	return _cursorType;
}

/**
 * Puts active projectile sprites on the map.
 * @param projectiles Projectiles to place.
 */
void Map::setProjectiles(std::vector<Projectile*> projectiles)
{
	const bool wasEmpty = _projectiles.empty();
	_projectiles = std::move(projectiles);
	if (wasEmpty && !_projectiles.empty() && Options::battleSmoothCamera)
	{
		_launch = true;
	}
}

/**
 * Hands off-map pellets over to fly out on their own while the next turn or shot goes on.
 * @param strays Projectile vector 
 */
/// Hands off-map pellets over to fly out on their own while the next turn or shot goes on.
void Map::addStrays(std::vector<Projectile*> &strays)
{
	_strays.insert(_strays.end(), strays.begin(), strays.end());
	strays.clear();
}

/**
 * Advances off-map stray projectiles in the background and deletes them once
 * they reach the end of their trajectories.
 */
void Map::moveStrays()
{
	if (_strays.empty())
	{
		_strayTick = 0;
		return;
	}
	const Uint32 now = SDL_GetTicks();
	const int steps = _strayTick ? std::min(4, (int)((now - _strayTick) * 60 / 1000)) : 1;
	if (steps <= 0)
		return;
	_strayTick = now;
	for (size_t i = 0; i < _strays.size();)
	{
		bool alive = true;
		for (int s = 0; s < steps && alive; ++s)
		{
			alive = _strays[i]->move();
		}
		if (!alive)
		{
			delete _strays[i];
			_strays[i] = _strays.back();
			_strays.pop_back();
		}
		else
		{
			++i;
		}
	}
}
/**
 * Animate explosions animation (transfered from ExplosionBState::think())
 */
void Map::animateExplosions()
{
	if (_explosions.empty())
	{
		_explosionTick = 0;
		return;
	}

	const Uint32 now = SDL_GetTicks();
	if (_explosionTick && now - _explosionTick < 50) // -> DEFAULT_ANIM_SPEED / 2
	{
		return;
	}
	_explosionTick = now;

	for (auto it = _explosions.begin(); it != _explosions.end();)
	{
		if (!(*it)->animate())
		{
			delete *it;
			it = _explosions.erase(it);
		}
		else
		{
			++it;
		}
	}
	_redraw = true;
}

/**
 * Add new vapor particle.
 * @param pos Tile position of particle.
 * @param particle Particle to add.
 */
void Map::addVaporParticle(Position pos, Particle particle)
{
	if ((int)(_transparencies->size()) < (particle.getColor() + 1) * Mod::TransparenciesOpacityLevels * Mod::TransparenciesPaletteColors)
	{
		return;
	}
	if (pos.x >= _camera->getMapSizeX() || pos.y >= _camera->getMapSizeY())
	{
		return;
	}
	if (pos.x < 0 || pos.y < 0)
	{
		return;
	}

	auto& v = _vaporParticlesInit[_camera->getMapSizeX() * pos.y + pos.x];

	// as there will usually be more than one Particle, we prepare more space
	if (v.capacity() < 64)
	{
		v.reserve(64);
	}

	v.push_back(particle);
}

/**
 * Get all vapor for tile.
 * @param tile current tile.
 * @param topLayer if tile is top visible layer, if true then will return particles belongs to upper tiles.
 * @return range of particles that should be drawn.
 */
Collections::Range<const Particle*> Map::getVaporParticle(const Tile* tile, int topLayer) const
{
	Position pos = tile->getPosition();
	auto& v = _vaporParticles[_camera->getMapSizeX() * pos.y + pos.x];
	int startZ = pos.z * Particle::LayerAccuracy + (topLayer & 1);
	int endZ = startZ + Particle::LayerAccuracy / 2;
	auto* s = std::partition_point(v.data(), v.data() + v.size(), [&](const Particle& a){ return a.getLayerZ() < startZ; });
	auto* e = (topLayer & 2) ? v.data() + v.size() : std::partition_point(s, v.data() + v.size(), [&](const Particle& a){ return a.getLayerZ() < endZ; });
	return Collections::Range{ s, e };
}

/**
 * Gets a list of explosion sprites on the map.
 * @return A list of explosion sprites.
 */
std::list<Explosion*> *Map::getExplosions()
{
	return &_explosions;
}

/**
 * Gets the pointer to the camera.
 * @return Pointer to camera.
 */
Camera *Map::getCamera()
{
	return _camera;
}

/**
 * Timers only work on surfaces so we have to pass this on to the camera object.
 */
void Map::scrollMouse()
{
	_camera->scrollMouse();
}

/**
 * Timers only work on surfaces so we have to pass this on to the camera object.
 */
void Map::scrollKey()
{
	_camera->scrollKey();
}

/**
 * Modify the fade shade level if fade's in progress.
 */
void Map::fadeShade()
{
	bool hold = SDL_GetKeyState(NULL)[Options::keyNightVisionHold];
	if ((_nightVisionOn && !hold) || (!_nightVisionOn && hold))
	{
		_nvColor = Options::oxceNightVisionColor;
		_save->setToggleNightVisionTemp(true);
		_save->setToggleNightVisionColorTemp(_nvColor);
		if (_fadeShade > NIGHT_VISION_SHADE) // 0 = max brightness
		{
			--_fadeShade;
		}
	}
	else
	{
		if (_nvColor != 0)
		{
			if (_fadeShade < _save->getGlobalShade())
			{
				// gradually fade away
				++_fadeShade;
			}
			else
			{
				// and at the end turn off night vision
				_nvColor = 0;
				_save->setToggleNightVisionTemp(false);
				_save->setToggleNightVisionColorTemp(0);
			}
		}
	}
}

/**
 * Gets a list of waypoints on the map.
 * @return A list of waypoints.
 */
std::vector<Position> *Map::getWaypoints()
{
	return &_waypoints;
}

/**
 * Sets mouse-buttons' pressed state.
 * @param button Index of the button.
 * @param pressed The state of the button.
 */
void Map::setButtonsPressed(Uint8 button, bool pressed)
{
	setButtonPressed(button, pressed);
}

/**
 * Sets the unitDying flag.
 * @param flag True if the unit is dying.
 */
void Map::setUnitDying(bool flag)
{
	_unitDying = flag;
}

/**
 * Updates the selector to the last-known mouse position.
 */
void Map::refreshSelectorPosition()
{
	setSelectorPosition(_mouseX, _mouseY);
}

/**
 * Special handling for setting the height of the map viewport.
 * @param height the new base screen height.
 */
void Map::setHeight(int height)
{
	Surface::setHeight(height);
	_visibleMapHeight = height - _iconHeight;
	_message->setHeight((_visibleMapHeight < 200)? _visibleMapHeight : 200);
	_message->setY((_visibleMapHeight - _message->getHeight()) / 2);
	setViewResolution(getWidth(), height, true);
}

/**
 * Special handling for setting the width of the map viewport.
 * @param width the new base screen width.
 */
void Map::setWidth(int width)
{
	int dX = width - getWidth();
	Surface::setWidth(width);
	_message->setX(_message->getX() + dX / 2);
	setViewResolution(width, getHeight(), true);
}
/* Set updated Map resolution after zoom hotkey
* @param viewW actual Map width
* @param viewH actual Map height
* @param reset need to reset graphic filter (default false).
*/
void Map::setViewResolution(int viewW, int viewH, bool reset)
{
	viewW = std::max(1, viewW);
	viewH = std::max(1, viewH);

	const int oldW = getViewWidth();
	const int oldVisH = getVisibleMapHeight();

	_viewWidth = viewW;
	_viewHeight = viewH;
	if (_game && _game->getScreen())
	{
		_game->getScreen()->setMapSurface(nullptr);
	}
	delete _zoomSurface;
	_zoomSurface = nullptr;

	if (!reset)
	{
		_zoomSurface = new Surface(_viewWidth, _viewHeight);
		_zoomSurface->setPalette(getPalette());
		SDL_Color marker = {1, 0, 1, 0};
		SDL_SetColors(_zoomSurface->getSurface(), &marker, 253, 1);
		if (_game && _game->getScreen())
		{
			_game->getScreen()->setMapSurface(_zoomSurface->getSurface());
		}
	}

	const int newW = getViewWidth();
	const int newVisH = getVisibleMapHeight();
	if (_camera)
	{
		_camera->resize();
		_camera->jumpXY((newW - oldW) / 2, (newVisH - oldVisH) / 2);
	}
	refreshSelectorPosition();
	_redraw = true;
}

/**
 * Get the hidden movement screen's vertical position.
 * @return the vertical position of the hidden movement window.
 */
int Map::getMessageY() const
{
	return _message->getY();
}

/**
 * Get the icon height.
 */
int Map::getIconHeight() const
{
	return _iconHeight;
}

/**
 * Get the icon width.
 */
int Map::getIconWidth() const
{
	return _iconWidth;
}

/**
 * Returns the angle(left/right balance) of a sound effect,
 * based off a map position.
 * @param pos the map position to calculate the sound angle from.
 * @return the angle of the sound (280 to 440).
 */
int Map::getSoundAngle(const Position& pos) const
{
	int midPoint = getWidth() / 2;
	Position relativePosition;

	_camera->convertMapToScreen(pos, &relativePosition);
	// cap the position to the screen edges relative to the center,
	// negative values indicating a left-shift, and positive values shifting to the right.
	relativePosition.x = Clamp((relativePosition.x + _camera->getMapOffset().x) - midPoint, -midPoint, midPoint);

	// convert the relative distance to a relative increment of an 80 degree angle
	// we use +- 80 instead of +- 90, so as not to go ALL the way left or right
	// which would effectively mute the sound out of one speaker.
	// since Mix_SetPosition uses modulo 360, we can't feed it a negative number, so add 360 instead.
	return 360 + (relativePosition.x / (midPoint / 80.0));
}

/**
 * Reset the camera smoothing bool.
 */
void Map::resetCameraSmoothing()
{
	_smoothingEngaged = false;
}

/**
 * Set the "explosion flash" bool.
 * @param flash should the screen be rendered in EGA this frame?
 */
void Map::setBlastFlash(bool flash)
{
	_flashScreen = flash;

	// Meridian: no frikin flashing!!
	_flashScreen = false;
}

/**
 * Checks if the screen is still being rendered in EGA.
 * @return if we are still in EGA mode.
 */
bool Map::getBlastFlash() const
{
	return _flashScreen;
}

/**
 * Resets obstacle markers.
 */
void Map::resetObstacles(void)
{
	for (int z = 0; z < _save->getMapSizeZ(); z++)
		for (int y = 0; y < _save->getMapSizeY(); y++)
			for (int x = 0; x < _save->getMapSizeX(); x++)
			{
				Tile *tile = _save->getTile(Position(x, y, z));
				if (tile) tile->resetObstacle();
			}
	_showObstacles = false;
}

/**
 * Enables obstacle markers.
 */
void Map::enableObstacles(void)
{
	_showObstacles = true;
	if (_obstacleTimer)
	{
		_obstacleTimer->stop();
		_obstacleTimer->start();
	}
}

/**
 * Disables obstacle markers.
 */
void Map::disableObstacles(void)
{
	_showObstacles = false;
	if (_obstacleTimer)
	{
		_obstacleTimer->stop();
	}
}

/**
 * Returns the selection/group marker index for a unit on the map.
 * @param unit Pointer to the BattleUnit to check.
 * @return Group number (> 0), -1 if selected without a group, or 0 if unselected.
 */
int Map::rtSelectionMarker(const BattleUnit* unit) const
{
	const BattlescapeGame* game = _save->getBattleState() ? _save->getBattleGame() : nullptr;
	if (unit == _save->getSelectedUnit())
	{
		const int group = unit->getRtGroup();
		return group > 0 ? group : -1;
	}
	if (game && game->rtIsSelected(unit))
	{
		const int group = unit->getRtGroup();
		return group > 0 ? group : -1;
	}
	return 0;
}

/**
 * Updates the visibility and screen coordinates of the real-time selection drag box,
 * converting window mouse coordinates to virtual map viewport coordinates.
 * @param visible Whether the selection box should be drawn.
 * @param x1 Starting X coordinate in screen space.
 * @param y1 Starting Y coordinate in screen space.
 * @param x2 Ending X coordinate in screen space.
 * @param y2 Ending Y coordinate in screen space.
 */
void Map::setRtSelectionBox(bool visible, int x1, int y1, int x2, int y2)
{
	// Convert screen mouse coordinates to virtual surface coordinates (supports map zoom)
	const int vx1 = (x1 * getViewWidth()) / std::max(1, getWidth());
	const int vy1 = (y1 * getViewHeight()) / std::max(1, getHeight());
	const int vx2 = (x2 * getViewWidth()) / std::max(1, getWidth());
	const int vy2 = (y2 * getViewHeight()) / std::max(1, getHeight());
	if (_rtBoxVisible != visible || _rtBoxX1 != vx1 || _rtBoxY1 != vy1 || _rtBoxX2 != vx2 || _rtBoxY2 != vy2)
	{
		_rtBoxVisible = visible;
		_rtBoxX1 = vx1;
		_rtBoxY1 = vy1;
		_rtBoxX2 = vx2;
		_rtBoxY2 = vy2;
		_redraw = true;
	}
}

/**
 * Sets the list of target tiles highlighted for a real-time group movement formation
 * and triggers a map redraw if the selection changed.
 * @param tiles Vector of tile positions to highlight (empty to clear).
 */
void Map::setRtDrawnTiles(const std::vector<Position>& tiles)
{
	if (_rtDrawnTiles != tiles)
	{
		_rtDrawnTiles = tiles;
		_redraw = true;
	}
}

/**
 * Calculates the screen-space center coordinates of a unit, accounting for
 * camera offset, walking interpolation, and unit height.
 * @param unit Pointer to the BattleUnit.
 * @param x Reference to receive the screen X coordinate.
 * @param y Reference to receive the screen Y coordinate.
 * @return True if the unit is active on the map and coordinates were computed.
 */
bool Map::getUnitScreenCenter(const BattleUnit* unit, int& x, int& y) const
{
	if (!unit || unit->isOut())
	{
		return false;
	}
	Position screen;
	_camera->convertMapToScreen(unit->getPosition(), &screen);
	screen += _camera->getMapOffset();
	UnitWalkingOffset walk = calculateWalkingOffset(unit);
	x = screen.x + walk.ScreenOffset.x + _spriteWidth / 2;
	y = screen.y + walk.ScreenOffset.y + _spriteHeight / 2 - unit->getHeight() / 2;
	return true;
}

/**
 * Renders elliptical shadows cast by floating and grounded units onto a tile's
 * floor, stairs, or objects without double-darkening overlapping shadow regions.
 * @param surface Target surface to draw onto.
 * @param tile Pointer to the current tile being rendered.
 * @param mapPosition Tile coordinates in map space.
 * @param screenPosition Top-left screen coordinates of the tile.
 */
void Map::drawTileShadow(Surface* surface, const Tile* tile, const Position& mapPosition, const Position& screenPosition)
{
	if (_floaterShadows.empty() || !tile->isDiscovered(O_FLOOR))
	{
		return;
	}

	const int tileCenterVx = mapPosition.x * Position::TileXY + 8;
	const int tileCenterVy = mapPosition.y * Position::TileXY + 8;
	int tileSurfaceZ = mapPosition.z * Position::TileZ - tile->getTerrainLevel();
	if (tile->getMapData(O_OBJECT))
	{
		const int objTopZ = _save->getTileEngine()->castedShade(
			Position(tileCenterVx, tileCenterVy, mapPosition.z * Position::TileZ + Position::TileZ - 1), nullptr);

		if (objTopZ > tileSurfaceZ)
		{
			tileSurfaceZ = objTopZ;
		}
	}
	else if (tile->hasNoFloor(_save))
	{
		return;
	}

	const int levelOffset = mapPosition.z * Position::TileZ - tileSurfaceZ;
	const int tileCx = screenPosition.x + _spriteWidth / 2;
	const int tileCy = screenPosition.y + _spriteHeight - _spriteWidth / 4 + levelOffset;

	struct ActiveShadow
	{
		int sx, sy, rx, rxSq;
	};
	ActiveShadow active[16]{};
	int activeCount = 0;

	for (const auto& sh : _floaterShadows)
	{
		if (activeCount >= 16)
			break;
		const int casterVoxelZ = sh.casterTile.z * Position::TileZ + sh.caster->getFloatHeight();
		if (tileSurfaceZ > casterVoxelZ + 4 || casterVoxelZ - tileSurfaceZ > 120)
			continue;

		if (sh.shadowVoxel.z > tileSurfaceZ + 8)
			continue;

		const int maxRange = sh.radiusVoxels + 12;
		if (std::abs(tileCenterVx - sh.shadowVoxel.x) > maxRange || std::abs(tileCenterVy - sh.shadowVoxel.y) > maxRange)
			continue;

		if (tileSurfaceZ < casterVoxelZ - 8)
		{
			const int hitZ = _save->getTileEngine()->castedShade(Position(tileCenterVx, tileCenterVy, casterVoxelZ - 4), nullptr);
			if (std::abs(hitZ - tileSurfaceZ) > 8)
				continue;
		}

		Position shScreen;
		_camera->convertVoxelToScreen(Position(sh.shadowVoxel.x, sh.shadowVoxel.y, tileSurfaceZ), &shScreen);
		const int rx = std::max(4, sh.radiusVoxels);
		active[activeCount++] = {shScreen.x, shScreen.y + 4, rx, rx * rx};
	}

	if (activeCount == 0)
		return;

	const bool unevenSurface = (tile->getTerrainLevel() != 0 || tile->getMapData(O_OBJECT) != nullptr);
	int gridZ[4][4];
	if (unevenSurface)
	{
		const int baseVx = mapPosition.x * Position::TileXY;
		const int baseVy = mapPosition.y * Position::TileXY;
		const int traceTopZ = mapPosition.z * Position::TileZ + Position::TileZ - 1;
		for (int gx = 0; gx < 4; ++gx)
		{
			for (int gy = 0; gy < 4; ++gy)
			{
				gridZ[gx][gy] = _save->getTileEngine()->castedShade(
					Position(baseVx + gx * 4 + 2, baseVy + gy * 4 + 2, traceTopZ),
					nullptr);
			}
		}
	}

	for (int dx = -15; dx <= 15; ++dx)
	{
		const int px = tileCx + dx;
		if (px < 0 || px >= surface->getWidth())
			continue;

		const int halfH = 7 - std::abs(dx) / 2;
		for (int py = tileCy - halfH; py <= tileCy + halfH; ++py)
		{
			if (py < 0 || py >= surface->getHeight())
				continue;

			const Uint8 below = surface->getPixel(px, py);
			if (below == 0 || below == 253)
				continue;

			int zShift = 0;
			if (unevenSurface)
			{
				const int localDy = py - tileCy + 7;
				const int vx = Clamp(localDy + dx / 2, 0, 15);
				const int vy = Clamp(localDy - dx / 2, 0, 15);
				zShift = tileSurfaceZ - gridZ[vx / 4][vy / 4];
			}

			for (int i = 0; i < activeCount; ++i)
			{
				const int relX = px - active[i].sx;
				if (std::abs(relX) > active[i].rx)
					continue;
				const int relY = ((py - zShift) - active[i].sy) * 2;
				if (relX * relX + relY * relY <= active[i].rxSq)
				{
					Uint8 shaded = (below & 0xF0) | std::min(15, (below & 0x0F) + 1);
					if (shaded == 253)
						shaded = 252;
					surface->setPixel(px, py, shaded);
					break;
				}
			}
		}
	}
}

// Get unit group folowing marker
Surface* Map::rtGetMarker()
{
	if (!_rtMarker)
	{
		_rtMarker = new Surface(26, 14);
		_rtMarker->setPalette(getPalette());
		_rtMarker->setAlpha(50);
		_rtMarker->lock();
		const Uint8 edgeColor = Palette::blockOffset(1) + 4;
		const Uint8 fillColor = Palette::blockOffset(1) + 2;

		for (int y = 0; y < 14; ++y)
		{
			const int half = (y < 7) ? (y * 2 + 1) : ((13 - y) * 2 + 1);
			for (int x = 13 - half; x < 13 + half; ++x)
			{
				const bool edge = (x == 13 - half || x == 12 + half || y == 0 || y == 13);
				_rtMarker->setPixel(x, y, edge ? edgeColor : fillColor);
			}
		}
		_rtMarker->unlock();
	}
	return _rtMarker;
}

/**
 * @Draw Occluded by obstacles unit silhouettes 
 * @param surface Unit surface for handling
 */

void Map::drawOccludedSilhouettes(Surface* surface)
{
	static Surface silSurf(64, 80);
	silSurf.setPalette(getPalette());
	UnitSprite silSprite(&silSurf, _game->getMod(), _save, _animFrame, _save->getDepth() != 0, _isTFTD ? ArrowColorsTFTD[1] : ArrowColorsUFO[1], _isTFTD ? ArrowColorsTFTD[2] : ArrowColorsUFO[2]);
	for (BattleUnit* bu : *_save->getUnits())
	{
		if (!bu || bu->isOut() || !(bu->getVisible() || _save->getDebugMode()))
			continue;

		const Position pos = bu->getPosition();

		if (pos == TileEngine::invalid || pos.z > _camera->getViewLevel())
			continue;
		const bool isSameLvl = pos.z == _camera->getViewLevel();
		if (_camera->getShowSingleLayer() && !isSameLvl)
			continue;

		const int animFrameOff = _animFrame + bu->getId();
		Position baseScreen;
		_camera->convertMapToScreen(pos, &baseScreen);
		baseScreen += _camera->getMapOffset();
		UnitWalkingOffset walkOff = calculateWalkingOffset(bu);

		if (Options::floatUnitBobNShade && Options::floatUnitBobNShade != 2 && bu->isFloating() && bu->getArmor()->canFloatBob())
		{
			walkOff.ScreenOffset.y += getArrowBobForFrame((animFrameOff) * (bu->isSmallUnit() ? 0.5 : 0.45)) - 1;
		}

		const int size = bu->getArmor()->getSize();
		const int anchorX = (size > 1) ? 16 : 16; // Left offset for wide unit and item sprites
		const int anchorY = 16;                   // Top offset for tall and floating units

		const int drawX = baseScreen.x + walkOff.ScreenOffset.x;
		const int drawY = baseScreen.y + walkOff.ScreenOffset.y;

		// Off screen image clipping
		if (drawX + 48 < 0 || drawX - 16 >= surface->getWidth() || drawY + 48 < 0 || drawY - 16 >= surface->getHeight())
			continue;

		silSurf.clear();
		if (size == 1)
		{
			silSprite.draw(bu, 0, anchorX, anchorY, 0, GraphSubset(64, 80), false, true);
		}
		else
		{
			for (int dy = 0; dy < 2; ++dy)
			{
				for (int dx = 0; dx < 2; ++dx)
				{
					Position partScreen{};
					_camera->convertMapToScreen(pos + Position(dx, dy, 0), &partScreen);
					partScreen += _camera->getMapOffset();
					int ox = (partScreen.x - baseScreen.x) + anchorX;
					int oy = (partScreen.y - baseScreen.y) + anchorY;
					silSprite.draw(bu, dx + dy * 2, ox, oy, 0, GraphSubset(64, 80), false, true);
				}
			}
		}

		const Tile* unitTile = _save->getTile(pos);
		const bool isDarkTile = unitTile && (reShade(const_cast<Tile*>(unitTile)) > 10);
		const int occludedDarken = 4; // Shade difference between occluded and opened unit part (0 - 7)

		silSurf.lock();
		bool hasSilhouette = false;
		const int surfW = surface->getWidth();
		const int surfH = surface->getHeight();
		const Uint16 expectedId = static_cast<Uint16>(bu->getId() + 1);

		const int minSx = (size > 1) ? 0 : 8;
		const int maxSx = (size > 1) ? 64 : 56;
		const int minSy = (size > 1) ? 0 : 8;
		const int maxSy = (size > 1) ? 80 : 58;

		for (int sy = minSy; sy < maxSy; ++sy)
		{
			const int screenY = drawY - anchorY + sy;
			if (screenY < 0 || screenY >= surfH)
				continue;

			Uint8* silRow = silSurf.getRaw(0, sy);
			const Uint16* idRow = _unitIdBuffer.data() + screenY * _unitIdW;

			for (int sx = minSx; sx < maxSx; ++sx)
			{
				const Uint8 unitPx = silRow[sx];
				if (unitPx == 0)
					continue;

				const int screenX = drawX - anchorX + sx;
				if (screenX < 0 || screenX >= surfW)
				{
					silRow[sx] = 0;
					continue;
				}

				const int baseShade = std::min(7, (unitPx & 0x0F) / 2 + 1);
				if (idRow[screenX] == expectedId)
				{
					if (isDarkTile)
					{	// Dark tile, but unit part is visible - make lighter
						silRow[sx] = 0x10 | baseShade;
						hasSilhouette = true;
					}
					else
					{	// Normal shade - do not place silhouette
						silRow[sx] = 0;
					}
				}
				else
				{	// Occluded part - make darker
					const int darkShade = std::min(15, baseShade + occludedDarken);
					silRow[sx] = 0x10 | darkShade;
					hasSilhouette = true;
				}
			}
		}
		silSurf.unlock();

		if (hasSilhouette)
		{
			int factionColor = 2; // yellow
			switch (bu->getFaction())
			{
				case FACTION_PLAYER:  factionColor = (_isTFTD ? 7 : 5); break; // green[UFO], blue-green[TFTD]
				case FACTION_HOSTILE: factionColor = (_isTFTD ? 12 : 3);	   // red
			}
			const int pulsate[8] = {0, 1, 2, 3, 4, 3, 2, 1};
			const int silhShade = pulsate[animFrameOff / 2 % 8];
			silSurf.setAlpha(isSameLvl ? 70 : 45);
			silSurf.blitNShade(surface, drawX - anchorX, drawY - anchorY, silhShade, false, factionColor);
		}
	}
}

}
