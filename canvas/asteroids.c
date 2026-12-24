/*
 * asteroids.c - a small Asteroids game built on the canvas library.
 *
 * Controls:
 *   LEFT / RIGHT (or A / D)   turn
 *   UP (or W)                 thrust
 *   SPACE                     fire
 *   ENTER                     play again after GAME OVER
 *   A-Z, BACKSPACE, ENTER     type your initials for a high score
 *   ESC                       quit
 *
 * Build:  make asteroids.exe        Run:  ./asteroids.exe
 * Then watch the desktop tab (Ports tab -> desktop (6080)).
 *
 * You can play this on day one, and you will be able to read every line of
 * it by Lecture 20. The notes in brackets, like (Lecture 14), say where each
 * idea is taught, so you can come back to this file as the semester goes on.
 *
 *   Lecture  1  #include, main(), #define, printf()
 *   Lecture  2  arithmetic with doubles, the % operator
 *   Lecture  3  if/else, && and ||, the ?: operator, toupper()
 *   Lecture  4  for, while, do-while, switch, break and continue
 *   Lecture  5  int versus double, casts
 *   Lecture  6  arrays (including a 2-D one), rand() and srand()
 *   Lecture  7  pointers: a function handing back two answers
 *   Lecture  8  functions, and declaring them before main()
 *   Lecture  9  one program in several files, a static variable, the Makefile
 *   Lecture 10  strings: char arrays and string literals
 *   Lecture 12  building a string with snprintf(), copying one with strcpy()
 *   Lecture 13  malloc() and free()
 *   Lecture 14  structs, and -> to reach into one through a pointer
 *   Lecture 15  enums
 *   Lecture 16  typedef, qsort() with a compare function, pointers to pointers
 *   Lecture 17  reading and writing a file (the high-score table)
 *   Lecture 19  a linked list (the rocks)
 *   Lecture 20  bit fiddling (this frame's controls, packed into one int)
 *
 * How it is put together: everything in the game lives in one struct. Each
 * frame the main loop
 *   1. reads the keys,
 *   2. moves everything by how much time has passed,
 *   3. checks what hit what,
 *   4. clears the canvas and draws everything again.
 *
 * Reading order: the types, then main() to see the whole game on one page,
 * then the functions it calls, grouped the same way as the declarations
 * above main().
 */
#include "canvas.h"       /* (Lecture 9) "quotes" for our own header */

#include <ctype.h>        /* toupper */
#include <math.h>         /* sin, cos, hypot, exp; link with -lm (Lecture 9) */
#include <stdio.h>
#include <stdlib.h>       /* rand, malloc, free, qsort */
#include <string.h>       /* strcpy, strcmp */
#include <time.h>

#define WIDTH   800
#define HEIGHT  600
#define PI      3.14159265358979323846

#define MAX_BULLETS   8
#define ROCK_CORNERS 11        /* points around each rock's jagged outline */

#define SHIP_SIZE     12.0     /* about the ship's radius, in pixels */
#define TURN_SPEED     4.5     /* radians per second */
#define THRUST       260.0     /* pixels per second, per second */
#define DRAG           0.5     /* how quickly the ship slows when coasting */
#define MAX_SPEED    420.0
#define BULLET_SPEED 520.0
#define BULLET_LIFE    0.9     /* seconds before a bullet disappears */
#define START_LIVES    3
#define SAFE_TIME      2.5     /* seconds a new ship can't be hit */
#define RESPAWN_DELAY  1.5     /* seconds between losing a ship and the next */

#define SCORE_FILE  "asteroids_scores.txt"
#define TOP_SCORES  5
#define INITIALS    3          /* letters in a high-score name */

/* (Lecture 15) An enum gives names to a few related numbers. A rock's size
 * is also how many more times it can break, and indexes the points table. */
enum rock_size { SMALL = 1, MEDIUM = 2, LARGE = 3 };

enum game_state { PLAYING, ENTER_INITIALS, GAME_OVER };

