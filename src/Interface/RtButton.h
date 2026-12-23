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
#include <vector>

namespace OpenXcom
{

/**
 * A button of the real time (RTS) battlescape interface.
 * It draws itself (a bevelled button in the style of the battlescape buttons, with a small
 * pixel art icon), so it needs no graphics from the mod. It can be pressed (toggled).
 */
class RtButton : public InteractiveSurface
{
public:
	/// The icons a button can show.
	enum Glyph
	{
		GLYPH_AIMED, GLYPH_SNAP, GLYPH_AUTO, GLYPH_MELEE,
		GLYPH_TORTOISE, GLYPH_HARE, GLYPH_KNEEL, GLYPH_FLAME,
		GLYPH_AGGRESSIVE, GLYPH_DEFENSIVE, GLYPH_PASSIVE,
		GLYPH_PANIC, GLYPH_MINDCONTROL, GLYPH_PSIATTACK,
		GLYPH_MELEE_SMALL
	};
	/// Which of a unit's weapons this button acts for: the left or right hand's, the special button's item or the
	/// psi button's psi amp (HAND_NONE for buttons that aren't per-weapon). The values match BattleUnit's hand numbers.
	/// HAND_SKILL_1...: the attack skills of the skill menu (BattleUnit::RT_FIRST_SKILL_HAND...).
	enum Hand { HAND_NONE, HAND_LEFT, HAND_RIGHT, HAND_SPECIAL, HAND_PSI, HAND_SKILL_1, HAND_SKILL_2, HAND_SKILL_3, HAND_SKILL_4, HAND_SKILL_5 };
private:
	Glyph _glyph;
	bool _pressed = false;
	int _group;
	bool _allowNone;
	Hand _hand;
	bool _enabled = true;
public:
	/// Creates the button.
	RtButton(int width, int height, int x, int y, Glyph glyph, int group = 0, bool allowNone = true, Hand hand = HAND_NONE);
	/// Cleans up the button.
	~RtButton();
	/// Which icon the button shows.
	Glyph getGlyph() const { return _glyph; }
	/// Changes the icon (the skill buttons show the kind of attack of the skill they stand for).
	void setGlyph(Glyph glyph) { if (_glyph != glyph) { _glyph = glyph; _redraw = true; } }
	/// Changes the group (a melee skill is a toggle of its own, the other attacks are one of the shot types).
	void setGroup(int group) { _group = group; }
	/// Is the button pressed?
	bool isPressed() const { return _pressed; }
	/// Presses or releases the button.
	void setPressed(bool pressed);
	/// Gets the group of buttons of which only one can be pressed (0 = the button is on its own).
	int getGroup() const { return _group; }
	/// Can all the buttons of the group be released?
	bool getAllowNone() const { return _allowNone; }
	/// Which hand's item this button acts on (HAND_NONE if it isn't tied to a hand).
	Hand getHand() const { return _hand; }
	/// Is the button usable? A disabled button draws greyed out, can't be pressed, and is forced unpressed.
	bool isEnabled() const { return _enabled; }
	/// Enables or disables the button (e.g. because the unit's current weapon in that hand doesn't support this action).
	void setEnabled(bool enabled);
	/// Draws the button.
	void draw() override;
};

/**
 * A button of the control group bar (above the battlescape interface): the number of a control group and how many
 * of its soldiers are left, drawn in the style of the real time buttons, with a dot for each soldier above them
 * showing how the soldier is doing (the button grows upwards with them). It looks pressed while all of that group is
 * selected (with other soldiers or not).
 */
class RtGroupButton : public InteractiveSurface
{
public:
	/// How a soldier is doing, from the least to the most important (unconscious: below a fatal wound).
	enum Dot { DOT_HEALTHY, DOT_FRESH, DOT_ENEMY_IN_SIGHT, DOT_EXHAUSTED, DOT_PASSING_OUT, DOT_OUT_OF_AMMO, DOT_NEAR_DEATH, DOT_LOW_MORALE, DOT_PANIC, DOT_FATAL_WOUND, DOT_CRITICAL, DOT_UNCONSCIOUS };
	/// Added to a Dot value: the soldier was just hit (the dot flashes orange).
	static const int DOT_HIT = 0x100;
	/// Added to a Dot value: the soldier is selected (the dot gets an outline).
	static const int DOT_SELECTED = 0x200;
	/// The width of a button: three dots in a row, 6 pixels apart, so the outlines of selected ones don't touch.
	static const int WIDTH = 21;
	/// The height of the button for that many soldiers (the row of the number, and a row of dots per three soldiers).
	static int heightFor(int soldiers);
private:
	int _group;
	int _count = 0;
	bool _active = false;
	std::vector<int> _dots;
	bool _blink = false;
public:
	/// Creates the button of a control group (1-10, group 10 shows 0, as its key; 0: the soldiers without a group, shows -).
	RtGroupButton(int width, int height, int x, int y, int group);
	/// The control group.
	int getGroup() const { return _group; }
	/// Sets how many soldiers the group has.
	void setCount(int count) { if (_count != count) { _count = count; _redraw = true; } }
	/// Shows the group as the selection (pressed), or not.
	void setActive(bool active) { if (_active != active) { _active = active; _redraw = true; } }
	/// Sets the soldiers' dots (Dot values), and whether the flashing ones are lit now.
	void setDots(const std::vector<int> &dots, bool blink);
	/// The soldier dot at a point of the button (in its own pixels), or -1 if there is none.
	int dotAt(int x, int y) const;
	/// Draws the button.
	void draw() override;
	/// Changes the control group.
	void setGroup(int group)
	{
		if (_group != group)
		{
			_group = group;
			_redraw = true;
		}
	}
};

}
