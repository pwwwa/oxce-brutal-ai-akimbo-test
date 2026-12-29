## -=AKIMBO FEATURES=-


/******\
* QOL: *
\******/
1) Group unit control feature (borrowed turn base logic from OXCE RTS fork);
Allows you to select units using a drag-to-select box, issue general commands (such as moving, kneeling, or firing—the latter by holding the Alt key), assign units to groups, and define formation lines by holding the left mouse button along with the Alt key. To assign a group, use the Control key plus a number (0–9). 
To select a group, hold the Alt key and press proper number.
If the group button option is enabled, groups can be selected by pressing the number keys directly, while holding the Alt key and number (deafult hotkey for visible units) will select proper detected unit.


2) Akimbo shooting.
Support extra firing mode – “Akimbo Shots”. It allows units to fire weapons held in each hand as a single action (dual-wielding). Acts as other firing modes (snap, auto or aimed), but with one exception: both weapons the unit is holding must possess this property.

Ingame features:
- possible as reaction shot (only if shots quantity lesser or equal to proper snap shot shots quantity (Ala "dual snap"))
- possible as berserk unit state;
- adjustable hotkeys for action menu and reserve TU;
- reserve button located at bottom-right side of UI panel (absents, if Akimbo shooting option is disabled or hidden);
- spread waypointing support (if both weapons has that property);
- aliens (any unit controlled by AI)  are able to use akimbo, if it possible.
- there are default akimbo submods for EU and TFTD are included. This submods can be used for fun and as tutorial how to add<->adjust dual-wield firing mode for any weapon
- Plug’n’Play pattern: at the start of the game, each "pistol" from any mod gains a dual-wielding mode, based on snap shot config of proper weapon with formula: 
tuAkimbo = tuSnap + 3, accuracyAkimbo = accuracySnap – 7, shots quantity just equates. Of course, if the specific pistol already have this feature (predefined in ruleset) or has tuAkimbo < 0 (etc tuAkimbo: -1) it will not be touched.
The original concept behind the feature - to make pistols more usable, at least early in the game. 
That’s why pistols gain dual-wielded feature by default. 
Also any firearm weapon, except Blaster Launcher, can be used in akimbo mod – there are need just to define next properties in ruleset for target gun (please, check Item property section)


3) Pierce (aka "pass through" or "rail guns") projectile type support.
This allows the projectile to function like a “railgun” or a beam weapon: it continues its flight after colliding with an object on the map - provided the object was destroyed (for terrain) or damaged (for units) and the projectile itself retained a non-zero "pierce power" value after the hit.
Projectile's pierce power usually equals to their damage and decreases after each collision. Actual damage may to decrease with the current pierce power value or remain constant, depending on the pierce type bullet property (kinetic or beam). Pierce power decrement calculation based on the HP, maxiamal amount of any side armor and proper damage modifier (for units), or just armor value and tile damage modifier (for terrain).
Projectile will stop and generate hit animation (or explosion) when their pierce power is depleted. 

Ingame features:
-hi arc projectiles are supported (parabola trajectory);
-waypointing projectiles  are supported (aka blaster bombs);
-AoE (explosive) ammo are supported. Damage type due pierce processing is AP ( can be overridden via pierceAOEDamageType property), when pierce power is depleted - explode with original power.
-shotguns currently are not supported.


4) Melee and healing targetting control adjustment:
  - big unit wrong side issue fix;
  - fixed misses to small units at higher terrain (16+), small or kneel units at some “weird” tiles.
  - added terrain melee helper, which allow to hit terrain at some "weird" tile configuration (e.g. tall floor tileparts, object (decoration) parts in wall tile slots). Usage: Ctrl + click.
  - Shift+click - continuous melee hitting series until victim will not fall or attacker will drain their TU+ points.
  - Medikit target picking control feature:
  - Shift+click -> forced self targeting;
  - Ctrl+click  -> forced in front of unit targeting.

  4.1) Diagonal Terrain Melee option.
It provides possibility to hit terrain with melee weapon at diagonal directions.
Diagonal melee aim helper: Ctrl+click – allows unit to attack objects at same and adjacent tiles. Suitable for "weird terrain tiles" hitting in some cases (etc. between 2 diagonal bigWalls).
Could be activated at Options-> Advanced -> BOXCE -> BattleScape -> Diagonal Terrain Melee. Of course it works when extendedTerrainMelee feature is activated too.

  4.2) Forced Melee to Floor feature.