/* (Lecture 20) This frame's controls, one bit each, so all of them travel
 * together in a single unsigned int. 1 << n is a number with only bit n set. */
#define CONTROL_LEFT    (1u << 0)
#define CONTROL_RIGHT   (1u << 1)
#define CONTROL_THRUST  (1u << 2)
#define CONTROL_FIRE    (1u << 3)

/* (Lecture 14) A struct keeps everything about one thing together. */
struct ship {
    double x, y;               /* position */
    double vx, vy;             /* velocity, pixels per second */
    double angle;              /* 0 = pointing up, growing clockwise */
    int    alive;
    int    thrusting;
    double safe_until;         /* canvas_time() when it can be hit again */
};

/* (Lecture 19) The rocks are a linked list: each rock points to the next.
 * Rocks keep appearing and disappearing and there's no sensible maximum, so
 * a list that grows and shrinks one rock at a time fits them. */
struct rock {
    enum rock_size size;
    double x, y, vx, vy;
    double radius;
    double angle, spin;        /* rocks turn slowly as they drift */
    double corner[ROCK_CORNERS]; /* how far each corner sticks out (0.7-1.2) */
    struct rock *next;         /* the next rock, or NULL at the end */
};

/* Bullets are the opposite case: there are never more than a few, so a
 * fixed array (Lecture 6) with an "in use" flag per slot is simpler. */
struct bullet {
    int    active;
    double x, y, vx, vy;
    double life;               /* seconds left */
};

/* (Lecture 16) typedef gives a type a shorter name: HighScore instead of
 * struct high_score. */
typedef struct high_score {
    int  score;
    int  level;
    char initials[INITIALS + 1];   /* (Lecture 10) room for the '\0' too */
} HighScore;

struct game {
    struct ship   ship;
    struct rock  *rocks;       /* first rock in the list, NULL when none left */
    struct bullet bullets[MAX_BULLETS];
    int    score;
    int    lives;
    int    level;
    enum game_state state;
    double respawn_at;         /* when the next ship appears (if dead) */
    double message_until;      /* show "LEVEL n" until this time */
    HighScore best[TOP_SCORES];
    int    nbest;              /* how many entries of best[] are filled */
    int    new_best;           /* where this game landed in best[], or -1 */
    char   typing[INITIALS + 1]; /* initials typed so far, as a string */
    int    ntyping;            /* how many letters are in typing[] */
};

/* (Lecture 8) Every function in this file, in the order they appear below
 * main(). Declaring them up here is what lets main() come first. */

/* Small helpers */
double random_between(double lo, double hi);
double wrap(double value, double limit);
double distance(double x1, double y1, double x2, double y2);
void turn_point(double cx, double cy, double angle, double forward,
                double side, double *x, double *y);

/* The list of rocks */
void add_rock(struct game *g, double x, double y, enum rock_size size);
void remove_rock(struct rock **link);
void free_rocks(struct game *g);

/* Setting things up */
void place_ship(struct game *g, double now);
void start_level(struct game *g, double now);
void new_game(struct game *g, double now);

/* One frame of the game */
unsigned read_controls(void);
void fire(struct game *g);
void steer_ship(struct game *g, unsigned controls, double dt);
void move_everything_else(struct game *g, double dt);
void break_rock(struct game *g, struct rock **link);
void check_hits(struct game *g, double now);
void lose_ship(struct game *g, double now);

/* The high-score table */
int makes_the_table(const struct game *g);
void forget_letter_presses(void);
void type_initials(struct game *g);
int compare_scores(const void *a, const void *b);
int load_scores(HighScore best[], int max);
void save_scores(const HighScore best[], int count);
void record_score(struct game *g);

/* Drawing */
void draw_ship_shape(double x, double y, double angle, double scale);
void draw_ship(const struct game *g, double now);
void draw_rock(const struct rock *r);
void draw_centred(double y, double size, const char *text);
void draw_high_scores(const struct game *g, double y);
void draw_initials_entry(const struct game *g, double now);
void draw_everything(const struct game *g, double now);

