#pragma once

#include <cstdint>

// Forza "Data Out" telemetry over UDP (FM3_DATA_OUT / settings.ini data_out=; src/hooks/data_out.cpp): the player's
// car in Forza Motorsport 7's (or Horizon 4/5's) packet layout, for SimHub, dashboards and motion rigs.

// The player's car-physics object (the HUD's redline getter, src/hooks/mirror.cpp).
void DataOutPlayerPhysics(uint32_t physics);
// That object as last given (0: none yet; it is not cleared when a race ends). src/input/mouse.cpp: is the car being simulated.
uint32_t DataOutPhysicsObject();
// Player 1's steering input, -1..1 (src/kernel/imports_xam.cpp ReadPad).
void DataOutSteerInput(float steer);
// Each car the main view draws (src/hooks/mirror.cpp, the car loop): sends a packet when it is the player's.
void DataOutCarDrawn(uint8_t* base, uint32_t car);
// The player car's acceleration in its own frame (x right, y up, z forward, m/s2) from the last car loop: false until
// the player's car was seen (the first call starts the reading, Data Out on or not; for the live stream "FM3E" v8).
bool DataOutPlayerAccel(float out[3]);
