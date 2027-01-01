# ECE 229: your lab repository

This is where you write your C programs this semester. It comes set up with the
compiler, the editor settings this course uses, and **Donna**, the course assistant.

> **Labs are submitted on Brightspace.** This repository is where your work *lives*:
> it keeps it safe and versioned. But turning a lab in means uploading the file to
> Brightspace. Committing is not submitting.

## Writing and running a program

1. Open the `.c` file you want to build.
2. Press **Ctrl+Shift+B** (**Cmd+Shift+B** on a Mac) to compile it.
3. Run it from the terminal. The program is next to your source file with an `.exe`
   extension:

   ```
   ./lab01/hello.exe
   ```

Or press the **▷ Run** button at the top right of the editor, which compiles the file
and runs it in one step. Its little arrow opens a menu with **Run with arguments...**,
**Debug this file**, **Debug with arguments...**, **Compile & ask Donna** and **Run &
test with Donna**; the button remembers the last one you picked.

**Run with arguments...** is for programs that read `argc` and `argv`. It asks for
what you'd type after the program's name in the terminal, so for
`./letter_count.exe twocities.txt` you type `twocities.txt`. File names are from the
program's own folder. Next time it offers what you typed before. (If your menu
doesn't have it, run `donna update` and reload the window.)

The build uses `gcc -Wall -Wextra -std=gnu99`, the same flags used everywhere else in
this course, so the warnings you see are the warnings your instructor sees. **Warnings
are not noise.** In C they are usually the compiler telling you about a bug that will
bite you later.

## Debugging: watching your program run

When a program compiles but gives the wrong answer, step through it instead of guessing.

1. Open the `.c` file and click just left of a line number where you want the
   program to pause. A red dot appears: that's a breakpoint. (To start from the
   very top, put it on the first line inside `main`.)
2. Press **F5** (or choose **Debug this file** from the ▷ button's menu at the top
   right). It builds with debugging turned on and runs until it reaches a
   breakpoint. With no breakpoint it just runs to the end, the same as anywhere
   else you use VS Code.
3. Press **F10** to run one line at a time (**F11** steps into a function call).
4. Watch your variables in **VARIABLES** on the left, or hover over one in the code.
5. Press **F5** again to run on to the next breakpoint.

Your program's input and output are in the terminal panel at the bottom. Graphics
programs debug the same way; their window is on the desktop tab.

Two more ways to start, in the list at the top of the **Run and Debug** view (the
play button with a bug, on the left). F5 starts whichever you picked last.

- **Debug the open file, with arguments** asks for the program's command-line
  arguments first (so does **Debug with arguments...** on the ▷ menu).
- **Debug a make project** is for a program made of several `.c` files with a
  Makefile, like the maze in Lecture 9 or `canvas/`. Open any of its files and press
  F5: it runs `make` in that folder and debugs the program make built. If make
  built more than one, it picks the one named after the open file
  (`asteroids.c` gives `asteroids.exe`), or else the newest. The Makefile needs
  `-g` in `CFLAGS`, as the course's do; it warns you if it's missing. It debugs
  the program through a link called `.debug.exe` in that folder, so that name is
  what the debugger shows (git ignores it).

## Graphics: programs that draw

The `canvas/` folder holds a small library that lets a C program open a window and
draw lines while it runs. The window appears on a Linux desktop that you open in a
browser tab:

1. Open the **Ports** tab (next to Terminal), find **desktop (6080)**, and click the
   globe icon. Click **Connect** and enter the password `vscode`.
2. Back in the terminal, build and run the demo:

   ```
   cd canvas
   make
   ./example.exe
   ```

3. Watch the desktop tab. Scroll to zoom, drag to pan, press Space to pause and Esc to quit.

There's a game too: `./asteroids.exe` (`make` builds it). Turn with the left and
right arrows, thrust with up, fire with Space. A top-five score asks for your initials, and the table is saved. You can
play it today, and by Lecture 20 you'll be able to read every line of
`canvas/asteroids.c`. Notes in it say which lecture teaches each part.

