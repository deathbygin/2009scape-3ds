// Where the view is seen from. Usually that is behind the player, where they turned it. In a cutscene the server puts
// it somewhere and points it at something, as the client's Camera does, and it can also shake.

#define CAMERA_TURN (6.2831853f / 2048.0f) // the original counts a full turn as 2048
#define CAMERA_LOW 128
#define CAMERA_HIGH 383
#define CAMERA_USUAL 195.57f // the tilt the game starts with, 0.6 radians, where the distance is the zoom itself
#define VIEW_TAN 0.4663077f // half of 50 degrees up and down
#define VIEW_TAN_LOCKED 0.3262f // the original's window. A cutscene is framed for it

typedef struct {
	bool locked;
	// All in game units in the world, which are 128 to a tile. Heights are upwards.
	int x, y, height, yaw, pitch;
	NetCamera move, look;
	struct { bool on; int jitter, amplitude, frequency, phase, now; } shake[5]; // east, up, north, turn, tilt
} LockedCamera;

typedef struct {
	float eyeX, eyeY, eyeZ, yaw, pitch;
	float tanV, tanH; // half of what the screen shows, a tile away
} View;

static LockedCamera camera;
static double cameraClock = 0;
static long cameraMoves = 0; // for the self-test

static float groundHeight(int plane, float x, float y);
static float standHeight(int plane, float x, float y);

static void cameraReset(void) {
	memset(&camera, 0, sizeof(camera));
	cameraClock = 0;
}

// In game units above sea level, at the middle of a tile.
static int cameraGround(int x, int y) {
	return (int)(groundHeight(net.plane, x - (net.zoneX - 6) * 8 + 0.5f, y - (net.zoneY - 6) * 8 + 0.5f) * 128.0f);
}

static int cameraClamp(int value, int low, int high) {
	return value < low ? low : value > high ? high : value;
}

static void cameraAim(int* yawOut, int* pitchOut) {
	int dx = camera.look.x * 128 + 64 - camera.x, dy = camera.look.y * 128 + 64 - camera.y;
	int down = camera.height - (cameraGround(camera.look.x, camera.look.y) + camera.look.height);
	float along = sqrtf((float)dx * dx + (float)dy * dy);
	*pitchOut = cameraClamp((int)(atan2f((float)down, along) * 325.949f), CAMERA_LOW, CAMERA_HIGH);
	*yawOut = (int)(atan2f((float)dx, (float)dy) * -325.949f) & 2047;
}

static void cameraJump(void) {
	camera.x = camera.move.x * 128 + 64;
	camera.y = camera.move.y * 128 + 64;
	camera.height = cameraGround(camera.move.x, camera.move.y) + camera.move.height;
}

static int cameraStep(int now, int want, int step, int speed) {
	if (now < want) {
		now += step + speed * (want - now) / 1000;
		if (now > want) now = want;
	} else if (now > want) {
		now -= step + speed * (now - want) / 1000;
		if (now < want) now = want;
	}
	return now;
}

// Camera.updateLockedCamera
static void cameraFollow(void) {
	if (camera.move.speed >= 100) cameraJump();
	else {
		camera.x = cameraStep(camera.x, camera.move.x * 128 + 64, camera.move.step, camera.move.speed);
		camera.y = cameraStep(camera.y, camera.move.y * 128 + 64, camera.move.step, camera.move.speed);
		camera.height = cameraStep(camera.height, cameraGround(camera.move.x, camera.move.y) + camera.move.height, camera.move.step, camera.move.speed);
	}
	int wantYaw, wantPitch;
	cameraAim(&wantYaw, &wantPitch);
	camera.pitch = cameraStep(camera.pitch, wantPitch, camera.look.step, camera.look.speed);
	int turn = (wantYaw - camera.yaw) & 2047;
	if (turn > 1024) turn -= 2048;
	int size = abs(turn), part = size * camera.look.speed / 1000 + camera.look.step;
	if (part >= size) camera.yaw = wantYaw;
	else camera.yaw = (camera.yaw + (turn > 0 ? part : -part)) & 2047;
}

