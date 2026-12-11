/**
 * @file ki_pool_sim.c
 * @brief Equal-mass ball physics and a playable subset of Chinese 8-ball.
 */

#include "ki_pool_sim.h"

#include <math.h>
#include <string.h>

#define POOL_POCKET (POOL_R * 1.85f)
#define POOL_JAW    (POOL_R * 2.7f)

static int ball_group(int id)
{
    if (id >= 1 && id <= 7) {
        return 0;
    }
    if (id >= 9 && id <= 15) {
        return 1;
    }
    return -1;
}

static void pocket_xy(int i, float *x, float *y)
{
    float x0 = POOL_TX;
    float y0 = POOL_TY;
    float x1 = POOL_TX + POOL_TW;
    float y1 = POOL_TY + POOL_TH;
    float xm = (x0 + x1) * 0.5f;
    static const int side[6] = {0, 1, 2, 0, 1, 2};
    *x = (side[i] == 0) ? x0 : (side[i] == 1) ? xm : x1;
    *y = (i < 3) ? y0 : y1;
}

static int near_pocket(float x, float y, float reach)
{
    for (int i = 0; i < 6; i++) {
        float px, py;
        pocket_xy(i, &px, &py);
        float dx = x - px;
        float dy = y - py;
        if (dx * dx + dy * dy < reach * reach) {
            return 1;
        }
    }
    return 0;
}

static int group_left(const pool_state_t *s, int g)
{
    int n = 0;
    for (int i = 1; i < POOL_BALLS; i++) {
        if (i == 8 || s->b[i].pocketed) {
            continue;
        }
        if (ball_group(i) == g) {
            n++;
        }
    }
    return n;
}

static void spot_eight(pool_state_t *s)
{
    s->b[8].pocketed = 0;
    s->b[8].vx = 0;
    s->b[8].vy = 0;
    s->b[8].x = POOL_TX + POOL_TW * 0.72f;
    s->b[8].y = POOL_TY + POOL_TH * 0.5f;
    for (int n = 0; n < 8; n++) {
        int hit = 0;
        for (int i = 0; i < POOL_BALLS; i++) {
            if (i == 8 || s->b[i].pocketed) {
                continue;
            }
            float dx = s->b[8].x - s->b[i].x;
            float dy = s->b[8].y - s->b[i].y;
            if (dx * dx + dy * dy < (POOL_R * 4.1f) * (POOL_R * 4.1f)) {
                hit = 1;
                break;
            }
        }
        if (!hit) {
            return;
        }
        s->b[8].x += POOL_R * 2.2f;
    }
}

void pool_sim_rack(pool_state_t *s)
{
    int role = s->role;
    int seat = s->seat;
    memset(s, 0, sizeof(*s));
    s->role = role;
    s->seat = seat;
    s->winner = -1;
    s->first_hit = -1;
    s->group[0] = -1;
    s->group[1] = -1;
    s->phase = POOL_PH_AIM;
    s->angle = 0.0f;

    static const int rack[15] = {1, 9, 2, 3, 8, 10, 11, 4, 14, 5, 6, 13, 7, 15, 12};
    float apex_x = POOL_TX + POOL_TW * 0.68f;
    float apex_y = POOL_TY + POOL_TH * 0.5f;
    int idx = 0;
    for (int row = 0; row < 5; row++) {
        for (int col = 0; col <= row; col++) {
            int id = rack[idx++];
            s->b[id].x = apex_x + row * (POOL_R * 1.78f);
            s->b[id].y = apex_y + (col - row * 0.5f) * (POOL_R * 2.05f);
        }
    }
    s->b[0].x = POOL_TX + POOL_TW * 0.22f;
    s->b[0].y = apex_y;
}

