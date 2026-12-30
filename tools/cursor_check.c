/* cursor_check <dev tool>: a host window with a crosshair cursor holds the plugin window; prints the cursor over each (Linux).
   cc tools/cursor_check.c -o cursor_check -lX11 -lXfixes && xvfb-run -a ./cursor_check <dev tool> */
#include <X11/Xlib.h>
#include <X11/cursorfont.h>
#include <X11/extensions/Xfixes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static Display* d;

static unsigned long shape (void)
{
    XFixesCursorImage* c = XFixesGetCursorImage (d);
    unsigned long sum = 0;
    for (int i = 0; i < c->width * c->height; ++i) sum = sum * 31 + c->pixels[i];
    XFree (c);
    return sum;
}

static unsigned long at (int x, int y)
{
    for (int i = 0; i < 6; ++i) { XWarpPointer (d, None, DefaultRootWindow (d), 0, 0, 0, 0, x + i, y); XSync (d, False); usleep (100000); }
    usleep (400000);
    return shape();
}

int main (int argc, char** argv)
{
    int a, b;
    if (argc < 2 || (d = XOpenDisplay (NULL)) == NULL || ! XFixesQueryExtension (d, &a, &b)) return 2;
    char* names[] = { "WM_PROTOCOLS", "WM_TAKE_FOCUS", "WM_DELETE_WINDOW", "_NET_WM_PING", "WM_CHANGE_STATE", "WM_STATE", "WM_USER_TIME", "_NET_WM_STATE", "_NET_WM_STATE_HIDDEN",
                      "_NET_WM_WINDOW_TYPE", "_NET_WM_PID", "_NET_WM_NAME", "_NET_WM_ICON", "_NET_FRAME_EXTENTS", "_MOTIF_WM_HINTS", "_NET_ACTIVE_WINDOW", "_XEMBED", "_XEMBED_INFO" };
    Atom made[sizeof names / sizeof *names];
    XInternAtoms (d, names, sizeof names / sizeof *names, False, made);
    const Window root = DefaultRootWindow (d);
    XSetWindowAttributes w = { .override_redirect = True, .cursor = XCreateFontCursor (d, XC_left_ptr) };
    const Window host = XCreateWindow (d, root, 0, 0, 1200, 700, 0, CopyFromParent, InputOutput, CopyFromParent, CWOverrideRedirect | CWCursor, &w);
    XMapRaised (d, host);
    XSync (d, False);
    const unsigned long arrow = at (20, 20);
    XDefineCursor (d, host, XCreateFontCursor (d, XC_crosshair));
    char id[32];
    snprintf (id, sizeof id, "%lu", host);
    const pid_t pid = fork();
    if (pid == 0) { execl (argv[1], argv[1], "cursor", id, (char*) NULL); _exit (127); }
    sleep (4);
    const unsigned long outside = at (20, 20), inside = at (500, 300), again = at (20, 20), last = at (700, 400);
    const int alive = waitpid (pid, NULL, WNOHANG) == 0;
    kill (pid, SIGTERM);
    printf ("plugin window %s, host cursor %s, over the plugin: %s\n", alive ? "open" : "CLOSED", outside != arrow && again == outside ? "crosshair" : "?",
            inside == arrow && last == arrow ? "arrow" : inside == outside ? "the host's crosshair" : "something else");
    return ! (alive && outside != arrow && inside == arrow && last == arrow);
}