static View viewNow(void);

// The server gives only a place or only something to look at first, so the rest carries on from how things are.
static void cameraLock(void) {
	if (camera.locked) return;
	View v = viewNow();
	camera.x = (int)((v.eyeX + (net.zoneX - 6) * 8) * 128.0f);
	camera.y = (int)((-v.eyeZ + (net.zoneY - 6) * 8) * 128.0f);
	camera.height = (int)(v.eyeY * 128.0f);
	camera.yaw = (int)(v.yaw / CAMERA_TURN) & 2047;
	camera.pitch = (int)(v.pitch / CAMERA_TURN);
	camera.locked = true;
}

static void cameraTake(const NetCamera* n) {
	cameraMoves++;
	switch (n->kind) {
	case NET_CAMERA_MOVE:
		cameraLock();
		camera.move = *n;
		if (n->speed >= 100) cameraJump();
		break;
	case NET_CAMERA_LOOK:
		cameraLock();
		camera.look = *n;
		if (n->speed >= 100) cameraAim(&camera.yaw, &camera.pitch);
		break;
	case NET_CAMERA_ANGLE:
		yaw = (n->yaw & 2047) * CAMERA_TURN;
		pitch = cameraClamp(n->pitch, CAMERA_LOW, CAMERA_HIGH) * CAMERA_TURN;
		if (camera.locked) {
			camera.yaw = n->yaw & 2047;
			camera.pitch = n->pitch;
		}
		break;
	case NET_CAMERA_SHAKE:
		camera.shake[n->part].on = true;
		camera.shake[n->part].jitter = n->jitter;
		camera.shake[n->part].amplitude = n->amplitude;
		camera.shake[n->part].frequency = n->frequency;
		camera.shake[n->part].phase = n->phase;
		break;
	case NET_CAMERA_LEAVE: camera.locked = false; break;
	default: cameraReset(); break;
	}
}

static float cameraRise = CAMERA_LOW; // the lowest the view may tilt here

// Camera.clampCameraAngle: beside high ground the view rises, to look over it. The original can do so beside tall
// buildings too, but no map in the cache says how tall they are.
static void cameraRiseStep(void) {
	int x = (int)floorf(targetX) + mapShiftX, y = (int)floorf(-targetZ) + mapShiftY, highest = 0;
	if (x > 3 && y > 3 && x < 100 && y < 100) {
		int ground = -(int)(groundHeight(net.plane, targetX, -targetZ) * 128.0f);
		for (int i = x - 4; i <= x + 4; i++)
			for (int j = y - 4; j <= y + 4; j++) {
				int level = net.plane & 3;
				if (level < 3 && scene.terrain.flags[1][i][j] & 2) level++;
				int up = ground - scene.terrain.heights[level][i][j];
				if (up > highest) highest = up;
			}
	}
	float want = highest * 0.75f;
	want = want < CAMERA_LOW ? CAMERA_LOW : want > CAMERA_HIGH ? CAMERA_HIGH : want;
	cameraRise += (want - cameraRise) / (want > cameraRise ? 24.0f : 80.0f);
}

// How far down the view looks, in radians, whatever has a say in it.
static float cameraTilt(void) {
	float units = pitch / CAMERA_TURN;
	if (!online) return pitch;
	if (units < cameraRise) units = cameraRise;
	if (camera.shake[4].on && units < camera.shake[4].amplitude + 128) units = camera.shake[4].amplitude + 128;
	return units * CAMERA_TURN;
}

// The player asks for more or less tilt.
static void cameraTiltBy(float radians) {
	pitch += radians;
	pitch = pitch < CAMERA_LOW * CAMERA_TURN ? CAMERA_LOW * CAMERA_TURN : pitch > CAMERA_HIGH * CAMERA_TURN ? CAMERA_HIGH * CAMERA_TURN : pitch;
}

