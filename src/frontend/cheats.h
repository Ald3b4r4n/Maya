// Maya - cheats: small changes to the game's memory, made on the game thread after
// each frame. The switches are SR-Septerra's debug flags of the 1.04 program, the
// party's core charge and hit points, the money (the script variable PlayerCash) and
// the inventory (the game's item table: a count per item, at most 99).
#pragma once
#include "frontend/config.h"
#include <string>
#include <vector>

namespace maya::cheats {

void install();                    // once, before the game starts
void apply(const Config& c);       // the switches changed (any thread)
int count(const Config& c);        // how many are on

// Money and items (any thread; the changes are made by the game thread)
constexpr int kMaxMoney = 9999999;
int money();                       // -1: no game going on
void set_money(int value);

enum Kind { K_CONSUMABLE, K_ACCESSORY, K_ARMOR, K_FOOTWEAR, K_ENGINE, K_GUN, K_BLADE, K_KNIVES, K_WRENCH, K_KINDS };
struct Item {
    int index;          // in the game's item table
    int kind;           // Kind
    int count;          // how many the party has
    std::string name, about;
};
// The items that can be added: not the story's own items (keys, quest objects) nor
// the Fate Cards, which the story hands out. Empty while no game is going on.
std::vector<Item> items();
void add_item(int index, int n);   // n may be negative; the count stays within 0..99

}  // namespace maya::cheats