The demo turns on zooming, panning and pausing with `canvas_view_controls(1)`.
Leave that out when your program uses the keyboard itself, like a game:
`canvas_key_down()`, `canvas_key_pressed()` and `canvas_time()` are there for that,
and `canvas_text()` writes a score or a message on the screen.

It can also fill shapes, use see-through colours, draw PNG and JPG pictures, work
with single pixels, follow the mouse, and save what's in the window to a picture
file. `canvas.h` lists them all.

A graphics program is still an ordinary C program: `printf()` and `scanf()` work in
the terminal, and the window keeps up with your drawing by itself. Add
`canvas_console(8)` and the program's printing and typing happen in the window
instead.

`canvas/canvas.h` explains every function. To use it in your own program, put
`#include "canvas.h"` at the top. Your program can be in any folder (`lab05/`, a
project folder, wherever): you don't copy anything into it.

- **Ctrl+Shift+B**, **F5** and the **▷ Run** button see the `#include` and add the
  library for you.
- In the terminal, use `canvas-gcc` where you would type `gcc`:

    ```
    canvas-gcc -Wall mygame.c -o mygame.exe
    ./mygame.exe
    ```

    It runs gcc with `canvas.c` and the graphics library added, and prints the whole
    gcc line so you can see what it did.
- Donna's **Compile & ask** and `donna compile` add the library too.

## Saving your work

Saving the file in the editor is *not* enough: Codespaces are temporary.

1. **Stage**: Source Control icon on the left, then `+` next to each changed file.
2. **Commit**: write a short description, press Commit.
3. **Sync**: press Sync Changes. *Now* it's on GitHub.

Do this at the end of every session. It takes ten seconds and it has saved a lot of
people's labs.

### Used the Lab Bench too?

