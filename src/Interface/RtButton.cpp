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
#include "RtButton.h"
#include <climits>
#include <algorithm>

namespace OpenXcom
{

namespace
{

/// An icon: '.' is empty, '#' dark, 'g' grey-green, 'l' light, 'r' red, 'y' yellow.
/// '#' and 'l' are drawn in the button's own (category-colored) dark/lightest ink tones,
/// so the same glyph definition looks right on a red, green, blue or yellow button.
struct GlyphDef
{
	int width, height;
	const char *rows[22];
};

/// The four button color categories, matching the colored boxes in the mock-up: red for the
/// reserve-shot buttons, green for melee, blue for the movement buttons, yellow for stance,
/// purple for the psi attacks (which take the place of the shot and melee buttons with a psi amp).
enum Category { CAT_RED, CAT_GREEN, CAT_BLUE, CAT_YELLOW, CAT_PURPLE, CAT_COUNT };

/// Which category each glyph's button belongs to (order must match RtButton::Glyph).
const Category GLYPH_CATEGORY[] =
{
	CAT_RED, CAT_RED, CAT_RED,     // aimed, snap, auto
	CAT_GREEN,                     // melee
	CAT_BLUE, CAT_BLUE, CAT_BLUE, CAT_BLUE, // tortoise, hare, kneel, flame
	CAT_YELLOW, CAT_YELLOW, CAT_YELLOW,     // aggressive, defensive, passive
	CAT_PURPLE, CAT_PURPLE, CAT_PURPLE,     // panic, mind control, psi attack
	CAT_GREEN,                              // melee (lying down, for the skill buttons)
};

/// Colors of each button category's bevel. The red ramp is lifted pixel-for-pixel from the
/// mod's own ICONS.PCK (the real reserve-shot button chrome); the other three are the same
/// ramp with its hue rotated to green/blue/yellow, so all four button colors read as a
/// consistent family while still carrying authentic brightness/contrast steps.
struct ColorRamp { int fill[3], pressedFill[3], light[3], shadow[3], dark[3], lightest[3]; };

const ColorRamp RAMPS[CAT_COUNT] =
{
	// fill             pressedFill       light             shadow            dark              lightest
	{ {184, 56, 56},   {156, 36, 36},   {208, 76, 76},   {168, 44, 44},   {140, 28, 28},   {236, 104, 104} }, // red
	{ { 99,184, 56},   { 76,156, 36},   {120,208, 76},   { 85,168, 44},   { 65,140, 28},   {148, 236, 104} }, // green
	{ { 56,116,184},   { 36, 92,156},   { 76,138,208},   { 44,102,168},   { 28, 80,140},   {104, 166, 236} }, // blue
	{ {184,154, 56},   {156,128, 36},   {208,177, 76},   {168,139, 44},   {140,114, 28},   {236, 205, 104} }, // yellow
	{ {148, 56,184},   {124, 36,156},   {170, 76,208},   {136, 44,168},   {112, 28,140},   {200, 104, 236} }, // purple
};

/// A button is drawn with this flat grey ramp instead of its category's colors while disabled
/// (the unit's current weapon in that hand doesn't support this action), to read as unselectable.
const ColorRamp DISABLED_RAMP =
	{ {128,128,128}, {108,108,108}, {150,150,150}, {118,118,118}, {98, 98, 98}, {178,178,178} };

const GlyphDef GLYPHS[] =
{
	// These four icons (aimed/snap/auto/kneel) are traced pixel-for-pixel from reference crops of
	// the real buttons (just the ink, not their original red-only bevel, since the bevel color
	// now follows the button's category instead): a soldier aiming, with 1/2/3 shot-count marks.
	{ 11, 7, {
		"ll.........",
		"lllll.....l",
		"lll##.....#",
		"ll#........",
		"l#l........",
		"l.l........",
		"#.#........",
	} }, // aimed: soldier aiming, 1 shot-count mark
	{ 10, 7, {
		".ll.......",
		".ll.......",
		"llllll...l",
		"llll##...#",
		"#l#l......",
		".l.l......",
		".#.#......",
	} }, // snap: soldier aiming, 2 shot-count marks
	{ 13, 7, {
		".ll..........",
		".ll..........",
		"llllll..l.l.l",
		"llll##..#.#.#",
		"#l#l.........",
		".l.l.........",
		".#.#.........",
	} }, // auto: soldier aiming, 3 shot-count marks
	{ 4, 22, {
		"..#.",
		".##.",
		".##.",
		"##l.",
		"##l.",
		"##l.",
		"##l.",
		".##.",
		".##.",
		".##.",
		".##.",
		".##.",
		"####",
		"####",
		".gg.",
		".gg.",
		".gg.",
		".gg.",
		".gg.",
		".##.",
		".##.",
		"....",
	} }, // melee
	{ 10, 10, {
		"..........",
		"..........",
		"..####....",
		".#lggl#...",
		"#lg##gl#.#",
		"#gllllg###",
		"##########",
		".##..##...",
		".##..##...",
		"..........",
	} }, // tortoise
	{ 10, 10, {
		".....#.#..",
		".....#.#..",
		".....#.#..",
		".....####.",
		"....#####g",
		".######...",
		"l#######..",
		".######...",
		".##.##....",
		"##...#....",
	} }, // hare
	{ 6, 8, {
		"..ll..",
		"..ll..",
		"..#ll.",
		"..lll.",
		".lll#.",
		".l#l..",
		"ll.lll",
		"##.###",
	} }, // kneel (traced from a reference crop of the real kneeling-soldier icon)
	{ 10, 10, {
		".....r....",
		"....rr....",
		"...rrr.r..",
		"..rryrrr..",
		".rryyyyrr.",
		".ryyyyyyr.",
		".ry#yy#yr.",
		".ry#yy#yr.",
		"..ry##yr..",
		"...rrrr...",
	} }, // flame
	{ 10, 7, {
		".r......r.",
		".rr....rr.",
		"..#....#..",
		"..........",
		".########.",
		".#......#.",
		"..........",
	} }, // aggressive: angry eyebrows (red, slanted down toward the nose), eyes, a clenched scowling mouth
	{ 10, 6, {
		"..######..",
		"..#llll#..",
		"..#l##l#..",
		"..#l##l#..",
		"...#ll#...",
		"....##....",
	} }, // defensive
	{ 10, 6, {
		"...rrrr...",
		"..r....r..",
		".r.###r.r.",
		".r.##r..r.",
		"..r#r..r..",
		"...rrrr...",
	} }, // passive
	// The psi attacks: the alien head with psi waves coming off it, as on the psi targeting cursor
	// (big dark eyes, the waves are bars which get taller further out). Mind control has red, glowing eyes,
	// the psi attack (damage) sends out red waves.
	{ 15, 6, {
		"l.....###.....l",
		"l.l..#lll#..l.l",
		"l.l.#lllll#.l.l",
		"l.l.###l###.l.l",
		"l.l..#lll#..l.l",
		"l.....#l#.....l",
	} }, // panic
	{ 15, 6, {
		"l.....###.....l",
		"l.l..#lll#..l.l",
		"l.l.#lllll#.l.l",
		"l.l.#rrlrr#.l.l",
		"l.l..#lll#..l.l",
		"l.....#l#.....l",
	} }, // mind control
	{ 15, 6, {
		"r.....###.....r",
		"r.r..#lll#..r.r",
		"r.r.#lllll#.r.r",
		"r.r.###l###.r.r",
		"r.r..#lll#..r.r",
		"r.....#l#.....r",
	} }, // psi attack
	{ 16, 5, {
		"....#...........",
		"gg.##lllllllll..",
		"ggg##llllllllll.",
		"gg.##lllllllll..",
		"....#...........",
	} }, // melee, lying down (a sword: grip, guard, blade), for the small skill buttons
};

/// The digits of the control group bar, 3x5 pixels.
const char *const DIGITS[10][5] =
{
	{ "lll", "l.l", "l.l", "l.l", "lll" },
	{ ".l.", "ll.", ".l.", ".l.", "lll" },
	{ "lll", "..l", "lll", "l..", "lll" },
	{ "lll", "..l", ".ll", "..l", "lll" },
	{ "l.l", "l.l", "lll", "..l", "..l" },
	{ "lll", "l..", "lll", "..l", "lll" },
	{ "lll", "l..", "lll", "l.l", "lll" },
	{ "lll", "..l", "..l", ".l.", ".l." },
	{ "lll", "l.l", "lll", "l.l", "lll" },
	{ "lll", "l.l", "lll", "..l", "lll" },
};

/// Finds the color of the palette which is closest to the given one.
Uint8 findColor(const SDL_Color *palette, int r, int g, int b)
{
	int best = 1;
	int bestDiff = INT_MAX;
	for (int i = 1; i < 256; ++i)
	{
		int diff = (r - palette[i].r) * (r - palette[i].r) + (g - palette[i].g) * (g - palette[i].g) + (b - palette[i].b) * (b - palette[i].b);
		if (diff < bestDiff)
		{
			bestDiff = diff;
			best = i;
		}
	}
	return (Uint8)best;
}

}

/**
 * Sets up the button.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param x X position in pixels.
 * @param y Y position in pixels.
 * @param glyph The icon on the button.
 * @param group Buttons of the same (non-zero) group work like radio buttons.
 * @param allowNone Can all the buttons of the group be released at once?
 * @param hand Which of the unit's two hands this button acts for (HAND_NONE if it isn't per-hand).
 */
RtButton::RtButton(int width, int height, int x, int y, Glyph glyph, int group, bool allowNone, Hand hand) : InteractiveSurface(width, height, x, y), _glyph(glyph), _group(group), _allowNone(allowNone), _hand(hand)
{
	// the button draws nothing until something marks it dirty; without this, a button that
	// is never pressed/released stays a blank, invisible square forever (it would only start
	// drawing the first time it was clicked), so force the first draw explicitly here.
	_redraw = true;
}

/**
 *
 */
RtButton::~RtButton()
{
}

/**
 * Presses or releases the button.
 * @param pressed True to press.
 */
void RtButton::setPressed(bool pressed)
{
	if (_pressed != pressed)
	{
		_pressed = pressed;
		_redraw = true;
	}
}

/**
 * Enables or disables the button. A disabled button can't be pressed (clicks on it are ignored),
 * is forced back to the unpressed state if it was pressed, and draws greyed out.
 * @param enabled True to make the button usable again.
 */
void RtButton::setEnabled(bool enabled)
{
	if (_enabled != enabled)
	{
		_enabled = enabled;
		if (!_enabled)
		{
			_pressed = false; // unselect it: the weapon in this hand no longer supports this action
		}
		_redraw = true;
	}
}

/**
 * Draws the button: a bevel (inverted while pressed, colored per its category) and the icon in the middle.
 */
void RtButton::draw()
{
	Surface::draw();
	const SDL_Color *palette = getPalette();

	const int w = getWidth(), h = getHeight();

	// the colors of this button's category (red/green/blue/yellow), or a flat grey while disabled
	// (the unit's current weapon in this hand doesn't support this action)
	const ColorRamp &ramp = _enabled ? RAMPS[GLYPH_CATEGORY[_glyph]] : DISABLED_RAMP;
	const Uint8 fill = findColor(palette, ramp.fill[0], ramp.fill[1], ramp.fill[2]);
	const Uint8 pressedFill = findColor(palette, ramp.pressedFill[0], ramp.pressedFill[1], ramp.pressedFill[2]);
	const Uint8 light = findColor(palette, ramp.light[0], ramp.light[1], ramp.light[2]);
	const Uint8 shadow = findColor(palette, ramp.shadow[0], ramp.shadow[1], ramp.shadow[2]);
	const Uint8 dark = findColor(palette, ramp.dark[0], ramp.dark[1], ramp.dark[2]);
	const Uint8 lightest = findColor(palette, ramp.lightest[0], ramp.lightest[1], ramp.lightest[2]);
	// the fixed accent colors used by a few hand-drawn glyphs (flame, aggressive face, passive), independent
	// of category - but while disabled they fall back to the grey ramp too, so nothing reads as "lit up"
	const Uint8 red = _enabled ? findColor(palette, 205, 85, 30) : dark;
	const Uint8 yellow = _enabled ? findColor(palette, 232, 200, 60) : lightest;

	drawRect(0, 0, w, h, _pressed ? pressedFill : fill);
	const Uint8 topLeft = _pressed ? shadow : light;
	const Uint8 bottomRight = _pressed ? light : shadow;
	drawRect(0, 0, w, 1, topLeft);
	drawRect(0, 0, 1, h, topLeft);
	drawRect(0, h - 1, w, 1, bottomRight);
	drawRect(w - 1, 0, 1, h, bottomRight);

	const GlyphDef &glyph = GLYPHS[_glyph];
	// the aiming soldier (aimed/snap/auto) is drawn a touch tall for its button, so nudge it down
	// a pixel to keep his head clear of the top bevel edge instead of centering it exactly.
	const int yBias = (_glyph == GLYPH_AIMED || _glyph == GLYPH_SNAP || _glyph == GLYPH_AUTO) ? 1 : 0;
	const int left = (w - glyph.width) / 2 + (_pressed ? 1 : 0);
	const int top = (h - glyph.height) / 2 + (_pressed ? 1 : 0) + yBias;
	for (int gy = 0; gy < glyph.height; ++gy)
	{
		for (int gx = 0; gx < glyph.width; ++gx)
		{
			Uint8 color;
			switch (glyph.rows[gy][gx])
			{
			case '#': color = dark; break;
			case 'g': color = shadow; break;
			case 'l': color = lightest; break;
			case 'r': color = red; break;
			case 'y': color = yellow; break;
			default: continue;
			}
			setPixel(left + gx, top + gy, color);
		}
	}
}

/**
 * Sets up the button of a control group.
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param x X position in pixels.
 * @param y Y position in pixels.
 * @param group The control group (1-10).
 */
RtGroupButton::RtGroupButton(int width, int height, int x, int y, int group) : InteractiveSurface(width, height, x, y), _group(group)
{
}

/**
 * The height of a control group button for that many soldiers: the row with the number (11 pixels), and above it a
 * row of dots for every three soldiers (6 pixels each, room for a selected dot's outline and a pixel between
 * outlines, and a pixel of space at the top).
 * @param soldiers The number of soldiers.
 * @return The height in pixels.
 */
int RtGroupButton::heightFor(int soldiers)
{
	const int rows = (soldiers + 2) / 3;
	return 11 + (rows > 0 ? rows * 6 + 1 : 0);
}

/**
 * Sets the soldiers' dots.
 * @param dots A Dot value per soldier.
 * @param blink Whether the flashing dots (panicking; under half the health with a fatal wound; just hit) are lit now.
 */
void RtGroupButton::setDots(const std::vector<int> &dots, bool blink)
{
	const bool flashing = std::any_of(dots.begin(), dots.end(), [](int dot)
		{
			const int state = dot & ~(DOT_HIT | DOT_SELECTED);
			return (dot & DOT_HIT) || state == DOT_CRITICAL || state == DOT_PANIC;
		});
	if (dots != _dots || (flashing && blink != _blink))
	{
		_dots = dots;
		_blink = blink;
		_redraw = true;
	}
}

/**
 * The soldier dot at a point of the button: each dot has a 6x6 pixel cell (the dot and the room for its outline).
 * @param x X in the button's pixels.
 * @param y Y in the button's pixels.
 * @return The index of the dot, or -1 if the point isn't on one.
 */
int RtGroupButton::dotAt(int x, int y) const
{
	if (x < 2 || y < 2)
	{
		return -1;
	}
	const int column = (x - 2) / 6, row = (y - 2) / 6;
	const int index = row * 3 + column;
	if (column > 2 || index >= (int)_dots.size())
	{
		return -1;
	}
	return index;
}

/**
 * Draws the button: a steel blue bevel like the interface's (inverted while the group is the selection), the
 * group's number on the left and the number of its soldiers on the right.
 */
void RtGroupButton::draw()
{
	Surface::draw();
	const SDL_Color *palette = getPalette();
	const int w = getWidth(), h = getHeight();
	const Uint8 fill = findColor(palette, _active ? 68 : 88, _active ? 84 : 104, _active ? 112 : 132);
	const Uint8 light = findColor(palette, 120, 136, 164);
	const Uint8 shadow = findColor(palette, 60, 72, 96);
	const Uint8 number = _active ? findColor(palette, 232, 200, 60) : findColor(palette, 208, 220, 236);
	const Uint8 count = findColor(palette, 160, 176, 200);

	drawRect(0, 0, w, h, fill);
	const Uint8 topLeft = _active ? shadow : light;
	const Uint8 bottomRight = _active ? light : shadow;
	drawRect(0, 0, w, 1, topLeft);
	drawRect(0, 0, 1, h, topLeft);
	drawRect(0, h - 1, w, 1, bottomRight);
	drawRect(w - 1, 0, 1, h, bottomRight);

	const int shift = _active ? 1 : 0;
	// the soldiers' dots, three in a row, the rows from the top down
	const Uint8 dotColors[] =
	{
		findColor(palette, 60, 200, 60),   // healthy
		findColor(palette, 140, 255, 140), // full time units and most of the health
		findColor(palette, 232, 200, 60),  // an enemy in sight
		findColor(palette, 136, 136, 136), // exhausted (low energy)
		findColor(palette, 240, 240, 240), // about to pass out (stun)
		findColor(palette, 136, 88, 40),   // out of ammo
		findColor(palette, 220, 40, 40),   // under half the health
		findColor(palette, 168, 72, 220),  // low morale
		findColor(palette, 168, 72, 220),  // panicking (flashing)
		findColor(palette, 60, 120, 236),  // a fatal wound, or burning
		findColor(palette, 220, 40, 40),   // under half the health with a fatal wound or burning (flashing)
		findColor(palette, 16, 16, 16),    // unconscious
	};
	const Uint8 hitColor = findColor(palette, 255, 140, 0); // just hit (flashing, in turn with the dot's own color)
	const Uint8 dotEdge = findColor(palette, 40, 48, 64);
	const Uint8 selectedOutline = findColor(palette, 200, 60, 140); // (a selected soldier's dot: pink)
	for (size_t i = 0; i < _dots.size(); ++i)
	{
		const bool hit = (_dots[i] & DOT_HIT) != 0;
		const bool selected = (_dots[i] & DOT_SELECTED) != 0;
		const int dot = _dots[i] & ~(DOT_HIT | DOT_SELECTED);
		if (dot < DOT_HEALTHY || dot > DOT_UNCONSCIOUS)
		{
			continue;
		}
		const int left = 3 + (int)(i % 3) * 6 + shift;
		const int dotTop = 3 + (int)(i / 3) * 6 + shift;
		if (selected)
		{
			// a 1 pixel frame around the dot (in the space between the dots), also while a flashing dot is off
			drawRect(left - 1, dotTop - 1, 5, 5, selectedOutline);
			drawRect(left, dotTop, 3, 3, fill);
		}
		Uint8 color = dotColors[dot];
		if (hit && _blink)
		{
			color = hitColor;
		}
		else if ((dot == DOT_CRITICAL || dot == DOT_PANIC) && !_blink)
		{
			continue;
		}
		drawRect(left, dotTop, 3, 3, color);
		setPixel(left + 2, dotTop + 2, dotEdge); // (a touch of shading)
	}

	// the number row, at the bottom
	const int top = h - 11 + 3 + shift;
	auto drawDigit = [&](int digit, int left, Uint8 color)
	{
		for (int gy = 0; gy < 5; ++gy)
		{
			for (int gx = 0; gx < 3; ++gx)
			{
				if (DIGITS[digit][gy][gx] == 'l')
				{
					setPixel(left + gx, top + gy, color);
				}
			}
		}
	};
	if (_group == 0)
	{
		drawRect(3 + shift, top + 2, 3, 1, number); // -: the soldiers without a group
	}
	else
	{
		drawDigit(_group % 10, 3 + shift, number);
	}
	// the number of soldiers, right aligned
	const int shown = std::min(_count, 99);
	int right = w - 3 + shift;
	if (shown >= 10)
	{
		drawDigit(shown % 10, right - 3, count);
		drawDigit(shown / 10, right - 7, count);
	}
	else
	{
		drawDigit(shown, right - 3, count);
	}
}

}
