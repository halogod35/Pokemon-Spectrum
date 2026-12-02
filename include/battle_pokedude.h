#ifndef GUARD_BATTLE_POKEDUDE_H
#define GUARD_BATTLE_POKEDUDE_H

// PS-107 round 2: the POKé DUDE's demo battles of the Teachy TV (pokefirered battle_controller_pokedude.c). They run on
// Emerald's own player and opponent controllers; the hooks (marked PS-107) ask IsPokedudeBattle(). No battle type bit is
// used (pokefirered's BATTLE_TYPE_POKEDUDE is Emerald's BATTLE_TYPE_DOME): the battle is a plain wild battle with this flag.

// what Pokedude_StepInput tells the controller to do this frame
enum
{
    POKEDUDE_INPUT_WAIT,
    POKEDUDE_INPUT_MOVE_CURSOR,
    POKEDUDE_INPUT_CONFIRM,
};

bool32 IsPokedudeBattle(void);
void Pokedude_PrepareBattle(u8 script);
void Pokedude_EndBattle(void);
void CB2_Pokedude_AbortToTeachyTv(void);
u8 Pokedude_StepInput(bool32 chooseMove, u8 currentCursor, u8 *cursor);
bool32 Pokedude_TryStartVoiceover(void);
bool32 Pokedude_IsVoiceoverActive(void);
u8 Pokedude_GetScript(void);

#endif // GUARD_BATTLE_POKEDUDE_H
