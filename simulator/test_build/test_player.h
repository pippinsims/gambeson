// Written by Gambeson Level Maker's test tool. The test player starts with these.
void applyTestPlayer(Player& p) {
  p.keys = 1;
  p.hp = p.maxHp = 8;
  p.up.swords = 2;
  givePowerUp(p, POWER_BLAST, false);
  givePowerUp(p, POWER_LUNGE, false);
  givePowerUp(p, POWER_LIGHTNING, false);
  givePowerUp(p, POWER_RUN, false);
  givePowerUp(p, POWER_C, false);
}