/* ---------------------------------------------------------------- */

int main(void)
{
    if (canvas_open(WIDTH, HEIGHT, "Asteroids") != 0) {
        return 1;
    }
    srand((unsigned)time(NULL));         /* (Lecture 6) a new game each run */

    /* (Lecture 9) static: the game lives for the whole program instead of on
     * the stack, and starts zeroed, so its rock list starts empty. */
    static struct game game;
    game.nbest = load_scores(game.best, TOP_SCORES);
    double last = canvas_time();
    new_game(&game, last);

    /* No canvas_view_controls(1) here: the arrow keys and SPACE are ours. */
    while (canvas_show()) {
        double now = canvas_time();
        double dt = now - last;          /* seconds since the last frame */
        last = now;
        if (dt > 0.05) {                 /* don't jump after a hiccup */
            dt = 0.05;
        }

        /* Read the keys every frame, even when they aren't used, so presses
         * don't pile up and all go off at once later. */
        unsigned controls = read_controls();
        int enter_pressed = canvas_key_pressed('\n');

        if (game.state == ENTER_INITIALS) {
            move_everything_else(&game, dt);
            type_initials(&game);
            if (enter_pressed && game.ntyping > 0) {
                record_score(&game);
                game.state = GAME_OVER;
            }
        } else if (game.state == GAME_OVER) {
            move_everything_else(&game, dt);   /* rocks drift behind GAME OVER */
            if (enter_pressed) {
                new_game(&game, now);
            }
        } else {
            if (game.ship.alive) {
                steer_ship(&game, controls, dt);
                if (controls & CONTROL_FIRE) {     /* (Lecture 20) test one bit */
                    fire(&game);
                }
            } else if (now >= game.respawn_at) {
                place_ship(&game, now);
            }
            move_everything_else(&game, dt);
            check_hits(&game, now);
            if (game.rocks == NULL) {          /* every rock is gone */
                game.level++;
                start_level(&game, now);
            }
        }

        draw_everything(&game, now);
        canvas_wait(16);                 /* about 60 frames a second */
    }

    printf("Final score: %d (level %d)\n", game.score, game.level);
    free_rocks(&game);                   /* (Lecture 13) give back every malloc */
    canvas_close();
    return 0;
}

/* ---------------------------------------------------------------- */
/* Small helpers                                                     */
/* ---------------------------------------------------------------- */

/* A random double from lo up to hi. */
double random_between(double lo, double hi)
{
    /* (Lecture 5) the cast makes this a double division, not an int one */
    return lo + (hi - lo) * (rand() / (double)RAND_MAX);
}

/* Fly off one edge, come back on the opposite one. */
double wrap(double value, double limit)
{
    if (value < 0) {
        return value + limit;
    }
    if (value >= limit) {
        return value - limit;
    }
    return value;
}

double distance(double x1, double y1, double x2, double y2)
{
    return hypot(x2 - x1, y2 - y1);
}

/* Where a point ends up when a shape at (cx, cy) is turned by `angle`.
 * `forward` is along the direction the shape points, `side` is to its right.
 * (Lecture 7) A function can only return one value, so the two answers come
 * back through the pointers x and y. */
void turn_point(double cx, double cy, double angle, double forward,
                double side, double *x, double *y)
{
    *x = cx + forward * sin(angle) + side * cos(angle);
    *y = cy - forward * cos(angle) + side * sin(angle);
}

/* ---------------------------------------------------------------- */
/* The list of rocks                                                 */
/* ---------------------------------------------------------------- */

