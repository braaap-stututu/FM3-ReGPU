#pragma once
// The Steam Deck profile (src/deck.cpp): decided once at start, in RuntimeInit once settings.ini is readable and
// before GpuStart (the frame cap and ReGPU's switches are read there) and any game thread.
void DeckProfileInit();
bool DeckProfile();
