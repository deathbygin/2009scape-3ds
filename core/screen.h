// Any interface from the cache, laid out and drawn in software as the original draws it. This is for screens the
// client has no page of its own for: everything on them shows and can be pressed, at the original's size.
#ifndef SCREEN_HEADER
#define SCREEN_HEADER

#include "cs2.h"
#include "font.h"
#include "netclient.h"
#include "scene.h"
#include "sprite.h"

#define CANVAS_W 512 // the room the original gives a main screen
#define CANVAS_H 334
#define SCREEN_BACKGROUND 0x2A241C // left where nothing was drawn
#define SCREEN_MAX_ENTRIES 24

// Where artwork comes from. Any of these can answer NULL and set *later when the artwork is on its way.
typedef struct {
	const GameFont* (*font)(int id);
	const GameFont* (*amountFont)(void);
	const Sprite* (*sprite)(int id, int* later);
	const uint32_t* (*icon)(int item, int amount, int* later); // ICON_W by ICON_H
	int (*look)(PlayerLook* out); // the player's own, or 0 if not known
	ModelSource* models;
	const uint32_t* palette;
	const NetClient* net;
	int selfSeq; // how the player stands, or -1 if not known
} ScreenHost;

// A component where it is on the canvas, in drawing order.
typedef struct {
	IfaceComponent* c;
	int16_t x, y, w, h;
	int16_t left, top, right, bottom; // the part of the canvas it can draw on
	uint8_t live;                     // it is left out of the canvas, for the caller to draw: see below
	int16_t drawnLeft, drawnTop, drawnRight, drawnBottom; // what it covered, on a clear canvas and for a model
	int16_t slot;                     // one more than the only slot of an old container it stands for, or 0 for all
} ScreenItem;

// On a clear canvas, what covers all of it or never keeps still is left to the caller.
enum { SCREEN_STILL, SCREEN_FILL, SCREEN_MOVING };

// One face of something moving, where it is on the canvas, which it can reach far beyond.
typedef struct {
	float x[3], y[3];
	uint8_t rgba[3][4]; // with a texture, only the light and how solid it is count
	int texture;        // -1 for none
	float u[3], v[3];   // the place in the texture
} ScreenFace;

enum { SCREEN_OP, SCREEN_BUTTON, SCREEN_CLOSE, SCREEN_CONTINUE, SCREEN_SLOT };

// Something that can be done where the player pressed.
typedef struct {
	uint8_t kind, op; // op counts from 0
	int component, child, slot, item;
	int nameAt;       // where in the label the name of what it is done to begins
	uint32_t nameRgb; // its colour
	char label[80];
} ScreenEntry;

// Books, letters and scrolls are laid out again for a small panel.
#define FIT_W 320
#define FIT_H 218
#define FIT_BOOK_W 240
enum { FIT_NONE, FIT_BOOK, FIT_PAPER, FIT_LIST, FIT_MAP, FIT_DIALS };

typedef struct {
	uint8_t kind, page, rightHas; // page: which of the two that are open
	uint8_t pending;              // one more than the page to show once the next two have come
	uint8_t canTurn[3];           // back, on, and to the index
	uint8_t artCount, small;
	uint32_t mark;                // what was written when that was asked for
	ScreenEntry turn[3];
	ScreenItem art[3];
	int16_t x, y, w, h;           // the part of the canvas the art is on
	int16_t tall, shown, scroll, most;
	int16_t foot;                 // how much at the bottom does not scroll
	char title[80], number[2][16];
} ScreenFit;

typedef struct {
	int id;                // the interface, or -1 for none
	uint16_t* pixels;      // CANVAS_W by CANVAS_H in RGB565
	uint8_t* cover;        // how solid each is, or NULL for a canvas with a background
	ScreenItem* items;
	int itemCount, itemRoom;
	int left, top, right, bottom; // what the visible parts cover
	int later;             // something was not ready, so it should be drawn again
	long drawn;            // how many times it has been
	ScreenFit fit;
} Screen;