/* Make a new rock and put it at the front of the list. */
void add_rock(struct game *g, double x, double y, enum rock_size size)
{
    struct rock *r = malloc(sizeof *r);    /* (Lecture 13) */
    if (r == NULL) {
        return;                            /* out of memory: no new rock */
    }
    r->size = size;
    r->x = x;
    r->y = y;

    switch (size) {                        /* (Lecture 4) */
    case LARGE:  r->radius = 42.0; break;
    case MEDIUM: r->radius = 24.0; break;
    case SMALL:  r->radius = 13.0; break;
    }

    /* Smaller rocks move faster, and every level a little faster still. */
    double speed = random_between(30.0, 70.0) * (4 - size) * (1.0 + 0.1 * g->level);
    double heading = random_between(0.0, 2 * PI);
    r->vx = speed * cos(heading);
    r->vy = speed * sin(heading);

    r->angle = random_between(0.0, 2 * PI);
    r->spin = random_between(-1.0, 1.0);
    for (int c = 0; c < ROCK_CORNERS; c++) {
        r->corner[c] = random_between(0.7, 1.2);
    }

    r->next = g->rocks;                    /* (Lecture 19) link it in first */
    g->rocks = r;
}

/* Take a rock out of the list and free it.
 * (Lecture 16) `link` is a pointer to a pointer: the address of whatever
 * points at this rock, either g->rocks or the previous rock's next. Changing
 * *link unhooks the rock without needing to know which of those it is.
 *
 *   Removing   link is        so *link = gone->next does
 *   first      &g->rocks      g->rocks = gone->next    (the head moves on)
 *   any other  &prev->next    prev->next = gone->next  (prev skips over it)
 *
 * (Lecture 19) Compare the usual way, which tracks the rock before this one
 * and has to treat the first rock as a special case:
 *
 *     if (prev == NULL) {
 *         g->rocks = cur->next;      removing the first rock
 *     } else {
 *         prev->next = cur->next;
 *     }
 *     free(cur);
 *
 * Both are correct. Here the special case disappears, because the head
 * pointer and every next pointer are the same kind of thing: a pointer to a
 * rock, stored somewhere. check_hits() walks the list by those pointers
 * (link = &(*link)->next), so when it finds a hit, link is already the
 * pointer that has to change. */
void remove_rock(struct rock **link)
{
    struct rock *gone = *link;
    *link = gone->next;
    free(gone);
}

void free_rocks(struct game *g)
{
    while (g->rocks != NULL) {
        remove_rock(&g->rocks);
    }
}

/* ---------------------------------------------------------------- */
/* Setting things up                                                 */
/* ---------------------------------------------------------------- */

void place_ship(struct game *g, double now)
{
    struct ship *s = &g->ship;
    s->x = WIDTH / 2.0;
    s->y = HEIGHT / 2.0;
    s->vx = 0;
    s->vy = 0;
    s->angle = 0;
    s->alive = 1;
    s->thrusting = 0;
    s->safe_until = now + SAFE_TIME;
}

/* A new wave of big rocks, none of them right on top of the ship. */
void start_level(struct game *g, double now)
{
    int count = 3 + g->level;
    for (int i = 0; i < count; i++) {
        double x, y;
        do {                                /* (Lecture 4) try until it's far enough */
            x = random_between(0, WIDTH);
            y = random_between(0, HEIGHT);
        } while (distance(x, y, WIDTH / 2.0, HEIGHT / 2.0) < 180.0);
        add_rock(g, x, y, LARGE);
    }
    g->message_until = now + 2.0;
}

void new_game(struct game *g, double now)
{
    free_rocks(g);
    for (int i = 0; i < MAX_BULLETS; i++) {
        g->bullets[i].active = 0;
    }
    g->score = 0;
    g->lives = START_LIVES;
    g->level = 1;
    g->state = PLAYING;
    g->new_best = -1;
    g->ntyping = 0;
    g->typing[0] = '\0';
    place_ship(g, now);
    start_level(g, now);
}

/* ---------------------------------------------------------------- */
/* One frame of the game                                             */
/* ---------------------------------------------------------------- */

