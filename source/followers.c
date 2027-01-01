// Party followers, mirroring rpg_objects.js Game_Followers / Game_Follower.
#include "followers.h"

#include <stdlib.h>

typedef struct {
    int fromX, fromY, toX, toY;
    int dir;
    int count, total;
    int walk;
} Follower;

static Follower s_f[FOLLOWERS_MAX];
static int s_leaderX, s_leaderY;
static bool s_gathering;
static int s_moveFrames = 16;

static int dirToward(int dx, int dy, int fallback) {
    if (dx == 0 && dy == 0) return fallback;
    if (abs(dx) >= abs(dy)) return dx < 0 ? 1 : 2;
    return dy < 0 ? 3 : 0;
}

static void startStep(Follower *f, int tx, int ty, int frames) {
    // Finish any step in progress first: MV followers move tile by tile.
    f->fromX = f->toX;
    f->fromY = f->toY;
    int dx = tx - f->fromX, dy = ty - f->fromY;
    if (dx == 0 && dy == 0) { f->count = f->total = 0; return; }
    // Game_Follower.chaseCharacter: diagonal when both axes differ, else straight.
    if (dx != 0 && dy != 0) {
        dx = dx > 0 ? 1 : -1;
        dy = dy > 0 ? 1 : -1;
    } else if (dx != 0) {
        dx = dx > 0 ? 1 : -1;
    } else {
        dy = dy > 0 ? 1 : -1;
    }
    f->toX = f->fromX + dx;
    f->toY = f->fromY + dy;
    f->dir = dirToward(dx, dy, f->dir);
    f->count = 0;
    f->total = frames > 0 ? frames : 1;
}

static bool anyMoving(void) {
    for (int i = 0; i < FOLLOWERS_MAX; i++)
        if (s_f[i].total) return true;
    return false;
}

static void updateMove(int frames) {
    // Game_Followers.updateMove: back of the line first.
    for (int i = FOLLOWERS_MAX - 1; i >= 0; i--) {
        int tx = i == 0 ? s_leaderX : s_f[i - 1].toX;
        int ty = i == 0 ? s_leaderY : s_f[i - 1].toY;
        startStep(&s_f[i], tx, ty, frames);
    }
}

void followersSync(int x, int y, int dir) {
    for (int i = 0; i < FOLLOWERS_MAX; i++) {
        Follower *f = &s_f[i];
        f->fromX = f->toX = x;
        f->fromY = f->toY = y;
        f->dir = dir;
        f->count = f->total = 0;
        f->walk = 0;
    }
    s_leaderX = x;
    s_leaderY = y;
    s_gathering = false;
}

void followersLeaderMove(int nx, int ny, int dir, int frames) {
    (void)dir;
    // MV Game_Player.moveStraight calls followers.updateMove before the
    // player leaves the current tile, so each follower chases the tile ahead.
    if (frames > 0) s_moveFrames = frames;
    updateMove(s_moveFrames);
    s_leaderX = nx;
    s_leaderY = ny;
}

void followersGather(int frames) {
    s_gathering = true;
    if (frames > 0) s_moveFrames = frames;
}

bool followersGathering(void) { return s_gathering; }

bool followersGathered(void) {
    for (int i = 0; i < FOLLOWERS_MAX; i++) {
        const Follower *f = &s_f[i];
        if (f->total || f->toX != s_leaderX || f->toY != s_leaderY) return false;
    }
    return true;
}

void followersUpdate(void) {
    for (int i = 0; i < FOLLOWERS_MAX; i++) {
        Follower *f = &s_f[i];
        if (!f->total) { f->walk = 0; continue; }
        f->count++;
        f->walk++;
        if (f->count >= f->total) {
            f->fromX = f->toX;
            f->fromY = f->toY;
            f->count = f->total = 0;
        }
    }
    // Game_Followers.update: while gathering, chase again once nobody is moving.
    if (s_gathering) {
        if (!anyMoving()) updateMove(s_moveFrames);
        if (followersGathered()) s_gathering = false;
    }
}

void followersLeader(int *x, int *y) {
    if (x) *x = s_leaderX;
    if (y) *y = s_leaderY;
}

bool followersPose(int i, float *x, float *y, int *dir, int *walk) {
    if (i < 0 || i >= FOLLOWERS_MAX) return false;
    const Follower *f = &s_f[i];
    float t = f->total ? (float)f->count / (float)f->total : 1.0f;
    if (x) *x = (float)f->fromX + (float)(f->toX - f->fromX) * t;
    if (y) *y = (float)f->fromY + (float)(f->toY - f->fromY) * t;
    if (dir) *dir = f->dir;
    if (walk) *walk = f->walk;
    return f->total != 0;
}