This feature allows to use a melee weapon to attack an unconscious unit located directly beneath your unit feet. Note: enabling the `extendedTerrainMelee` option allows to attack terrain objects located beneath your feet (e.g. for clearing beneath unit space from terrain staff or for breaching a hole in the floor).
Usage: stay at target tile and Alt+click to melee weapon.


5) Numpad unit movement control option
Allows to move units via numpad. Strafing and sneaking supports too. Borrowed and experimental feature.
Can be found at Options -> Advanced -> BOXCE -> BattleScape -> Numpad Movement Control.
Possible Options:
  0 - disabled;
  1 - movement to relative direction;
  2 - movement to absolute direction.


6) No Multi Hit for Explosion game option.
    Disabled (Vanilla). Multiple hits may be dealt to large units and units positioned on high ground/stairs (up to 8 hits on a large unit and up to 2 hits on small units).
    Enabled. Each unit receives only one hit from a single explosion.    


7) Unit strafing
- “moonwalk” animation from OXC is restored (unfortunately, this feature broken in OXCE and is still not restored);
- small units are able to strafe at backward directions too (QoL);


8) Altered spotted units markers option.

The number of markers corresponds to game screen scale. The 1st marker will be taken by the most hopeless case among the wounded friendly units.
Locates at Options->Advanced->BOXCE->Battlescape->Altered spotted units markers.


9) Morale Attack Success Notification behavior game option.
Allows to define how to notify player about successful morale attack (e.g. PSI AMP panic action):
  0 - No notify (Original);
  1 - Flash message;
  2 - Info Box (introduced by OXC). 
This feature can be found at Options->Advanced->BOXCE->BattleScape->Morale Attack Success Notification.

10) Parabola trajectory map height adjusting.
Consider off map Z axis as endless sky, but not as obstacle. It allow to throw items and shoot hi arc trajectory projectiles to greater range.


 /*********\
 * Visual: *
 \*********/

1) Multiprojectile rendering support at battlescape (borrowed from OXCE3D).
Pair akimbo shots and shotgun pelletes flyes and handles simultaneously at screen;


2) Single big boom game option.
Perform one big single explosion instead of blasting serie for terrain (explosions cascade in current implementation).


3) Floating unit bobbing and shade casting game option.
Each unit will slightly bobbing and shade cast when in floating/flying state.
Possible options:
  0 - Disabled; 
  1 - Bobbing; 
  2 - Casting shadow; 
  3 - Bobbing and shading; 
  4 - Bobbing and dynamic shading."
Locates at Options->Advanced->BOXCE->Battlescape->Floating unit bobbing and shading.
Could be adjusted for each unit (please, check ruleset properies section)


4) Alternate arrow color schema game option
- scanner spoiler arrow color is changed: (yellow -> red);
- arrows are slightly fading-blinking during movement animation.
Locates at Options->Advanced->BOXCE->Battlescape->Alternative arrow scheme.


5) Dynamic flashes game option.
Enables dynamic flashes / lighting for exposions and flying projectiles. 
Options: 
  0 - Disabled; 
  1 - Explosion and hits flashes; 
  2 - Explosion and projectile flashes. Each flare item will emit proper light during throwing too.


6) Single big boom game option.
Perform one big single explosion instead of default OXC blasting serie for terrain.
Locates at Options->Advanced->BOXCE->Battlescape->Single big boom.

7) Overall BattleScape rescale and separated zoom battleview via hotkeys
Adjustable hotkeys (Options -> Control -> BOXCE -> [Increase Battlescape scaler ("=" by default), Decrease Battlescape scaler("-" by default)])
Push hotkey - change battle view scale (zoom), push ctrl + hotkey - Overall BattleScape rescale (battle view and UI).

8) Unit silhouette.
Highlight occluded and shaded unit parts with transparency silhouettes with pressed Alt.


/*************************\
* Item ruleset properties *
\*************************/

  1) maxRangeEvent: 0 
Can be applied to any ammo type of any weapon.
Possible options: 
  0 - vanilla (default). Projectile flies till end of map/any object (unit);
  1 - hit (or explode for HE), when ammo's maxRange distance is passed; 
  2 – projectile just vanish over ammo's maxRange distance.

Practical purpose: could be applicable for laser weapons under water (limit projectile range), or flame throwers, or improvised ranged melee weapons (prevent to fly projectile (and hit) over unintended distances).  