/* (Lecture 20) Set one bit for each control in use this frame. */
unsigned read_controls(void)
{
    unsigned controls = 0;
    if (canvas_key_down(CANVAS_KEY_LEFT) || canvas_key_down('a')) {
        controls |= CONTROL_LEFT;
    }
    if (canvas_key_down(CANVAS_KEY_RIGHT) || canvas_key_down('d')) {
        controls |= CONTROL_RIGHT;
    }
    if (canvas_key_down(CANVAS_KEY_UP) || canvas_key_down('w')) {
        controls |= CONTROL_THRUST;
    }
    if (canvas_key_pressed(' ')) {
        controls |= CONTROL_FIRE;
    }
    return controls;
}

void fire(struct game *g)
{
    struct ship *s = &g->ship;
    for (int i = 0; i < MAX_BULLETS; i++) {
        struct bullet *b = &g->bullets[i];
        if (b->active) {
            continue;                      /* (Lecture 4) this slot is taken */
        }
        b->active = 1;
        turn_point(s->x, s->y, s->angle, SHIP_SIZE + 2, 0, &b->x, &b->y);
        b->vx = s->vx + BULLET_SPEED * sin(s->angle);
        b->vy = s->vy - BULLET_SPEED * cos(s->angle);
        b->life = BULLET_LIFE;
        return;
    }
    /* All bullets are already flying: no shot. */
}

void steer_ship(struct game *g, unsigned controls, double dt)
{
    struct ship *s = &g->ship;             /* (Lecture 14) s->x is (*s).x */

    if (controls & CONTROL_LEFT) {
        s->angle -= TURN_SPEED * dt;
    }
    if (controls & CONTROL_RIGHT) {
        s->angle += TURN_SPEED * dt;
    }

    s->thrusting = (controls & CONTROL_THRUST) != 0;
    if (s->thrusting) {
        s->vx += THRUST * sin(s->angle) * dt;
        s->vy -= THRUST * cos(s->angle) * dt;
    }

    /* Coasting slows the ship down gradually, and there is a top speed. */
    double keep = exp(-DRAG * dt);
    s->vx *= keep;
    s->vy *= keep;
    double speed = hypot(s->vx, s->vy);
    if (speed > MAX_SPEED) {
        s->vx *= MAX_SPEED / speed;
        s->vy *= MAX_SPEED / speed;
    }

    s->x = wrap(s->x + s->vx * dt, WIDTH);
    s->y = wrap(s->y + s->vy * dt, HEIGHT);
}

void move_everything_else(struct game *g, double dt)
{
    for (int i = 0; i < MAX_BULLETS; i++) {
        struct bullet *b = &g->bullets[i];
        if (!b->active) {
            continue;
        }
        b->x = wrap(b->x + b->vx * dt, WIDTH);
        b->y = wrap(b->y + b->vy * dt, HEIGHT);
        b->life -= dt;
        if (b->life <= 0) {
            b->active = 0;
        }
    }
    /* (Lecture 19) Walk the list: start at the first rock, follow next. */
    for (struct rock *r = g->rocks; r != NULL; r = r->next) {
        r->x = wrap(r->x + r->vx * dt, WIDTH);
        r->y = wrap(r->y + r->vy * dt, HEIGHT);
        r->angle += r->spin * dt;
    }
}

/* A rock that is hit breaks into two smaller ones, or vanishes if small. */
void break_rock(struct game *g, struct rock **link)
{
    const int points[] = { 0, 100, 50, 20 };   /* indexed by size */
    struct rock *r = *link;
    enum rock_size size = r->size;
    double x = r->x, y = r->y;

    g->score += points[size];
    remove_rock(link);                     /* r is freed: use the copies above */
    if (size > SMALL) {
        add_rock(g, x, y, size - 1);
        add_rock(g, x, y, size - 1);
    }
}

