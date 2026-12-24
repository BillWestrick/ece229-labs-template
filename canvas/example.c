/*
 * example.c - shows how to use canvas.h
 *
 * Draws a dashed frame and a circle, then "traces" a looping curve a
 * little at a time with a marker following the pen, so you can watch
 * it being drawn.
 *
 * Build and run:   make example && ./example
 */
#include "canvas.h"
#include <math.h>
#include <stdio.h>

#define WIDTH  700
#define HEIGHT 700

int main(void)
{
    if (canvas_open(WIDTH, HEIGHT, "canvas example") != 0)
        return 1;

    /* Let whoever is watching zoom, pan and pause. A game would leave this
     * off and read the keys itself (see canvas_key_down in canvas.h). */
    canvas_view_controls(1);

    /* Things drawn once at the start stay on screen. */
    canvas_color(90, 90, 110);
    canvas_dashed_line(50, 50, 650, 50, 6);
    canvas_dashed_line(650, 50, 650, 650, 6);
    canvas_dashed_line(650, 650, 50, 650, 6);
    canvas_dashed_line(50, 650, 50, 50, 6);
    canvas_color(60, 120, 200);
    canvas_circle(350, 350, 280);

    /* Now trace a curve one short line at a time. */
    double prev_x = 350 + 250, prev_y = 350;
    for (int step = 1; step <= 2000; step++) {
        double t = step * 0.0063;            /* goes from 0 to about 4*pi */
        double x = 350 + 250 * cos(3 * t);
        double y = 350 + 250 * sin(2 * t);

        /* Colour slowly changes from yellow to red as the curve grows. */
        canvas_color(255, 220 - step / 10, 60);
        canvas_line(prev_x, prev_y, x, y);
        canvas_marker(x, y);

        if (!canvas_show())                  /* window closed: stop early */
            break;
        canvas_wait(5);

        prev_x = x;
        prev_y = y;
    }

    canvas_hide_marker();
    printf("Done. Scroll to zoom, drag to pan, 0 resets the view.\n");
    printf("Close the window (or press ESC) to exit.\n");
    canvas_wait_for_close();
    canvas_close();
    return 0;
}