The [Lab Bench](https://ece229.donna.zone/bench/) on the course site pushes to this same
repository. When you switch, push from the one you were using, then pull in the one you're
moving to: **Pull** on the bench, **Sync Changes** here. A down arrow with a number next to
Sync Changes means GitHub has work this Codespace doesn't have yet.

If a push here is rejected ("fetch first", or "the remote contains work that you do not
have locally"), nothing is broken. In the terminal:

```bash
git add -A
git commit -m "work in progress"
git pull --no-rebase --no-edit
git push
```

If the pull says **CONFLICT**, the same lines changed in both places: open the file, pick
**Accept Current Change**, **Accept Incoming Change** or **Accept Both Changes**, save, then
`git add` the file, `git commit --no-edit` and `git push`. Donna can walk you through it.

## Don't run out of Codespace time

GitHub gives every account a free monthly allowance for Codespaces. If you use it up,
you can't open your Codespace again until next month, so look after it:

- **Stop your Codespace when you're done.** Press **Ctrl+Shift+P**, type `stop`, and
  choose **Codespaces: Stop Current Codespace**. Your files are kept. It also stops by
  itself after you've been away for a while, but don't count on that; closing the
  browser tab does *not* stop it right away.
- **Use the standard 2-core machine.** A bigger machine uses your hours faster: a
  4-core machine uses them twice as fast, and C programs don't need it.
- **Keep one Codespace.** Each Codespace uses storage for as long as it exists, even
  when it's stopped. Delete any extras at <https://github.com/codespaces>, after
  you've committed and synced their work.
- **Check how much you've used** at <https://github.com/settings/billing>.

The free allowance is about **60 hours a month** on the 2-core machine, plus 15 GB of
storage. Verified students get more: see below.

### Get more hours free: GitHub Education

Verified students get the GitHub Pro allowance: about **90 hours a month** on the
2-core machine and 20 GB of storage. Apply once you have a GitHub account:

1. Add your **@pfw.edu** email to your account at <https://github.com/settings/emails>,
   then click the link in the verification email GitHub sends.
2. Go to <https://github.com/settings/education/benefits> and click **Start an
   application**.
3. Fill in the form with your school and your @pfw.edu address. If it asks for proof
   that you're enrolled, a photo of your student ID showing a current date, your class
   schedule, or a transcript all work.
4. Click **Submit application**.

GitHub doesn't promise how long approval takes, so apply in the first week of class.

## Donna

Ask her anything about C or the course. She explains, reads your code, and translates
compiler errors. She will **not** write your lab for you, which is the point: the
exams are on paper, and the only way to be ready is to have written the code yourself.

**In the terminal:**

```
donna "what does 'expected declaration specifiers' mean?"
gcc -Wall lab03/main.c 2>&1 | donna      # explain what the compiler just said
donna compile lab03/main.c               # compile it and ask her about the result
donna run lab03/main.c                   # run it on a few inputs and report back
donna play lab15/adventure.c             # she plays your game and says what she found
donna quiz me on arrays                  # a Galax-C check or quiz, right here
donna update                             # pull the latest Donna and course files
```

`donna run` is the one to reach for when a program builds but misbehaves. She picks a
handful of inputs (including the awkward ones, like a letter where a number goes),
runs your program on each, shows you every session, and then tells you what she makes
of it. She will say which case looks wrong and why. She will not hand you the fix.

`donna play` is for Lab 15, where the program is a conversation rather than a single
run. She sits at your game's prompt and plays it one command at a time: Help first,
then Look everywhere, carrying things around, and deliberately trying the moves that
ought to fail, narrating what she is checking as she goes. At the end she tells you
where she got to, what she could pick up, and anything that behaved oddly, quoting your
game's own lines back at you. She is never shown your source, so what she reports is
exactly what a player sees. `--step` lets you approve or replace every command before
it is typed, `--turns 10` keeps it short, and Ctrl+C stops her the moment you have
seen enough.

Donna picks up new tricks during the semester, and your Codespace has whatever the
template had the day you created your repository. `donna update` fetches the current
version of her, and of the course's own files: the canvas library (`canvas.c`,
`canvas.h`, its `Makefile`) and the build scripts in `tools/`. If one of those was
different, your copy is kept next to it as `.old`. It never touches your labs, or the
demo and game in `canvas/`. Commit afterwards, or a rebuilt container will go back to
the old files.

If Ctrl+Shift+B, F5 or the ▷ button stop building the way they should, `donna update
--vscode` puts back the course's `.vscode/tasks.json` and `launch.json`.

**In the sidebar:** click her icon in the left-hand activity bar. You can drag her
panel wherever you like. **If you close her and can't find her again**, click
**Donna** in the status bar along the bottom, or press **Ctrl+Alt+D**.

**In your browser or on Discord:** she's the same assistant at
<https://ece229.donna.zone> and in the class Discord server.

### Connect your account (once)

So she remembers one conversation everywhere:

1. Sign in at <https://ece229.donna.zone>.
2. Type **`link`** in the chat with her there. She replies with a 6-character code.
3. Back here, run:

   ```
   donna link ABC123
   ```

Until you do, she'll still help. She just won't know that the person in the terminal
is the same person who asked her something on the website last week.

### Your Galax-C map, from here

Once you are linked, your Codespace counts on Galax-C, the course's star map at
<https://ece229.donna.zone/galaxy/>, the same as the website does:

```
donna quiz me on pointers         a true or false check, or a quiz, for your next star
donna T F T                       your answers to a true or false check
donna challenge me on recursion   a small task, for a third star
donna submit lab/task.c           send your program for that task
```

Each build (Ctrl+Shift+B, F5, the ▷ button, `donna run`) also tells your map how it
went, so the achievements for running, fixing and debugging count here too. A report
says whether the build compiled, had warnings, crashed or ran under the debugger, plus
four yes or no facts worked out in your Codespace: a function that calls itself, your
own Makefile, two source files, over 100 lines. **Your code and your file names never
leave the Codespace.** Nothing is sent until you link, and `donna reports off` stops it
(`donna reports on` starts it again).

## Notes on this setup

- **GitHub Copilot is turned off for C in this repository.** Not to make life harder:
  Copilot will write a whole intro-C lab from a comment, which feels like progress and
  teaches nothing. Donna is here instead, and she asks questions rather than answering
  them for you.
- Compiled programs (`*.exe`) are ignored by git on purpose: only your source code
  belongs in the repository.