void check_hits(struct game *g, double now)
{
    /* Bullets against rocks. `link` walks the list one "next" pointer at a
     * time, so a hit rock can be unhooked where it is (see remove_rock). */
    for (int b = 0; b < MAX_BULLETS; b++) {
        struct bullet *shot = &g->bullets[b];
        if (!shot->active) {
            continue;
        }
        for (struct rock **link = &g->rocks; *link != NULL; link = &(*link)->next) {
            if (distance(shot->x, shot->y, (*link)->x, (*link)->y) < (*link)->radius) {
                shot->active = 0;
                break_rock(g, link);
                break;                     /* this bullet is used up */
            }
        }
    }

    /* Rocks against the ship. */
    struct ship *s = &g->ship;
    if (!s->alive || now < s->safe_until) {
        return;
    }
    for (struct rock **link = &g->rocks; *link != NULL; link = &(*link)->next) {
        if (distance(s->x, s->y, (*link)->x, (*link)->y)
                < (*link)->radius + SHIP_SIZE * 0.7) {
            break_rock(g, link);
            lose_ship(g, now);
            return;
        }
    }
}

void lose_ship(struct game *g, double now)
{
    g->ship.alive = 0;
    g->lives--;
    if (g->lives > 0) {
        g->respawn_at = now + RESPAWN_DELAY;
    } else if (makes_the_table(g)) {
        g->state = ENTER_INITIALS;         /* ask for initials first */
        g->ntyping = 0;
        g->typing[0] = '\0';
        forget_letter_presses();
    } else {
        g->state = GAME_OVER;
    }
}

/* ---------------------------------------------------------------- */
/* The high-score table                                              */
/* ---------------------------------------------------------------- */

/* Is this game's score good enough for the table? */
int makes_the_table(const struct game *g)
{
    if (g->score <= 0) {
        return 0;
    }
    return g->nbest < TOP_SCORES || g->score > g->best[g->nbest - 1].score;
}

/* A and D and W also steer the ship, so presses of them pile up during the
 * game. Throw those away before asking for initials, or the first letters
 * would already be filled in. */
void forget_letter_presses(void)
{
    for (int c = 'a'; c <= 'z'; c++) {
        while (canvas_key_pressed(c)) {
            /* nothing: each call uses up one press */
        }
    }
    while (canvas_key_pressed(CANVAS_KEY_BACKSPACE)) {
        /* the same for Backspace */
    }
}

/* Add each letter pressed this frame, up to INITIALS of them. */
void type_initials(struct game *g)
{
    /* (Lecture 5) a char is a small number, so a loop can count 'a' to 'z' */
    for (int c = 'a'; c <= 'z'; c++) {
        if (canvas_key_pressed(c) && g->ntyping < INITIALS) {
            g->typing[g->ntyping] = (char)toupper(c);   /* (Lecture 3) */
            g->ntyping++;
            g->typing[g->ntyping] = '\0';  /* (Lecture 10) keep it a string */
        }
    }
    if (canvas_key_pressed(CANVAS_KEY_BACKSPACE) && g->ntyping > 0) {
        g->ntyping--;
        g->typing[g->ntyping] = '\0';
    }
}

/* (Lecture 16) qsort() can sort anything, because we tell it how to compare
 * two items. It hands us two void pointers; we know they are HighScores.
 * Return negative if a goes first, positive if b goes first, 0 if a tie.
 * Highest score first. (b->score - a->score would also work here, but this
 * form can never overflow.) */
int compare_scores(const void *a, const void *b)
{
    const HighScore *x = a;
    const HighScore *y = b;
    return (y->score > x->score) - (y->score < x->score);
}

/* (Lecture 17) Read up to `max` lines of "score level initials" from the file.
 * Returns how many it read. No file yet is fine: that's just 0 scores. */
int load_scores(HighScore best[], int max)
{
    FILE *f = fopen(SCORE_FILE, "r");
    if (f == NULL) {
        return 0;
    }
    int count = 0;
    /* %3s reads at most 3 characters, so initials[] can't overflow. */
    while (count < max
           && fscanf(f, "%d %d %3s", &best[count].score, &best[count].level,
                     best[count].initials) == 3) {
        count++;
    }
    fclose(f);
    return count;
}

