/* SPDX-License-Identifier: MIT
 * The least of a window manager that run_in_window.sh needs: a click gives the focus, a dialog stays above its owner,
 * and a program may ask to be activated. Without one, an X server leaves the keyboard where it was. */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

static Display* display;
static Window root;
static Atom active;

static int ignore(Display* d, XErrorEvent* e) { (void)d; (void)e; return 0; } /* windows go while we speak of them */

static void raiseWithDialogs(Window window, int depth)
{
    Window parent, above, *all = NULL;
    unsigned int count = 0;
    XRaiseWindow(display, window);
    if (depth > 4 || !XQueryTree(display, root, &above, &parent, &all, &count))
        return;
    for (unsigned int i = 0; i < count; ++i)
    {
        Window owner;
        XWindowAttributes a;
        if (all[i] != window && XGetTransientForHint(display, all[i], &owner) && owner == window && XGetWindowAttributes(display, all[i], &a) && a.map_state == IsViewable && !a.override_redirect)
            raiseWithDialogs(all[i], depth + 1);
    }
    XFree(all);
}

static void activate(Window window)
{
    XWindowAttributes a;
    if (!XGetWindowAttributes(display, window, &a) || a.map_state != IsViewable || a.override_redirect)
        return;
    raiseWithDialogs(window, 0);
    XSetInputFocus(display, window, RevertToPointerRoot, CurrentTime);
    XChangeProperty(display, root, active, XA_WINDOW, 32, PropModeReplace, (unsigned char*)&window, 1);
}

int main(void)
{
    display = XOpenDisplay(NULL);
    if (!display)
        return 1;
    root = DefaultRootWindow(display);
    XSetErrorHandler(ignore);
    active = XInternAtom(display, "_NET_ACTIVE_WINDOW", False);
    Atom supported = XInternAtom(display, "_NET_SUPPORTED", False);
    XChangeProperty(display, root, supported, XA_ATOM, 32, PropModeReplace, (unsigned char*)&active, 1);
    XSelectInput(display, root, SubstructureRedirectMask | SubstructureNotifyMask);
    for (;;)
    {
        XEvent event;
        XNextEvent(display, &event);
        if (event.type == MapRequest)
        {
            const Window window = event.xmaprequest.window;
            XGrabButton(display, AnyButton, AnyModifier, window, False, ButtonPressMask, GrabModeSync, GrabModeAsync, None, None);
            XMapWindow(display, window);
            XSync(display, False);
            activate(window);
        }
        else if (event.type == ConfigureRequest)
        {
            XConfigureRequestEvent* r = &event.xconfigurerequest;
            XWindowChanges c = {r->x, r->y, r->width, r->height, r->border_width, r->above, r->detail};
            XConfigureWindow(display, r->window, (unsigned int)r->value_mask, &c);
        }
        else if (event.type == ButtonPress)
        {
            Window now;
            int revert;
            XGetInputFocus(display, &now, &revert);
            if (now != event.xbutton.window)
                activate(event.xbutton.window);
            XAllowEvents(display, ReplayPointer, CurrentTime);
            XFlush(display);
        }
        else if (event.type == ClientMessage && event.xclient.message_type == active)
            activate(event.xclient.window);
        else if (event.type == UnmapNotify || event.type == DestroyNotify)
        {
            /* The keyboard goes to the topmost window that is left. */
            Window now, parent, above, *all = NULL;
            int revert;
            unsigned int count = 0;
            XSync(display, False);
            XGetInputFocus(display, &now, &revert);
            XWindowAttributes a;
            if (now != None && now != PointerRoot && now != root && XGetWindowAttributes(display, now, &a) && a.map_state == IsViewable)
                continue;
            if (XQueryTree(display, root, &above, &parent, &all, &count))
            {
                for (unsigned int i = count; i-- > 0;)
                    if (XGetWindowAttributes(display, all[i], &a) && a.map_state == IsViewable && !a.override_redirect && a.class == InputOutput)
                    {
                        activate(all[i]);
                        break;
                    }
                XFree(all);
            }
        }
    }
}
