/*
 * canvas.h - a very small drawing library for live graphics in C
 *
 * Opens one window and lets you draw on it. Everything you draw STAYS on
 * the canvas (the library remembers it), so you can draw a little, draw a
 * little more, and so on: you never have to redraw what was drawn before.
 *
 * The window looks after itself. It keeps showing your picture, and new
 * drawing appears within a twentieth of a second, while your program does
 * anything else: printf(), scanf(), a long loop. A plain program is fine:
 *
 *     canvas_open(800, 600, "Circle");
 *     printf("Radius? ");
 *     scanf("%lf", &r);
 *     canvas_fill_circle(400, 300, r);
 *     return 0;            the window stays up until you close it
 *
 * When main() returns, the window stays open until it is closed, so the
 * finished picture doesn't vanish. (canvas_close() closes it at once.)
 *
 * Coordinates are doubles, measured in canvas units:
 *   (0, 0) is the TOP-LEFT corner of the window,
 *   x grows to the right, y grows DOWNWARD,
 *   and at normal zoom 1 unit = 1 screen pixel.
 * Fractions are fine: canvas_line(10.0, 10.0, 10.25, 10.1) draws a line a
 * quarter of a unit long. It looks like a dot at normal zoom, but zoom in
 * and you see it exactly. Converting your own units (mm, polar, ...) into
 * canvas units is up to you.
 *
 * Typical use:
 *
 *     if (canvas_open(800, 800, "My program") != 0) return 1;
 *     canvas_color(255, 200, 0);
 *     for (...) {
 *         canvas_line(x1, y1, x2, y2);   draw the next piece
 *         canvas_marker(x2, y2);         show where the tool is now
 *         if (!canvas_show()) break;     update the window; stop if closed
 *         canvas_wait(10);               slow down so you can watch
 *     }
 *     canvas_wait_for_close();           keep the picture up until closed
 *     canvas_close();
 *
 * ESC, or closing the window, always ends the program (canvas_show()
 * returns 0). Nothing else on the keyboard or mouse is taken over unless
 * you ask for it:
 *
 *   canvas_view_controls(1) turns on zoom, pan and pause for a picture you
 *   want to inspect (example.c does this). Then the person watching can:
 *     scroll the mouse wheel   zoom in/out around the mouse pointer
 *     drag with the mouse      pan (move the view around)
 *     + / -  and arrow keys    zoom and pan from the keyboard
 *     0 (zero) or Home         back to the normal view
 *     SPACE                    pause/resume
 *   Zooming and panning only change what is SHOWN. Your program keeps
 *   drawing in the same coordinates and never needs to know.
 *
 *   Leave it off for a game or anything that reads the keyboard itself with
 *   canvas_key_down() and canvas_key_pressed(). A game redraws every frame:
 *
 *     while (canvas_show()) {
 *         if (canvas_key_down(CANVAS_KEY_LEFT)) angle -= 0.1;
 *         if (canvas_key_pressed(' ')) fire();
 *         ... move everything ...
 *         canvas_clear(0, 0, 0);          start the frame on a blank canvas
 *         ... draw everything ...
 *         canvas_wait(16);                about 60 frames a second
 *     }
 *
 * Build: compile canvas.c with your program and link with SDL2 and
 * SDL2_image (for PNG and JPG pictures), e.g.
 *     gcc -std=c99 main.c canvas.c $(sdl2-config --cflags --libs) -lSDL2_image -lm
 */
#ifndef CANVAS_H
#define CANVAS_H

/* Open the window. Returns 0 on success, -1 on failure (a message is
 * printed to stderr). The canvas starts filled with a dark background. */
int  canvas_open(int width, int height, const char *title);

/* Close the window and free everything. Safe to call more than once. */
void canvas_close(void);

/* Erase the whole canvas to this colour (0-255 each). */
void canvas_clear(int r, int g, int b);

/* Set the colour used by the drawing functions below (0-255 each). */
void canvas_color(int r, int g, int b);

