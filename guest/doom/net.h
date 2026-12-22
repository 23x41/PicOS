/* Doom between PicOS tabs, or any computers that reach each other. See net.c. */
#ifndef PICOS_NET_H
#define PICOS_NET_H

#include "d_ticcmd.h"

enum { NET_PLAYERS = 4 };
extern int net_player, net_players; /* which one we are, and how many started */

/* Handles -host and -join, before the screen opens. Returns the command line to
 * use, which for those who join has the host's game options added. */
char **net_lobby(int *argc, char **argv);

void net_send(const ticcmd_t *cmd, int tic); /* our move for that tic */
void net_run(void);                          /* call often: sends, and receives into D_ReceiveTic */
void net_quit(void);

#endif