void save_scores(const HighScore best[], int count)
{
    FILE *f = fopen(SCORE_FILE, "w");
    if (f == NULL) {
        fprintf(stderr, "asteroids: can't save the high scores to %s\n", SCORE_FILE);
        return;
    }
    for (int i = 0; i < count; i++) {
        fprintf(f, "%d %d %s\n", best[i].score, best[i].level, best[i].initials);
    }
    fclose(f);
}

/* Add this game to the table, sort it, keep the top few, and save it. */
void record_score(struct game *g)
{
    HighScore all[TOP_SCORES + 1];
    int count = g->nbest;
    for (int i = 0; i < count; i++) {
        all[i] = g->best[i];
    }
    all[count].score = g->score;
    all[count].level = g->level;
    strcpy(all[count].initials, g->typing);    /* (Lecture 12) */
    count++;

    qsort(all, count, sizeof all[0], compare_scores);

    if (count > TOP_SCORES) {
        count = TOP_SCORES;                /* the lowest one drops off */
    }
    g->new_best = -1;
    for (int i = 0; i < count; i++) {
        g->best[i] = all[i];
        if (g->new_best < 0 && all[i].score == g->score && all[i].level == g->level
                && strcmp(all[i].initials, g->typing) == 0) {
            g->new_best = i;               /* highlight this one on screen */
        }
    }
    g->nbest = count;
    save_scores(g->best, count);
}

/* ---------------------------------------------------------------- */
/* Drawing                                                           */
/* ---------------------------------------------------------------- */

/* The ship as a closed outline of points (forward, side) around its centre.
 * Used for the ship itself and for the small "lives left" icons. */
void draw_ship_shape(double x, double y, double angle, double scale)
{
    const double shape[][2] = {            /* (Lecture 6) a 2-D array */
        {  14,  0 },               /* nose */
        { -10, -9 },               /* back left */
        {  -6,  0 },               /* notch */
        { -10,  9 },               /* back right */
    };
    int n = sizeof shape / sizeof shape[0];    /* how many points */
    for (int i = 0; i < n; i++) {
        int next = (i + 1) % n;                /* the last joins the first */
        double x1, y1, x2, y2;
        turn_point(x, y, angle, shape[i][0] * scale, shape[i][1] * scale, &x1, &y1);
        turn_point(x, y, angle, shape[next][0] * scale, shape[next][1] * scale, &x2, &y2);
        canvas_line(x1, y1, x2, y2);
    }
}

void draw_ship(const struct game *g, double now)
{
    const struct ship *s = &g->ship;
    if (!s->alive) {
        return;
    }
    /* A ship that can't be hit yet blinks. (Lecture 2) % 2 is 0 or 1. */
    if (now < s->safe_until && (int)(now * 8) % 2 == 0) {
        return;
    }
    canvas_color(230, 240, 255);
    draw_ship_shape(s->x, s->y, s->angle, 1.0);

    if (s->thrusting && (int)(now * 30) % 2 == 0) {     /* flickering flame */
        double x1, y1, x2, y2, x3, y3;
        turn_point(s->x, s->y, s->angle, -8, -4, &x1, &y1);
        turn_point(s->x, s->y, s->angle, -18, 0, &x2, &y2);
        turn_point(s->x, s->y, s->angle, -8, 4, &x3, &y3);
        canvas_color(255, 150, 40);
        canvas_line(x1, y1, x2, y2);
        canvas_line(x2, y2, x3, y3);
    }
}

void draw_rock(const struct rock *r)
{
    double first_x = 0, first_y = 0, prev_x = 0, prev_y = 0;
    for (int c = 0; c < ROCK_CORNERS; c++) {
        double a = r->angle + 2 * PI * c / ROCK_CORNERS;
        double x = r->x + r->radius * r->corner[c] * cos(a);
        double y = r->y + r->radius * r->corner[c] * sin(a);
        if (c == 0) {
            first_x = x;
            first_y = y;
        } else {
            canvas_line(prev_x, prev_y, x, y);
        }
        prev_x = x;
        prev_y = y;
    }
    canvas_line(prev_x, prev_y, first_x, first_y);    /* close the outline */
}

