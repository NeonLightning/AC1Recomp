#pragma once

/* In launcher / PSX rebind order. The controller and keyboard use the same
 * pad destinations. Only the keyboard has a default SDL scancode here. */
#define AC_KEYBOARD_DEFAULTS(X) \
    X(up,       W)      X(down,     S) \
    X(left,     LEFT)   X(right,    RIGHT) \
    X(triangle, Q)      X(circle,   E) \
    X(cross,    SPACE)  X(square,   LSHIFT) \
    X(l1,       A)      X(l2,       UP) \
    X(r1,       D)      X(r2,       DOWN) \
    X(l3,       V)      X(r3,       T) \
    X(start,    RETURN) X(select,   RSHIFT) \
    X(ls_up,    UNKNOWN) X(ls_down,  UNKNOWN) \
    X(ls_left,  UNKNOWN) X(ls_right, UNKNOWN) \
    X(rs_up,    UNKNOWN) X(rs_down,  UNKNOWN) \
    X(rs_left,  UNKNOWN) X(rs_right, UNKNOWN)
