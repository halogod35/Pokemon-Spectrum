// Link receive-path hardening (PS-047, AD-9): validation of game structures that came from
// another game over a link. See include/mp/mp.h ("Link receive-path hardening") for the
// contract and docs/multiplayer/design.md ("PS-047") for where each helper is called.
//
// Everything here works on the data alone (no transport state), so the decomp consumers can
// call it whatever delivered the data. MP_LinkRejectData lives in mp_link_cable.c, next to
// the cable state it raises the error on.

#include <stdio.h>
#include "global.h"
#include "link.h"
#include "mail.h"
#include "pokemon.h"
#include "trainer_card.h"
#include "constants/abilities.h"
#include "constants/battle.h" // PS-123: MAX_BATTLERS_COUNT
#include "constants/characters.h"
#include "constants/contest.h"
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/party_menu.h" // PS-123: PARTY_ACTION_*
#include "constants/pokemon.h"
#include "constants/species.h"
#include "mp/mp.h"
#include "region.h" // PS-116: LINK_PLAYER_LOOK_STAMP

#define MP_MAX_CONTEST_RIBBON_COUNT (CONTEST_RANK_MASTER + 1) // Normal, Super, Hyper, Master

// BUG-006/007: why the last MP_LinkValidateMon / MP_SanitizeMail / MP_ValidateParty refused, for the log.
static const char *sMpValidateReason = "none";
static u32 sMpValidateValue;
static u32 sMpValidateSlot;

#define MP_MON_REFUSE(why, v) do { sMpValidateReason = (why); sMpValidateValue = (v); ZeroMonData(mon); return FALSE; } while (0)

u8 MP_SanitizeLanguage(u8 language)
{
    if (language < LANGUAGE_JAPANESE || language > NUM_LANGUAGES)
        return LANGUAGE_ENGLISH;
    return language;
}

bool8 MP_LinkValidateMon(struct Pokemon *mon)
{
    // Work on a copy: GetMonData decrypts in place and marks a bad checksum as a Bad Egg.
    struct Pokemon copy = *mon;
    u32 species, value, i;
    u8 u8value;
    u16 u16value;

    species = GetMonData(&copy, MON_DATA_SPECIES); // decrypts, checks the checksum
    if (GetMonData(&copy, MON_DATA_SANITY_IS_BAD_EGG))
        MP_MON_REFUSE("bad checksum or Bad Egg", species); // nothing in it can be trusted
    if (species == SPECIES_NONE)
    {
        ZeroMonData(mon); // an empty slot; make sure nothing else is left in it
        return TRUE;
    }
    if (species >= NUM_SPECIES)
        MP_MON_REFUSE("species", species);
    if (GetMonData(&copy, MON_DATA_HELD_ITEM) >= ITEMS_COUNT)
        MP_MON_REFUSE("held item", GetMonData(&copy, MON_DATA_HELD_ITEM));
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        if (GetMonData(&copy, MON_DATA_MOVE1 + i) >= MOVES_COUNT)
            MP_MON_REFUSE("move", GetMonData(&copy, MON_DATA_MOVE1 + i));
    }
    value = GetMonData(&copy, MON_DATA_LEVEL);
    if (value < 1 || value > MAX_LEVEL)
        MP_MON_REFUSE("level", value);

    // Clamps: out of range but harmless once fixed.
    u8value = GetMonData(&copy, MON_DATA_LANGUAGE);
    if (MP_SanitizeLanguage(u8value) != u8value)
    {
        u8value = MP_SanitizeLanguage(u8value);
        SetMonData(mon, MON_DATA_LANGUAGE, &u8value);
    }
    u8value = GetMonData(&copy, MON_DATA_MAIL); // an index into the sender's mail (gTradeMail)
    if (u8value != MAIL_NONE && u8value >= PARTY_SIZE)
    {
        u8value = MAIL_NONE;
        SetMonData(mon, MON_DATA_MAIL, &u8value);
    }
    u16value = GetMonData(&copy, MON_DATA_MAX_HP);
    if (GetMonData(&copy, MON_DATA_HP) > u16value)
        SetMonData(mon, MON_DATA_HP, &u16value);
    for (i = MON_DATA_COOL_RIBBON; i <= MON_DATA_TOUGH_RIBBON; i++)
    {
        if (GetMonData(&copy, i) > MP_MAX_CONTEST_RIBBON_COUNT)
        {
            u8value = MP_MAX_CONTEST_RIBBON_COUNT;
            SetMonData(mon, i, &u8value); // encrypted field: SetMonData redoes the checksum
        }
    }
    return TRUE;
}

bool8 MP_ValidateParty(struct Pokemon *party, u32 count)
{
    bool8 ok = TRUE;
    u32 i;

    for (i = 0; i < count; i++)
    {
        if (!MP_LinkValidateMon(&party[i]))
        {
            if (ok)
                sMpValidateSlot = i; // the first bad one
            ok = FALSE;
        }
    }
    return ok;
}

