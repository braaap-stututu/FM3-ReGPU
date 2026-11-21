#pragma once
// The Steam Deck profile (src/deck.cpp): decided once at start, after RuntimeInit (settings.ini is readable) and
// before any game thread runs.
void DeckProfileInit();
bool DeckProfile();
