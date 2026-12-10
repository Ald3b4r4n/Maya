// Maya - cheats: small changes to the game's memory, made on the game thread after
// each frame. The switches are SR-Septerra's debug flags of the 1.04 program and the
// party's core charge in battle.
#pragma once
#include "frontend/config.h"

namespace maya::cheats {

void install();                    // once, before the game starts
void apply(const Config& c);       // the switches changed (any thread)
int count(const Config& c);        // how many are on

}  // namespace maya::cheats
