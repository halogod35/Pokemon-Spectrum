#ifndef GUARD_MAIN_MENU_H
#define GUARD_MAIN_MENU_H

void CB2_InitMainMenu(void);
// MP: re-enter the main menu with the Host/Join sub-menu open on JOIN GAME (PS-021: B on the
// Join Game IP screen).
void CB2_ReinitMainMenuMultiplayer(void);
// MP: the same with HOST GAME selected (PS-022: back from the Host Game screen).
void CB2_ReinitMainMenuMultiplayerHost(void);
void CreateYesNoMenuParameterized(u8 x, u8 y, u16 baseTileNum, u16 baseBlock, u8 yesNoPalNum, u8 winPalNum);
// PS-104: Hoenn's entry in the region table (RegionInfo.startNewGameIntro): Birch's speech on the main menu task.
void MainMenu_StartBirchSpeech(u8 taskId);

#endif // GUARD_MAIN_MENU_H