const char *MP_LinkValidateReason(void)
{
    static char sText[96];

    snprintf(sText, sizeof(sText), "first bad mon in slot %u: %s = %u", (unsigned)sMpValidateSlot, sMpValidateReason, (unsigned)sMpValidateValue);
    return sText;
}

#define MP_CLAMP_FIELD(field, limit, fallback) \
    do                                          \
    {                                           \
        if ((field) >= (limit))                 \
        {                                       \
            (field) = (fallback);               \
            changed = TRUE;                     \
        }                                       \
    } while (0)

bool8 MP_SanitizeBattleMon(struct BattlePokemon *mon)
{
    bool8 changed = FALSE;
    u32 i;

    MP_CLAMP_FIELD(mon->species, NUM_SPECIES, SPECIES_NONE);
    for (i = 0; i < MAX_MON_MOVES; i++)
        MP_CLAMP_FIELD(mon->moves[i], MOVES_COUNT, MOVE_NONE);
    MP_CLAMP_FIELD(mon->item, ITEMS_COUNT, ITEM_NONE);

    // Silent clamps: honest games leave some of these unset in transit (the engine recomputes
    // ability and types from the species, and resets the stat stages), so they say nothing
    // about the peer, but nothing may index a table with them either.
    if (mon->ability >= ABILITIES_COUNT)
        mon->ability = ABILITY_NONE;
    if (mon->types[0] >= NUMBER_OF_MON_TYPES)
        mon->types[0] = TYPE_NORMAL;
    if (mon->types[1] >= NUMBER_OF_MON_TYPES)
        mon->types[1] = TYPE_NORMAL;
    if (mon->level > MAX_LEVEL)
        mon->level = MAX_LEVEL;
    for (i = 0; i < NUM_BATTLE_STATS; i++)
    {
        if (mon->statStages[i] < MIN_STAT_STAGE || mon->statStages[i] > MAX_STAT_STAGE)
            mon->statStages[i] = DEFAULT_STAT_STAGE;
    }
    if (mon->hp > mon->maxHP)
        mon->hp = mon->maxHP;
    mon->nickname[POKEMON_NAME_LENGTH] = EOS;
    mon->otName[PLAYER_NAME_LENGTH] = EOS;
    return !changed;
}

bool8 MP_SanitizeLinkPlayer(struct LinkPlayer *player)
{
    bool8 changed = FALSE;
    u8 language = MP_SanitizeLanguage(player->language);
    u32 i, maxLen;

    if (language != player->language)
    {
        player->language = language;
        changed = TRUE;
    }
    // ConvertInternationalString (via ConvertLinkPlayerName) wraps a Japanese name in 4
    // control bytes in place; the name field holds 8, and the bytes after it (progressFlags,
    // neverRead, progressFlagsCopy, gender) are what an over-long name would overwrite.
    // Japanese player names are at most 5 characters.
    maxLen = (language == LANGUAGE_JAPANESE) ? 5 : PLAYER_NAME_LENGTH;
    for (i = 0; i < maxLen && player->name[i] != EOS; i++)
        ;
    for (; i <= PLAYER_NAME_LENGTH; i++)
    {
        if (player->name[i] != EOS)
            changed = TRUE;
        player->name[i] = EOS;
    }
    MP_CLAMP_FIELD(player->gender, GENDER_COUNT, MALE);
    MP_CLAMP_FIELD(player->id, MAX_LINK_PLAYERS, 0);
    // PS-116: lp_field_2 is Emerald's 0x8000 with the avatar style in the low byte (GetLinkPlayerLookStamp); an unknown style
    // is Brendan / May (GetLinkPlayerLook reads only this field)
    if ((player->lp_field_2 & 0xFF00) == LINK_PLAYER_LOOK_STAMP && (player->lp_field_2 & 0xFF) >= MP_AVATAR_STYLE_COUNT)
    {
        player->lp_field_2 = LINK_PLAYER_LOOK_STAMP | MP_AVATAR_STYLE_PLAYER;
        changed = TRUE;
    }
    return !changed;
}