/* (Lecture 10) text is a string: a char array ending in '\0'. */
void draw_centred(double y, double size, const char *text)
{
    canvas_text((WIDTH - canvas_text_width(size, text)) / 2, y, size, text);
}

void draw_high_scores(const struct game *g, double y)
{
    char line[64];
    canvas_color(255, 255, 255);
    draw_centred(y, 16, "HIGH SCORES");
    for (int i = 0; i < g->nbest; i++) {
        snprintf(line, sizeof line, "%d.  %-3s %6d  LEVEL %d",
                 i + 1, g->best[i].initials, g->best[i].score, g->best[i].level);
        /* (Lecture 3) ?: picks one of two values: yellow for this game's score */
        canvas_color(255, 255, i == g->new_best ? 0 : 255);
        draw_centred(y + 30 + i * 24, 14, line);
    }
}

void draw_everything(const struct game *g, double now)
{
    canvas_clear(0, 0, 0);

    canvas_color(170, 170, 170);
    for (const struct rock *r = g->rocks; r != NULL; r = r->next) {
        draw_rock(r);
    }

    canvas_color(255, 255, 120);
    for (int i = 0; i < MAX_BULLETS; i++) {
        if (g->bullets[i].active) {
            canvas_circle(g->bullets[i].x, g->bullets[i].y, 1.5);
        }
    }

    draw_ship(g, now);

    /* Score, lives and level along the top.
     * (Lecture 12) snprintf builds a string like printf would print it, and
     * never writes past the end of line[]. */
    char line[40];
    canvas_color(255, 255, 255);
    snprintf(line, sizeof line, "%d", g->score);
    canvas_text(20, 16, 22, line);
    for (int i = 0; i < g->lives; i++) {
        draw_ship_shape(30 + i * 24, 66, 0, 0.7);
    }
    snprintf(line, sizeof line, "LEVEL %d", g->level);
    canvas_text(WIDTH - 20 - canvas_text_width(16, line), 16, 16, line);

    if (g->state == ENTER_INITIALS) {
        draw_initials_entry(g, now);
    } else if (g->state == GAME_OVER) {
        canvas_color(255, 90, 90);
        draw_centred(110, 48, "GAME OVER");
        draw_high_scores(g, 220);
        canvas_color(255, 255, 255);
        draw_centred(HEIGHT - 70, 16, "PRESS ENTER TO PLAY AGAIN");
    } else if (now < g->message_until) {
        canvas_color(120, 200, 255);
        snprintf(line, sizeof line, "LEVEL %d", g->level);
        draw_centred(HEIGHT / 2.0 - 80, 32, line);
    }
}

/* "NEW HIGH SCORE!" and the letters typed so far, like "B M _". */
void draw_initials_entry(const struct game *g, double now)
{
    canvas_color(255, 90, 90);
    draw_centred(110, 48, "GAME OVER");
    canvas_color(255, 255, 0);
    draw_centred(210, 24, "NEW HIGH SCORE!");
    canvas_color(255, 255, 255);
    draw_centred(260, 16, "TYPE YOUR INITIALS");

    char shown[2 * INITIALS];          /* a letter or a mark, then a space */
    int blink = (int)(now * 3) % 2;
    for (int i = 0; i < INITIALS; i++) {
        if (i < g->ntyping) {
            shown[2 * i] = g->typing[i];
        } else if (i == g->ntyping && blink) {
            shown[2 * i] = '_';        /* where the next letter goes */
        } else {
            shown[2 * i] = ' ';
        }
        shown[2 * i + 1] = ' ';
    }
    shown[2 * INITIALS - 1] = '\0';    /* replaces the last space */
    canvas_color(255, 255, 0);
    draw_centred(310, 44, shown);

    canvas_color(255, 255, 255);
    draw_centred(HEIGHT - 70, 16, "BACKSPACE TO FIX, ENTER WHEN DONE");
}
