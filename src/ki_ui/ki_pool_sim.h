/**
 * @file ki_pool_sim.h
 * @brief Chinese 8-ball table: ball state, cushions, pockets, and turn rules.
 */

#ifndef __KI_POOL_SIM_H__
#define __KI_POOL_SIM_H__

#include <stdint.h>

#define POOL_BALLS 16
#define POOL_TX    18.0f
#define POOL_TY    34.0f
#define POOL_TW    284.0f
#define POOL_TH    150.0f
#define POOL_R     6.4f

#define POOL_PH_MENU  0
#define POOL_PH_HOST  1
#define POOL_PH_SCAN  2
#define POOL_PH_AIM   3
#define POOL_PH_MOVE  4
#define POOL_PH_PLACE 5
#define POOL_PH_OVER  6

#define POOL_SFX_HIT    0x01
#define POOL_SFX_RAIL   0x02
#define POOL_SFX_POCKET 0x04
#define POOL_SFX_SHOT   0x08
#define POOL_SFX_FOUL   0x10
#define POOL_SFX_WIN    0x20

#define POOL_ROLE_SOLO   0
#define POOL_ROLE_HOST   1
#define POOL_ROLE_CLIENT 2

typedef struct {
    float x, y, vx, vy;
    uint8_t pocketed;
} pool_ball_t;

typedef struct {
    pool_ball_t b[POOL_BALLS];
    float angle; /* radians, 0 = +x (toward the rack) */
    int power;
    int charging;
    int phase;
    int role;
    int seat; /* 0 host / player A, 1 guest / player B */
    int turn;
    int group[2]; /* -1 open, 0 solids 1-7, 1 stripes 9-15 */
    int first_hit;
    uint16_t potted_mask;
    int scratch;
    int eight_legal;
    int shot_index;
    int winner; /* -1 none, 0 or 1 */
    int foul;
    uint8_t sfx;
    int menu_sel;
    int scan_sel;
} pool_state_t;

void pool_sim_rack(pool_state_t *s);
void pool_sim_step(pool_state_t *s, float dt);
int pool_sim_moving(const pool_state_t *s);
void pool_sim_shoot(pool_state_t *s, int power_lv);
void pool_sim_end_shot(pool_state_t *s);
int pool_sim_place(pool_state_t *s, float x, float y);

#endif /* __KI_POOL_SIM_H__ */