// Returns 0 on success. The interface comes from cs2_interface, and its scripts are the caller's to run.
int screen_open(Screen* s, int id);
void screen_close(Screen* s);

// The same for a clear canvas, which can show several interfaces over each other. The pixels come out already
// multiplied by how solid they are. Each time, begin and then add them, the lowest first. parent is where the
// interface was opened. Its scripts and reading it are up to the caller, as above.
int screen_open_clear(Screen* s);
void screen_begin(Screen* s);
void screen_add(Screen* s, const ScreenHost* host, int id, int parent);

// Which of the kinds above an item is, which is also set while drawing, and the colour of a rectangle.
int screen_live(const Screen* s, const ScreenHost* host, int item);
uint32_t screen_colour(const IfaceComponent* c, const ScreenHost* host);

// The animation of a moving item goes on by so many client cycles.
void screen_animate(const Screen* s, const ScreenHost* host, int cycles);

// For a canvas with a background: draws only what moves again, and what is over and under it. Call it after
// screen_animate. Returns whether anything changed. *missing is a frameset that has to be read first, or -1.
int screen_redraw_moving(Screen* s, const ScreenHost* host, int* missing);

// The faces of a moving item as it is now, the furthest first. Returns how many, up to max. If some of the animation has
// to be read first there are none, and *missing is the frameset. Otherwise that is -1.
int screen_faces(const Screen* s, const ScreenHost* host, int item, ScreenFace* out, int max, int* missing);

// Something that changes whenever the canvas would look different, apart from pictures arriving.
uint32_t screen_mark(const Screen* s, const ScreenHost* host);

// Works out where everything is. Needed after scripts or the server change anything, and before drawing or pressing.
void screen_layout(Screen* s, const ScreenHost* host);
void screen_draw(Screen* s, const ScreenHost* host);
// After a list page has only been scrolled: draws no more than came into sight. 0 if all has to be drawn.
int screen_draw_scrolled(Screen* s, const ScreenHost* host);
void screen_draw_part(Screen* s, const ScreenHost* host, int from, int to); // only some of the items, in order

// Builds one model that is missing, which reads the SD card. Returns 0 once there is nothing left to build. Drawing
// leaves out what is not built yet.
int screen_prepare(Screen* s, const ScreenHost* host);

// Answers what scripts ask about friends, the clan and offers, for cs2_set_answers.
int screen_answer(const NetClient* net, int op, int value, const char* text, int* number, char* out, size_t size);

// Turns a page of a book that was made to fit, on or back. Returns 1 if the screen has to be laid out and drawn again.
int screen_fit_turn(Screen* s, int way, NetClient* net);
int screen_fit_can(const Screen* s, int way);
int screen_fit_scroll(Screen* s, int down); // the same for a long letter

// What can be done at a point, best first. Returns how many.
int screen_entries(const Screen* s, const ScreenHost* host, int x, int y, ScreenEntry* out, int max);

// The widest line of text once wrapped to a width, for cs2_set_text_width.
int screen_text_width(const GameFont* font, const char* text, int width);

// Tells the server, and does what the original does on this side. Returns 1 if the screen may have changed.
int screen_press(const ScreenEntry* e, NetClient* net);

// The deepest layer at a point that scrolls up and down, or NULL.
IfaceComponent* screen_scroller(const Screen* s, int x, int y);

// The layer whose scroll bar is at a point, or NULL. Only the older kind of interface has bars that are drawn for it.
const ScreenItem* screen_scroll_bar(const Screen* s, int x, int y);

// The bar beside a list made to fit: where it is on the canvas, how long, and how much of that is the thumb. 0 if it has none.
int screen_fit_bar(const Screen* s, int* x, int* room, int* thumb);

// What reacts to being pressed at a point by itself, such as the bar of a slider, or NULL.
const ScreenItem* screen_pressable(const Screen* s, int x, int y);
const ScreenItem* screen_holdable(const Screen* s, int x, int y); // one that does something as it is held or let go

// Puts what the server has said about an interface onto it. Only news after the version given. Returns 1 if there was any.
int screen_apply(int id, const NetClient* net, long after);

#endif
