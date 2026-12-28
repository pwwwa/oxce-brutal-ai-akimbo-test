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
#include "OptionsAdvancedState.h"
#include <sstream>
#include "../Engine/Game.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleInterface.h"
#include "../Engine/LocalizedText.h"
#include "../Interface/Window.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/TextList.h"
#include "../Engine/Options.h"
#include "../Engine/Action.h"
#include <algorithm>

namespace OpenXcom
{

/**
 * Initializes all the elements in the Advanced Options window.
 * @param game Pointer to the core game.
 * @param origin Game section that originated this state.
 */
OptionsAdvancedState::OptionsAdvancedState(OptionsOrigin origin) : OptionsBaseState(origin)
{
	setCategory(_btnAdvanced);

	// Create objects
	_btnOXC = new TextButton(70, 16, 94, 8);
	_btnOXCE = new TextButton(70, 16, 168, 8);
	_btnOTHER = new TextButton(70, 16, 242, 8);
	_lstOptions = new TextList(200, 120, 94, 26);

	_owner = _btnOXC;

	_isTFTD = false;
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

	add(_btnOXC, "button", "advancedMenu");
	add(_btnOXCE, "button", "advancedMenu");
	add(_btnOTHER, "button", "advancedMenu");

	if (origin != OPT_BATTLESCAPE)
	{
		_greyedOutColor = _game->getMod()->getInterface("advancedMenu")->getElement("disabledUserOption")->color;
		add(_lstOptions, "optionLists", "advancedMenu");
	}
	else
	{
		_greyedOutColor = _game->getMod()->getInterface("battlescape")->getElement("disabledUserOption")->color;
		add(_lstOptions, "optionLists", "battlescape");
	}

	centerAllSurfaces();

	_btnOXC->setText(tr("STR_ENGINE_OXC"));
	_btnOXC->setGroup(&_owner);
	_btnOXC->onMousePress((ActionHandler)&OptionsAdvancedState::btnGroupPress, SDL_BUTTON_LEFT);

	_btnOXCE->setText(tr("STR_ENGINE_OXCE"));
	_btnOXCE->setGroup(&_owner);
	_btnOXCE->onMousePress((ActionHandler)&OptionsAdvancedState::btnGroupPress, SDL_BUTTON_LEFT);

	_btnOTHER->setText(tr("STR_ENGINE_BOXCE")); // rename in your fork
	_btnOTHER->setGroup(&_owner);
	_btnOTHER->onMousePress((ActionHandler)&OptionsAdvancedState::btnGroupPress, SDL_BUTTON_LEFT);
	_btnOTHER->setVisible(true); // enable in your fork

	// how much room do we need for YES/NO
	Text text = Text(100, 9, 0, 0);
	text.initText(_game->getMod()->getFont("FONT_BIG"), _game->getMod()->getFont("FONT_SMALL"), _game->getLanguage());
	text.setText(tr("STR_YES"));
	int yes = text.getTextWidth();
	text.setText(tr("STR_NO"));
	int no = text.getTextWidth();

	int rightcol = std::max(yes, no) + 2;
	int leftcol = _lstOptions->getWidth() - rightcol;

	// Set up objects
	_lstOptions->setAlign(ALIGN_RIGHT, 1);
	_lstOptions->setColumns(2, leftcol, rightcol);
	_lstOptions->setWordWrap(true);
	_lstOptions->setSelectable(true);
	_lstOptions->setBackground(_window);
	_lstOptions->onMouseClick((ActionHandler)&OptionsAdvancedState::lstOptionsClick, 0);
	_lstOptions->onMouseOver((ActionHandler)&OptionsAdvancedState::lstOptionsMouseOver);
	_lstOptions->onMouseOut((ActionHandler)&OptionsAdvancedState::lstOptionsMouseOut);

	_colorGroup = _lstOptions->getSecondaryColor();

	for (const auto& optionInfo : Options::getOptionInfo())
	{
		if (optionInfo.type() != OPTION_KEY && !optionInfo.description().empty())
		{
			if (optionInfo.category() == "STR_GENERAL")
			{
				_settingsGeneral[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_GEOSCAPE")
			{
				_settingsGeo[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_BASESCAPE")
			{
				_settingsBase[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_BATTLESCAPE")
			{
				_settingsBattle[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_BATTLERA")
			{
				_settingsBattleRA[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_AI")
			{
				_settingsAI[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_AUTO")
			{
				_settingsAuto[optionInfo.owner()].push_back(optionInfo);
			}
			else if (optionInfo.category() == "STR_AKIMBO_OPTIONS")
			{
				_settingsAkimbo[optionInfo.owner()].push_back(optionInfo);
			}
		}
	}
}

/**
 *
 */
OptionsAdvancedState::~OptionsAdvancedState()
{

}

/**
 * Refreshes the UI.
 */
void OptionsAdvancedState::init()
{
	OptionsBaseState::init();

	updateList();
}

/**
 * Fills the settings list based on category.
 */
void OptionsAdvancedState::updateList()
{
	const OptionOwner idx = (_owner == _btnOXC)
						  ? OPTION_OXC
		                  : (_owner == _btnOXCE) ? OPTION_OXCE : OPTION_OTHER;

	struct CategorySection
	{
		const char *title;
		const std::vector<OptionInfo> &optionInfo;
		int &minOff;
		int &maxOff;
	};

	CategorySection sections[] =
	{
		{"STR_GENERAL",			_settingsGeneral[idx],	_offsetGeneralMin,	_offsetGeneralMax},
		{"STR_GEOSCAPE",		_settingsGeo[idx],		_offsetGeoMin,		_offsetGeoMax},
		{"STR_BASESCAPE",		_settingsBase[idx],		_offsetBaseMin,		_offsetBaseMax},
		{"STR_BATTLESCAPE",		_settingsBattle[idx],	_offsetBattleMin,	_offsetBattleMax},
		{"STR_BATTLERA",		_settingsBattleRA[idx], _offsetBattleRAMin, _offsetBattleRAMax},
		{"STR_AI",				_settingsAI[idx],		_offsetAIMin,		_offsetAIMax},
		{"STR_AUTO",			_settingsAuto[idx],		_offsetAutoMin,		_offsetAutoMax},
		{"STR_AKIMBO_OPTIONS", _settingsAkimbo[idx],	_offsetAkimboMin,	_offsetAkimboMax},
	};

	_lstOptions->clearList();

	int row = -1;
	for (auto &section : sections)
	{
		section.minOff = -1;
		section.maxOff = -1;

		if (!section.optionInfo.empty())
		{
			if (row > -1)
			{
				_lstOptions->addRow(2, "", "");
				row++;
			}
			_lstOptions->addRow(2, tr(section.title).c_str(), "");
			row++;
			section.minOff = row;
			_lstOptions->setCellColor(section.minOff, 0, _colorGroup);
			addSettings(section.optionInfo);
			row += static_cast<int>(section.optionInfo.size());
			section.maxOff = row;
		}
	}
}

/**
 * Adds a bunch of settings to the list.
 * @param settings List of settings.
 */
void OptionsAdvancedState::addSettings(const std::vector<OptionInfo> &settings)
{
	auto& fixeduserOptions = _game->getMod()->getFixedUserOptions();
	for (const auto& optionInfo : settings)
	{
		std::string name = tr(optionInfo.description());
		std::string value;
		if (optionInfo.type() == OPTION_BOOL)
		{
			value = *optionInfo.asBool() ? tr("STR_YES") : tr("STR_NO");
		}
		else if (optionInfo.type() == OPTION_INT)
		{
			std::ostringstream ss;
			ss << *optionInfo.asInt();
			value = ss.str();
		}
		_lstOptions->addRow(2, name.c_str(), value.c_str());
		// grey out fixed options
		auto search = fixeduserOptions.find(optionInfo.id());
		if (search != fixeduserOptions.end())
		{
			_lstOptions->setRowColor(_lstOptions->getLastRowIndex(), _greyedOutColor);
		}
	}
}

/**
 * Gets the currently selected setting.
 * @param sel Selected row.
 * @return Pointer to option, NULL if none selected.
 */
OptionInfo *OptionsAdvancedState::getSetting(size_t sel)
{
	int selInt = sel;
	OptionOwner idx = _owner == _btnOXC ? OPTION_OXC : _owner == _btnOXCE ? OPTION_OXCE : OPTION_OTHER;

	struct SettingRange
	{
		std::vector<OptionInfo> &optionVec;
		int minOffset;
		int maxOffset;
	};

	const SettingRange settings[] =
	{
		{_settingsGeneral[idx],  _offsetGeneralMin,  _offsetGeneralMax},
		{_settingsGeo[idx],		 _offsetGeoMin,		 _offsetGeoMax},
		{_settingsBase[idx],	 _offsetBaseMin,	 _offsetBaseMax},
		{_settingsBattle[idx],	 _offsetBattleMin,	 _offsetBattleMax},
		{_settingsBattleRA[idx], _offsetBattleRAMin, _offsetBattleRAMax},
		{_settingsAI[idx],		 _offsetAIMin,		 _offsetAIMax},
		{_settingsAuto[idx],	 _offsetAutoMin,	 _offsetAutoMax},
		{_settingsAkimbo[idx],	 _offsetAkimboMin,	 _offsetAkimboMax}
	};

	for (const auto &setting : settings)
	{
		if (selInt > setting.minOffset && selInt <= setting.maxOffset)
		{
			const size_t pos = static_cast<size_t>(selInt - 1 - setting.minOffset);
			return (pos < setting.optionVec.size()) ? &setting.optionVec[pos] : nullptr;
		}
	}

	return nullptr;
}

/**
 * Changes the clicked setting.
 * @param action Pointer to an action.
 */
void OptionsAdvancedState::lstOptionsClick(Action *action)
{
	Uint8 button = action->getDetails()->button.button;
	if (button != SDL_BUTTON_LEFT && button != SDL_BUTTON_RIGHT)
	{
		return;
	}
	size_t sel = _lstOptions->getSelectedRow();
	OptionInfo *setting = getSetting(sel);
	if (!setting) return;

	// greyed out options are fixed, cannot be changed by the user
	auto& fixeduserOptions = _game->getMod()->getFixedUserOptions();
	auto it = fixeduserOptions.find(setting->id());
	if (it != fixeduserOptions.end())
	{
		return;
	}

	std::string settingText;
	if (setting->type() == OPTION_BOOL)
	{
		bool *b = setting->asBool();
		*b = !*b;
		settingText = *b ? tr("STR_YES") : tr("STR_NO");
		if (b == &Options::lazyLoadResources && !*b)
		{
			Options::reload = true; // reload when turning lazy loading off
		}
	}
	else if (setting->type() == OPTION_INT) // integer variables will need special handling
	{
		int *i = setting->asInt();

		int increment = (button == SDL_BUTTON_LEFT) ? 1 : -1; // left-click increases, right-click decreases
		if (i == &Options::changeValueByMouseWheel || i == &Options::FPS || i == &Options::FPSInactive || i == &Options::oxceWoundedDefendBaseIf)
		{
			increment *= 10;
		}
		else if (i == &Options::oxceResearchScrollSpeedWithCtrl || i == &Options::oxceManufactureScrollSpeedWithCtrl || i == &Options::oxceReactionFireThreshold)
		{
			increment *= 5;
		}
		else if (i == &Options::oxceInterceptTableSize)
		{
			increment *= 4;
		}
		*i += increment;

		int min = 0, max = 0;
		if (i == &Options::aiCheatMode)
		{
			min = -1;
			max = 2;
		}
		else if (i == &Options::brutalAI || i == &Options::brutalCivilians)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::battleExplosionHeight)
		{
			min = 0;
			max = 3;
		}
		else if (i == &Options::shootingSpreadMode)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::battleRealisticShotDispersion)
		{
			min = 0;
			max = 1;
		}
		else if (i == &Options::battleRealisticCoverEfficiency)
		{
			min = 0;
			max = 4;
		}
		else if (i == &Options::battleTerrainSquishyness)
		{
			min = 0;
			max = 5;
		}
		else if (i == &Options::changeValueByMouseWheel)
		{
			min = 0;
			max = 100;
		}
		else if (i == &Options::FPS)
		{
			min = 0;
			max = 120;
		}
		else if (i == &Options::FPSInactive) {
			min = 10;
			max = 120;
		}
		else if (i == &Options::mousewheelSpeed)
		{
			min = 1;
			max = 7;
		}
		else if (i == &Options::autosaveFrequency)
		{
			min = 1;
			max = 5;
		}
		else if (i == &Options::oxceGeoAutosaveFrequency)
		{
			min = 0;
			max = 10;
		}
		else if (i == &Options::autosaveSlots || i == &Options::oxceGeoAutosaveSlots || i == &Options::oxceResearchScrollSpeed || i == &Options::oxceManufactureScrollSpeed)
		{
			min = 1;
			max = 10;
		}
		else if (i == &Options::oxceInterceptGuiMaintenanceTime || i == &Options::oxceShowETAMode || i == &Options::oxceShowAccuracyOnCrosshair || i == &Options::oxceCrashedOrLanded)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::oxceInterceptTableSize)
		{
			min = 8;
			max = 80;
		}
		else if (i == &Options::oxceWoundedDefendBaseIf || i == &Options::oxceReactionFireThreshold) {
			min = 0;
			max = 100;
		}
		else if (i == &Options::oxceResearchScrollSpeedWithCtrl || i == &Options::oxceManufactureScrollSpeedWithCtrl)
		{
			min = 5;
			max = 50;
		}
		else if (i == &Options::oxceAutoNightVisionThreshold) {
			min = 0;
			max = 15;
		}
		else if (i == &Options::oxceNightVisionColor)
		{
			// UFO: 1-15, TFTD: 2-16 except 8 and 10
			if (_isTFTD && ((*i) == 8 || (*i) == 10))
			{
				*i += increment;
			}
			min = _isTFTD ? 2 : 1;
			max = _isTFTD ? 16 : 15;
		}
		else if (i == &Options::oxceFOW)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::oxceFOWColor)
		{
			// UFO: 1-15, TFTD: 2-16 except 8 and 10
			if (_isTFTD && ((*i) == 8 || (*i) == 10))
			{
				*i += increment;
			}
			min = 1; //_isTFTD ? 2 : 1;
			max = _isTFTD ? 16 : 15;
		}
		else if (i == &Options::displayHiddenAlienActivity)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::preprimeGrenades)
		{
			min = 0;
			max = 3;
		}
		else if (i == &Options::battleThrownSpeed)
		{
			min = 0;
			max = 20;
		}
		else if (i == &Options::moraleAttackSuccessNotify)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::akimboMod)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::oxceNumpadMove)
		{
			min = 0;
			max = 2;
		}
		else if (i == &Options::floatUnitBobNShade)
		{
			min = 0;
			max = 4;
		}
		else if (i == &Options::animateIndicators)
		{
			min = 0;
			max = 3;
		}
		else if (i == &Options::dynamicFlash)
		{
			min = 0;
			max = 2;
		}

		if (*i < min)
		{
			*i = max;
		}
		else if (*i > max)
		{
			*i = min;
		}

		std::ostringstream ss;
		ss << *i;
		settingText = ss.str();
	}
	_lstOptions->setCellText(sel, 1, settingText);
}

void OptionsAdvancedState::lstOptionsMouseOver(Action *)
{
	size_t sel = _lstOptions->getSelectedRow();
	OptionInfo *setting = getSetting(sel);
	std::string desc;
	if (setting)
	{
		desc = tr(setting->description() + "_DESC");
	}
	_txtTooltip->setText(desc);
}

void OptionsAdvancedState::lstOptionsMouseOut(Action *)
{
	_txtTooltip->setText("");
}

void OptionsAdvancedState::btnGroupPress(Action*)
{
	updateList();
}

}