Works in combination with existed maxRange property. It limits flight range and defines projectile behavior when projectile is passed that limited range on map (thanks to mumble for inspiration). Yes: maxRange for weapon and maxRange for ammo works with different way, could be combined and could act simultaneously: defined weapon’s maxRange limits aim range, defined ammo’s maxRange limits projectile’s range.
This property also makes guided projectiles (aka Blaster Bomb) more guided:
  - missile will react (explode or vanish) when it reaches the last waypoint;
  - if maxRange for ammo is defines – reacts too if restricted distance is passed (whatever event occurs first: last waypoint or maxRange distance).

  2) scanRange: 9. 
Scanner item property (aka “Motion scanner”), defines scanning radius in tiles (regulate scanner battlescape area).
Default is 9 (vanilla range), clamped to 0 (non-negative).

  3) isScanAll: false. 
On more Scanner item property. Allow to scan static units too (any live object). aka UFO Extender advanced scanner feature. Default is false.
As addition: scanner “blobs” and “spoiler arrows” at map of detected units will be darker if targets are not located at the same altitude as game camera. This feature is currently fixed, adjustable option in future is possible.

  4) panicLOS: false. 
PSI weapon item properties (aka "PSI-Amp").
Prevent to cast panic attack action, when target is not visible for attacker.
General LOSRequired: true rileset item setting overrides this property.

  5) mindControlLOS: false.
One more PSI weapon item property (aka "PSI-Amp").  
Prevent to cast mind control action, when target is not visible for attacker.
General LOSRequired: true rileset item setting overrides this property.

  6) flyFlashRadius: 3. 
Visual ammo item property. Define light radius (power of light) for proper projectile during their flight.

  5) Weapon properties for akimbo (dual-wielding):
     
     tuAkimbo: 0. 
Defines TU usage amount and enables Akimbo fire mode for current weapon. Also enables akimbo support (similar to other weapon firing modes)
     
     flatAkimbo: false. 
Is TU usage relative (false) or absolute (true);
     
     accuracyAkimbo: 0. 
Firing accuracy for akimbo shots.
     
     akimboShots: 1. 
Similar to autoshots, but applies for akimbo action.
     
     sprayWaypoints: 0 
Similar to autoshot mode, but works when both weapons in hands has it. Picks lesser number of possible spots from both weapons.
     
     akimboRange: 7. 
Tile range, when accuracy will start to decrease.
  
  6) Ammo properies for pierceType adjusting:
  
    pierceType: 0. 
Define projectile piercing features, where:
0 – vanilla behavior (fly till any hit)
1 - kinetic type. Projectile’s pierce power equals damage power and both values decreases simultaneously after each hit;
2 – beam type. Projectile reduces pierce power capacity only during each hit, but damage power stays the same.
Any other value converts to 0 (typo protection).

    piercePowerCap: 0 
Pierce power overrider. supports 0 - 1000. 0 – power capacity equals to ammo damage power amount by default, other positive values overrides pierce bullet “durability”.
Currently manual defining is clamped to 1000 for avoiding abuse.

    pierceAOEDamageType: 0
Special feature for AOE ammo with pierceType feature. Defines custom damage type for HE, Incendiary and Stun ammo for piercing process, When pierce power (capacity) is depleted by colliding - will explode with their original power and damage type.
If it is not defined (0), then it automatically converts to 1 (Armor Piercing).

*Hint: Adding just pierceType: 1 parameter to the desired ammo in the ruleset should be enough to make this feature work correctly in the most cases.


/**************************\
* Armor ruleset properties *
\**************************/
  1) canFloatBob: true.
Defines proper flotaing unit to bob and cast dynamic (but not static) shade. 


/**********************\
* ExtraSprites objects *
\**********************/
  1) - typeSingle: arrow.
Unhardcodded unit selector arrow image.
  2) - typeSingle: scanArrow
Unhardcodded arrow image for detected units by scanner (appers when Alt button is pressed)
  
  3) - type: akimboReserveIco
Interface TU reserving button images for akimbo shots.
Should contain 2 frames spritesheet - for toggled and non-toggled states.
BOXCEA already has that buttons for EFO and TFTD accordingly, but any plyer could redefine it by their own. 


/********************************\
* ExtraSprites ruleset property: *
\********************************/
  1) opacity: 0
Defines opacity level for each sprite, spritesheet or injected spritesheet part.
Supported values: 0 - 99.
Suitable for smoke, explosion/hit animations, for cloaked (ghost) units visualization, shadow casting (?).

/******************************\
* Constants ruleset properties *
\******************************/
  
  1) desyncTileAnimation: false
Asynchronous map tiles animation ruleset constant.
Adds a slight delay before the animation for tiles begins, which makes the animation of adjacent objects of the same type appear more varied.