/* The same, with transparency: alpha 255 is solid, 0 is invisible, and in
 * between lets what is underneath show through (try 100). */
void canvas_color_alpha(int r, int g, int b, int alpha);

/* Draw a solid line from (x1, y1) to (x2, y2). */
void canvas_line(double x1, double y1, double x2, double y2);

/* Draw a dashed line. The dash pattern carries on from one call to the
 * next, so many short dashed lines in a row still look dashed.
 * dash_length is in canvas units (try 6; fractions like 0.5 work too). */
void canvas_dashed_line(double x1, double y1, double x2, double y2,
                        double dash_length);

/* Draw a circle outline centred on (cx, cy). */
void canvas_circle(double cx, double cy, double radius);

/* Draw a single point (one pixel on screen; a small square when zoomed in). */
void canvas_point(double x, double y);

/* Rectangles: (x, y) is the top-left corner. canvas_rect draws the outline,
 * canvas_fill_rect fills it in. */
void canvas_rect(double x, double y, double width, double height);
void canvas_fill_rect(double x, double y, double width, double height);

/* A filled circle (canvas_circle above draws just the outline). */
void canvas_fill_circle(double cx, double cy, double radius);

/* Fill the shape whose corners are (x[0], y[0]) ... (x[n-1], y[n-1]), in
 * order around the edge. Dents are fine (a star works); edges that cross
 * each other are not drawn correctly. */
void canvas_fill_polygon(const double x[], const double y[], int n);

/* ---------------------------------------------------------------------
 * Pictures from files: PNG, JPG or BMP.
 * --------------------------------------------------------------------- */

/* Draw the picture in a file with its top-left corner at (x, y). Give a
 * width and height to stretch it, or 0 for both to use its own size (or 0
 * for one of them to keep its shape). The file is read only once, however
 * often you draw it, so drawing a sprite every frame is fine. Returns 0, or
 * -1 if the file can't be read (the reason is printed). */
int canvas_image(const char *filename, double x, double y,
                 double width, double height);

/* The size of the picture in a file, in pixels. Returns 0, or -1 if the
 * file can't be read. */
int canvas_image_size(const char *filename, int *width, int *height);

/* ---------------------------------------------------------------------
 * The pixel layer: a window-sized picture under everything else, that you
 * change and read one pixel at a time. Good for things made of pixels:
 * fractals, image filters, the Game of Life. canvas_clear() empties it.
 * Pixel (0, 0) is the top-left corner; pixels outside the window are
 * ignored.
 * --------------------------------------------------------------------- */

void canvas_set_pixel(int x, int y, int r, int g, int b);

/* Read the colour of a pixel in the pixel layer (the background colour if
 * nothing was set there). Returns 1, or 0 if (x, y) is outside the window. */
int  canvas_get_pixel(int x, int y, int *r, int *g, int *b);

/* Copy the picture in a file into the pixel layer with its top-left corner
 * at pixel (x, y), so canvas_get_pixel() can read it and canvas_set_pixel()
 * can change it. Returns 0, or -1 if the file can't be read. */
int  canvas_load_pixels(const char *filename, int x, int y);

/* ---------------------------------------------------------------------
 * Saving what's in the window.
 * --------------------------------------------------------------------- */

/* Save the window as you see it (without the marker) as a picture. The end
 * of the file name picks the kind: "out.png", "out.jpg" or "out.bmp".
 * Returns 0, or -1 if it couldn't be saved (the reason is printed). */
int canvas_save(const char *filename);

/* Write text in the current colour, drawn with lines like an old arcade
 * game. (x, y) is the top-left corner of the first letter, and size is the
 * height of a capital letter in canvas units (try 20). Letters, digits and
 * the punctuation on a keyboard work, '\n' starts a new line, and any other
 * character is left as a blank space. Example:
 *
 *     char line[40];
 *     snprintf(line, sizeof line, "SCORE %d", score);
 *     canvas_text(10, 10, 20, line);
 */