static void collide_pair(pool_state_t *s, int i, int j)
{
    pool_ball_t *a = &s->b[i];
    pool_ball_t *b = &s->b[j];
    float dx = b->x - a->x;
    float dy = b->y - a->y;
    float d2 = dx * dx + dy * dy;
    float min = POOL_R * 2.0f;
    if (d2 >= min * min || d2 < 0.01f) {
        return;
    }
    float d = sqrtf(d2);
    float nx = dx / d;
    float ny = dy / d;
    float overlap = min - d;
    a->x -= nx * overlap * 0.5f;
    a->y -= ny * overlap * 0.5f;
    b->x += nx * overlap * 0.5f;
    b->y += ny * overlap * 0.5f;
    float rel = (a->vx - b->vx) * nx + (a->vy - b->vy) * ny;
    if (rel <= 0.0f) {
        return;
    }
    float imp = rel * 0.97f;
    a->vx -= imp * nx;
    a->vy -= imp * ny;
    b->vx += imp * nx;
    b->vy += imp * ny;
    s->sfx |= POOL_SFX_HIT;
    if (s->first_hit < 0) {
        if (i == 0) {
            s->first_hit = j;
        } else if (j == 0) {
            s->first_hit = i;
        }
    }
}

void pool_sim_step(pool_state_t *s, float dt)
{
    if (dt > 0.033f) {
        dt = 0.033f;
    }
    for (int sub = 0; sub < 2; sub++) {
        float h = dt * 0.5f;
        for (int i = 0; i < POOL_BALLS; i++) {
            pool_ball_t *b = &s->b[i];
            if (b->pocketed) {
                continue;
            }
            b->x += b->vx * h;
            b->y += b->vy * h;
            float sp = sqrtf(b->vx * b->vx + b->vy * b->vy);
            if (sp < 8.0f) {
                b->vx = 0;
                b->vy = 0;
            } else {
                float ns = sp - 180.0f * h;
                if (ns < 0) {
                    ns = 0;
                }
                b->vx *= ns / sp;
                b->vy *= ns / sp;
            }

            if (near_pocket(b->x, b->y, POOL_POCKET)) {
                b->pocketed = 1;
                b->vx = 0;
                b->vy = 0;
                s->potted_mask |= (uint16_t)(1u << i);
                s->sfx |= POOL_SFX_POCKET;
                if (i == 0) {
                    s->scratch = 1;
                }
                continue;
            }

            if (!near_pocket(b->x, b->y, POOL_JAW)) {
                float left = POOL_TX + POOL_R;
                float right = POOL_TX + POOL_TW - POOL_R;
                float top = POOL_TY + POOL_R;
                float bot = POOL_TY + POOL_TH - POOL_R;
                if (b->x < left) {
                    b->x = left;
                    b->vx = -b->vx * 0.78f;
                    s->sfx |= POOL_SFX_RAIL;
                } else if (b->x > right) {
                    b->x = right;
                    b->vx = -b->vx * 0.78f;
                    s->sfx |= POOL_SFX_RAIL;
                }
                if (b->y < top) {
                    b->y = top;
                    b->vy = -b->vy * 0.78f;
                    s->sfx |= POOL_SFX_RAIL;
                } else if (b->y > bot) {
                    b->y = bot;
                    b->vy = -b->vy * 0.78f;
                    s->sfx |= POOL_SFX_RAIL;
                }
            }
        }
        for (int i = 0; i < POOL_BALLS; i++) {
            if (s->b[i].pocketed) {
                continue;
            }
            for (int j = i + 1; j < POOL_BALLS; j++) {
                if (s->b[j].pocketed) {
                    continue;
                }
                collide_pair(s, i, j);
            }
        }
    }
}

int pool_sim_moving(const pool_state_t *s)
{
    for (int i = 0; i < POOL_BALLS; i++) {
        if (s->b[i].pocketed) {
            continue;
        }
        if (s->b[i].vx != 0.0f || s->b[i].vy != 0.0f) {
            return 1;
        }
    }
    return 0;
}

void pool_sim_shoot(pool_state_t *s, int power_lv)
{
    if (power_lv < 1) {
        power_lv = 1;
    } else if (power_lv > 4) {
        power_lv = 4;
    }
    /* Level 1 is a soft shot. Level 3, the default, is a full table-length break. */
    float spd = (100.0f + (float)s->power * 5.5f) * (0.5f * (float)power_lv);
    s->b[0].vx = cosf(s->angle) * spd;
    s->b[0].vy = sinf(s->angle) * spd;
    s->charging = 0;
    s->power = 0;
    s->first_hit = -1;
    s->potted_mask = 0;
    s->scratch = 0;
    s->foul = 0;
    if (s->group[s->turn] >= 0 && group_left(s, s->group[s->turn]) == 0) {
        s->eight_legal = 1;
    } else {
        s->eight_legal = 0;
    }
    s->phase = POOL_PH_MOVE;
    s->sfx |= POOL_SFX_SHOT;
}

