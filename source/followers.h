#ifndef FOLLOWERS_H
#define FOLLOWERS_H

#include <stdbool.h>

// Party followers (MV Game_Followers): up to three party members walk in a
// line behind the player. Pure logic, so host tests can drive it. Positions
// are in tiles; directions use the port's 0..3 (down, left, right, up).

#define FOLLOWERS_MAX 3
#define FOLLOWERS_GATHER_FRAMES 24

// Puts every follower on the leader's tile (new game, load, transfer).
void followersSync(int x, int y, int dir);

// The leader starts a one-tile step to (nx, ny) lasting `frames` frames.
// Each follower steps toward the character ahead of it, like MV's
// Game_Followers.updateMove, which runs before the player moves.
void followersLeaderMove(int nx, int ny, int dir, int frames);

// Gather Followers (217): everyone walks onto the leader's tile, chasing
// the character ahead one step at a time like MV Game_Followers.update.
void followersGather(int frames);
bool followersGathering(void);
bool followersGathered(void);

// Advances one frame.
void followersUpdate(void);

// Where the leader is (or is stepping to).
void followersLeader(int *x, int *y);

// Pose of follower i (0 = right behind the leader) in tiles, with the
// walk counter for the step animation. Returns true while it is stepping.
bool followersPose(int i, float *x, float *y, int *dir, int *walk);

#endif