// Camera.updatePlayerCamera: the view comes after the player softly, and at once if they are suddenly far off.
static void cameraComeAfter(double frameMs) {
	float dx = playerViewX - targetX, dz = playerViewZ - targetZ;
	if (fabsf(dx) > 500 / 128.0f || fabsf(dz) > 500 / 128.0f) {
		targetX = playerViewX;
		targetZ = playerViewZ;
	} else {
		float part = 1.0f - powf(15.0f / 16.0f, (float)frameMs / 20.0f);
		targetX += dx * part;
		targetZ += dz * part;
	}
	targetH = playerViewH;
}

// Runs once per frame, after the player has moved.
static void updateCamera(double frameMs) {
	for (int i = 0; i < net.cameraCount; i++) cameraTake(&net.cameraNews[i]);
	net.cameraCount = 0;
	cameraClock += frameMs;
	if (cameraClock > 500) cameraClock = 500;
	for (; cameraClock >= 20; cameraClock -= 20) {
		if (camera.locked) cameraFollow();
		else cameraRiseStep();
		for (int i = 0; i < 5; i++) camera.shake[i].phase++;
	}
	for (int i = 0; i < 5; i++) {
		if (!camera.shake[i].on) {
			camera.shake[i].now = 0;
			continue;
		}
		float swing = sinf(camera.shake[i].phase * (camera.shake[i].frequency / 100.0f)) * camera.shake[i].amplitude;
		camera.shake[i].now = (int)(swing - camera.shake[i].jitter + rand() % (camera.shake[i].jitter * 2 + 1));
	}
	if (!camera.locked) return;
	// What is drawn is what is near the middle of the view, not near the player.
	View v = viewNow();
	float ground = groundHeight(net.plane, v.eyeX, -v.eyeZ), along = (v.eyeY - ground) / tanf(v.pitch);
	if (along > 14.0f) along = 14.0f;
	if (along < 0) along = 0;
	targetX = v.eyeX - sinf(v.yaw) * along;
	targetZ = v.eyeZ - cosf(v.yaw) * along;
	targetH = ground;
}

// Everything that draws, or finds what is under a point, goes by this.
static View viewNow(void) {
	View v;
	v.tanV = VIEW_TAN;
	if (camera.locked) {
		v.eyeX = camera.x / 128.0f - (net.zoneX - 6) * 8;
		v.eyeZ = -(camera.y / 128.0f - (net.zoneY - 6) * 8);
		v.eyeY = camera.height / 128.0f;
		v.yaw = camera.yaw * CAMERA_TURN;
		v.pitch = camera.pitch * CAMERA_TURN;
		// As much as the original shows both ways, whichever screen this is.
		v.tanV = gameOnBottom ? 0.375f : VIEW_TAN_LOCKED;
	} else {
		v.yaw = yaw;
		v.pitch = cameraTilt();
		// The further down it looks the further off it is, and what it looks at is a little above the ground.
		float away = online ? zoom * (600.0f + 3.0f * v.pitch / CAMERA_TURN) / (600.0f + 3.0f * CAMERA_USUAL) : zoom;
		v.eyeX = targetX + sinf(v.yaw) * cosf(v.pitch) * away;
		v.eyeZ = targetZ + cosf(v.yaw) * cosf(v.pitch) * away;
		v.eyeY = targetH + (online ? 50 / 128.0f : 0) + sinf(v.pitch) * away;
	}
	v.eyeX += camera.shake[0].now / 128.0f;
	v.eyeY -= camera.shake[1].now / 128.0f;
	v.eyeZ -= camera.shake[2].now / 128.0f;
	v.yaw += camera.shake[3].now * CAMERA_TURN;
	if (camera.shake[4].on) v.pitch = cameraClamp((int)(v.pitch / CAMERA_TURN) + camera.shake[4].now, CAMERA_LOW, CAMERA_HIGH) * CAMERA_TURN;
	v.tanH = v.tanV * (gameOnBottom ? C3D_AspectRatioBot : C3D_AspectRatioTop);
	return v;
}
