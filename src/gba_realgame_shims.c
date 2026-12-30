/* Cartridge-specific adaptations for the native libraries. */
#include "battle/battle_attacks.h"
#include "battle/battle_party.h"
#include "data/items_tables.h"

bool language_japanese = false;

void __real_BattleGiveBackPoints(const Attack *, u8, u8, u8);

/* ItemUse encodes a fixed number of HP as strength * amount, as in the
 * inventory. The combat technique formula divides that product by 50.
 * Keep native targeting, result queuing, animations and HP saturation. */
void __wrap_BattleGiveBackPoints(const Attack *attack, u8 heals, u8 figure, u8 rate)
{
    if (turn_kind != ACTION_ITEM || rate == HEALS_ALL ||
        (heals & (HEALS_HP | HEALS_MP)) != HEALS_HP) {
        __real_BattleGiveBackPoints(attack, heals, figure, rate);
        return;
    }
    unsigned points = (unsigned)figure * rate;
    if (points > MOST_HIT_POINTS) points = MOST_HIT_POINTS;
    BattleEnterResult(attack->part, attack->target, -(s32)points, false);
    BattleShowPoints(attack->page, attack->target, points, POINTS_HP_GAIN);
}
