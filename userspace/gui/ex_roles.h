/*
 * ex_roles.h - window role identifiers.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_ROLES_H
#define EX_ROLES_H

/* ---- window roles ------------------------------------------------------ *
 * Roles a GUI_EV_OPEN says the user asked for: the desktop starts the app on
 * the first request and afterwards sends the role, so the app creates that
 * window or raises the one it already has. */
#define EX_ROLE_FILES 0u
#define EX_ROLE_TRASH 1u

#endif /* EX_ROLES_H */