int pool_sim_place(pool_state_t *s, float x, float y)
{
    float left = POOL_TX + POOL_R + 1.0f;
    float right = POOL_TX + POOL_TW - POOL_R - 1.0f;
    float top = POOL_TY + POOL_R + 1.0f;
    float bot = POOL_TY + POOL_TH - POOL_R - 1.0f;
    if (x < left) {
        x = left;
    }
    if (x > right) {
        x = right;
    }
    if (y < top) {
        y = top;
    }
    if (y > bot) {
        y = bot;
    }
    if (near_pocket(x, y, POOL_JAW)) {
        return 0;
    }
    for (int i = 1; i < POOL_BALLS; i++) {
        if (s->b[i].pocketed) {
            continue;
        }
        float dx = x - s->b[i].x;
        float dy = y - s->b[i].y;
        if (dx * dx + dy * dy < (POOL_R * 2.15f) * (POOL_R * 2.15f)) {
            return 0;
        }
    }
    s->b[0].x = x;
    s->b[0].y = y;
    s->b[0].vx = 0;
    s->b[0].vy = 0;
    s->b[0].pocketed = 0;
    return 1;
}

static void hand_off(pool_state_t *s, int foul)
{
    s->foul = foul;
    s->turn ^= 1;
    s->b[0].vx = 0;
    s->b[0].vy = 0;
    if (foul) {
        s->b[0].pocketed = 0;
        if (s->scratch) {
            s->b[0].x = POOL_TX + POOL_TW * 0.22f;
            s->b[0].y = POOL_TY + POOL_TH * 0.5f;
        }
        s->phase = POOL_PH_PLACE;
        s->sfx |= POOL_SFX_FOUL;
        return;
    }
    s->phase = POOL_PH_AIM;
}

void pool_sim_end_shot(pool_state_t *s)
{
    int me = s->turn;
    int potted_eight = (s->potted_mask & (1u << 8)) != 0;
    int open = (s->group[0] < 0);

    if (s->shot_index == 0 && potted_eight && !s->scratch) {
        spot_eight(s);
        s->potted_mask &= (uint16_t)~(1u << 8);
        potted_eight = 0;
    }

    if (potted_eight && (s->scratch || !s->eight_legal)) {
        s->winner = me ^ 1;
        s->phase = POOL_PH_OVER;
        s->sfx |= POOL_SFX_WIN;
        s->shot_index++;
        return;
    }
    if (potted_eight && s->eight_legal) {
        s->winner = me;
        s->phase = POOL_PH_OVER;
        s->sfx |= POOL_SFX_WIN;
        s->shot_index++;
        return;
    }

    int foul = 0;
    if (s->scratch || s->first_hit < 0) {
        foul = 1;
    } else if (!open && s->eight_legal && s->first_hit != 8) {
        foul = 1;
    } else if (!open && !s->eight_legal && ball_group(s->first_hit) != s->group[me]) {
        foul = 1;
    } else if (open && s->shot_index > 0 && s->first_hit == 8) {
        foul = 1;
    }

    if (!foul && open) {
        int g = -1;
        for (int i = 1; i < POOL_BALLS; i++) {
            if (i == 8) {
                continue;
            }
            if (s->potted_mask & (1u << i)) {
                g = ball_group(i);
                break;
            }
        }
        if (g >= 0) {
            s->group[me] = g;
            s->group[me ^ 1] = g ^ 1;
            open = 0;
        }
    }

    int own = 0;
    if (!foul) {
        for (int i = 1; i < POOL_BALLS; i++) {
            if (i == 8 || (s->potted_mask & (1u << i)) == 0) {
                continue;
            }
            if (open || ball_group(i) == s->group[me]) {
                own = 1;
            }
        }
    }

    s->shot_index++;
    if (foul) {
        hand_off(s, 1);
        return;
    }
    if (!own) {
        hand_off(s, 0);
        return;
    }
    s->phase = POOL_PH_AIM;
    s->foul = 0;
}
