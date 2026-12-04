/*
 * Playtime: nine games, opened from free time, on two pages (Bath time, Carrot catch, Bubble pop and
 * Roll home, then the five classic games in classic.c). My pet (play_open_pet) is not a game: a
 * long tap on the pet opens it any time, to pick the character and its colour and to dress it up.
 * Swipe left for the next page and right for the one before; swiping right from the first page
 * leaves. A game ignores swipes: only the Home button leaves it.
 * Five minutes before the next thing it stops and Biscuit says "See you later!".
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef void (*play_outfit_cb_t)(void);
/* The child picked a character or colour (pet_get_character has it). */
typedef void (*play_character_cb_t)(void);

void play_open(int32_t seconds_left, const char *next_title, const char *next_icon, const char *next_time, const char *pet_name,
               play_outfit_cb_t on_outfit, play_character_cb_t on_character);
/* Called every tick while open: play time left (free time minus the 5-minute get-ready). */
void play_set_time_left(int32_t seconds_left);
/* The whole play time (for the timer round the rim); call after play_open. */
void play_set_time_total(int32_t seconds);
/* My pet: choose the buddy and dress it up (a long tap on the pet, any time). */
void play_open_pet(const char *pet_name, play_outfit_cb_t on_outfit, play_character_cb_t on_character);
bool play_is_open(void);
/* The games menu is showing (not a game, My pet or See you later). */
bool play_in_menu(void);
/* A game is being played (not the menu, My pet or the goodbye). */
bool play_in_game(void);
void play_close(void);
/* The Home button's step back inside Playtime: a game, its start card or My buddy -> the games.
 * False when there is nothing to step back to (the games themselves, the goodbye). */
bool play_back(void);
/* The screen went off (true) or came back (false): the game holds still in the dark, and carries on
 * level with however MyToki is held when it comes back. Play time keeps counting. */
void play_set_paused(bool paused);
/* The hardware button while a game is on (back to the menu; Biscuit says mid-round: "Button") or
 * the goodbye / My pet is showing (close). */
void play_button(void);   /* the check button: plays the game on a start card, answers "See you later" */