bool8 MP_SanitizeTrainerCard(struct TrainerCard *card)
{
    bool8 changed = FALSE;
    u32 i;

    MP_CLAMP_FIELD(card->stars, 5, 4);  // sHoennTrainerCardPals / sKantoTrainerCardPals: 5 entries
    MP_CLAMP_FIELD(card->gender, GENDER_COUNT, MALE);
    if (card->playerName[PLAYER_NAME_LENGTH] != EOS)
    {
        card->playerName[PLAYER_NAME_LENGTH] = EOS;
        changed = TRUE;
    }
    // FRLG-only fields, used when the card's version says FireRed / LeafGreen.
    for (i = 0; i < PARTY_SIZE; i++)
        MP_CLAMP_FIELD(card->monSpecies[i], NUM_SPECIES, SPECIES_NONE);
    for (i = 0; i < TRAINER_CARD_STICKER_TYPES; i++)
        MP_CLAMP_FIELD(card->stickers[i], 5, 0);  // 1..4 index paletteSlots[sticker - 1]
    // PS-110: the start region names HOME (the region table); REGION_NONE is a valid "not known"
    if (card->startRegion != REGION_NONE)
        MP_CLAMP_FIELD(card->startRegion, REGIONS_COUNT, REGION_NONE);
    return !changed;
}

bool8 MP_SanitizeMail(struct Mail *mail)
{
    bool8 changed = FALSE;

    if (mail->itemId != ITEM_NONE && !ItemIsMail(mail->itemId))
    {
        sMpValidateReason = "mail item is not a mail";
        ClearMail(mail); // the mail screens index their tables with ITEM_TO_MAIL(itemId)
        return FALSE;
    }
    mail->playerName[PLAYER_NAME_LENGTH] = EOS; // silently: not a sign of a bad peer
    // BUG-007: an Unown's mail species is 30000 + its letter (SpeciesToMailSpecies): honest.
    {
        u16 unownLetter;

        if (MailSpeciesToSpecies(mail->species, &unownLetter) >= NUM_SPECIES)
        {
            mail->species = SPECIES_NONE;
            changed = TRUE;
        }
    }
    // The easy chat words are checked by CopyEasyChatWord (IsEasyChatWordInvalid) when shown.
    return !changed;
}

#undef MP_CLAMP_FIELD

// ---------------------------------------------------------------------------
// PS-123: the engine's reads of battle replies (every link battle mode, lockstep included)
// ---------------------------------------------------------------------------
//
// The battle receive filter (battle_controllers.c, MpLinkBattleMsgProblem) sees a reply without
// the question it answers, and a later reply can overwrite gBattleBufferB[battler] after the
// filter passed the first one. So the engine checks the reply bytes that index something where
// it reads them (battle_main.c, battle_script_commands.c), with these helpers. A refusal is a
// PS-047 refusal: MP_LinkRejectData, the normal link error (PS-054).

// The kind (PARTY_ACTION_*) of the last CHOOSEPOKEMON question per battler. Until a battler is
// asked, a cancel is not allowed.
static u8 sMpChoosePokemonKind[MAX_BATTLERS_COUNT] = {PARTY_ACTION_SEND_OUT, PARTY_ACTION_SEND_OUT, PARTY_ACTION_SEND_OUT, PARTY_ACTION_SEND_OUT};

void MP_BattleNoteChoosePokemon(u8 battler, u8 caseId)
{
    if (battler < MAX_BATTLERS_COUNT)
        sMpChoosePokemonKind[battler] = caseId & 0xF; // the high nibble is the battler preventing a switch
}

bool8 MP_BattleCheckChosenMon(u8 battler, u8 partyId)
{
    if (partyId < PARTY_SIZE)
        return TRUE;
    // A cancel (PARTY_SIZE): the party menu allows it for every question but a send-out
    // (HandleChooseMonCancel: PARTY_ACTION_SEND_OUT only plays the failure sound).
    if (partyId == PARTY_SIZE && battler < MAX_BATTLERS_COUNT && sMpChoosePokemonKind[battler] != PARTY_ACTION_SEND_OUT)
        return TRUE;
    MP_LinkRejectDataF("battle: party slot %u chosen by battler %u (%s, question kind %u)", (unsigned)partyId, (unsigned)battler,
                       (partyId == PARTY_SIZE) ? "a cancel the menu does not allow" : "out of range",
                       (unsigned)((battler < MAX_BATTLERS_COUNT) ? sMpChoosePokemonKind[battler] : 0xFF));
    return FALSE;
}

bool8 MP_BattleCheckMoveSlot(u8 battler, u8 slot)
{
    if (slot < MAX_MON_MOVES)
        return TRUE; // a 0-PP or empty slot is the engine's business ("no PP left")
    MP_LinkRejectDataF("battle: move slot %u chosen by battler %u, limit %u", (unsigned)slot, (unsigned)battler, (unsigned)MAX_MON_MOVES);
    return FALSE;
}

u8 MP_BattleClampPartyOrderByte(u8 orderByte)
{
    // Silently, like the receive filter: honest games send garbage order bytes with a cancel.
    if ((orderByte & 0xF) >= PARTY_SIZE)
        orderByte &= 0xF0;
    if ((orderByte >> 4) >= PARTY_SIZE)
        orderByte &= 0x0F;
    return orderByte;
}