void canvas_text(double x, double y, double size, const char *text);

/* How wide canvas_text() would draw this text, in canvas units (the widest
 * line, if there are several). Handy for centring:
 *     canvas_text((width - canvas_text_width(40, "GAME OVER")) / 2, 300, 40, "GAME OVER");
 */
double canvas_text_width(double size, const char *text);

/* Show a crosshair "tool" at (x, y). Unlike lines, the marker is NOT
 * left behind: each call moves it. canvas_hide_marker() removes it. */
void canvas_marker(double x, double y);
void canvas_hide_marker(void);

/* Show everything drawn so far, right now. Returns 1 normally, or 0 if the
 * user closed the window (or pressed ESC), in which case your program should
 * stop drawing. You don't have to call it: new drawing shows by itself. A
 * game calls it once per frame, after drawing the whole frame, so the window
 * never shows a frame half-drawn. */
int  canvas_show(void);

/* Pause for this many milliseconds (1000 ms = 1 second). */
void canvas_wait(int milliseconds);

/* Keep showing the finished picture until the user closes the window. */
void canvas_wait_for_close(void);

/* ---------------------------------------------------------------------
 * Viewing mode: zoom, pan and pause. OFF until you turn it on.
 * --------------------------------------------------------------------- */

/* 1 = let the person watching zoom, pan and pause (see the top of this
 * file); 0 = don't, and go back to the normal view. */
void canvas_view_controls(int on);

/* ---------------------------------------------------------------------
 * The keyboard and the clock, for games and anything interactive.
 * --------------------------------------------------------------------- */

/* Keys: a letter or digit is just that character ('a', 'W', '3'; upper and
 * lower case are the same key), a space is ' ', Enter is '\n', and these: */
#define CANVAS_KEY_LEFT       1001
#define CANVAS_KEY_RIGHT      1002
#define CANVAS_KEY_UP         1003
#define CANVAS_KEY_DOWN       1004
#define CANVAS_KEY_BACKSPACE  1005

/* 1 while the key is being held down, otherwise 0. Use it for things that
 * keep happening as long as the key is held, like turning or thrusting. */
int canvas_key_down(int key);

/* 1 once for each time the key was pressed, otherwise 0. Use it for things
 * that should happen once per press, like firing. Presses are counted by
 * canvas_show(), so a quick tap between two frames is not missed. */
int canvas_key_pressed(int key);

/* Seconds since canvas_open(), to the millisecond. Use the difference
 * between two frames to move things at the same speed on any computer. */
double canvas_time(void);

/* ---------------------------------------------------------------------
 * The mouse.
 * --------------------------------------------------------------------- */

#define CANVAS_MOUSE_LEFT    1
#define CANVAS_MOUSE_MIDDLE  2
#define CANVAS_MOUSE_RIGHT   3

/* Where the mouse pointer is, in canvas units (the same units you draw in,
 * even when zoomed). Pass NULL for either one you don't need. */
void canvas_mouse(double *x, double *y);

/* 1 while the button is held down, otherwise 0. */
int  canvas_mouse_down(int button);

/* 1 once for each click of the button, otherwise 0, like
 * canvas_key_pressed(). Clicks are counted by canvas_show(). */
int  canvas_mouse_clicked(int button);

/* ---------------------------------------------------------------------
 * The console: printf() and scanf() in the window.
 * --------------------------------------------------------------------- */

/* After canvas_console(lines), the bottom of the window shows that many
 * lines of everything your program prints with printf() (or puts(),
 * putchar(), ...), and scanf() (or getchar(), fgets(stdin), ...) reads what
 * is typed in the window. Your program uses ordinary standard C; the window
 * just becomes its terminal. Everything printed is copied to the real
 * terminal as well. Ctrl+D in the window ends the input (EOF), and so does
 * closing the window. canvas_console(0) turns it off again. Returns 0, or -1
 * if it couldn't be turned on. */
int canvas_console(int lines);

#endif /* CANVAS_H */
