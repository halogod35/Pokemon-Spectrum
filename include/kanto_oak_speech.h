#ifndef GUARD_KANTO_OAK_SPEECH_H
#define GUARD_KANTO_OAK_SPEECH_H

// PS-104: Kanto's new-game intro, pokefirered's Oak speech (src/kanto_oak_speech.c). Reached through the region table
// (RegionInfo.startNewGameIntro) from the main menu's NEW GAME region chooser; ends in CB2_NewGame like Birch's speech.
void Kanto_StartNewGameOakSpeech(u8 mainMenuTaskId);

// The name {RIVAL} expands to in Kanto (RegionInfo.getRivalName): the name entered in Oak's speech
// (gSaveBlock2Ptr->rivalName), or FireRed's first preset (GREEN) while no Kanto game has named him.
const u8 *Kanto_GetRivalName(void);

#endif // GUARD_KANTO_OAK_SPEECH_H
