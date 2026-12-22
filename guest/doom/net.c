/* Doom for two to four players, over UDP.
 *
 * Doom runs the same game on every computer, and needs only each player's moves.
 * Everyone sends theirs to the host, who is player 0. Once the host has all moves
 * for a tic (1/35 s), it sends the set to everyone. Packets repeat whatever the
 * other side has not confirmed yet, so lost ones do no harm.
 *
 *   JOIN  checksum of the game data      WAIT  players so far
 *   START your number, players, options  SORRY reason
 *   MOVES sets I have, first, count, moves
 *   SETS  moves I have, first, count, sets       QUIT
 *
 * Licensed under GPL-2.0-or-later, like the rest of doomgeneric. */
#include <arpa/inet.h>
#include <net/if.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "doomtype.h"
#include "net.h"

enum { PORT = 5029, RING = 128, MOST = 40, MOVE = 7, SET = 1 + NET_PLAYERS * MOVE, SILENCE = 20000, OPTIONS = 200 };
enum { JOIN = 1, WAIT, START, SORRY, MOVES, SETS, QUIT };
#define MAGIC "PicDoom1"
enum { HEAD = 9 }; /* the magic and the kind */

extern boolean net_client_connected;
void D_ReceiveTic(ticcmd_t *cmds, boolean *ingame);

int net_player, net_players = 1;

static struct player {
    struct sockaddr_in at;
    int moves;   /* how many of their moves we have */
    int sets;    /* how many sets they have */
    int told;    /* how many we have sent them */
    int here, started;
    unsigned heard, sent;
} players_[NET_PLAYERS]; /* the host uses all; the others only [0], for the host */

static int sock = -1, hosting;
static unsigned char moves[RING][NET_PLAYERS][MOVE]; /* the host has everyone's, others only their own */
static int made, complete; /* our own moves, and whole sets */
static char options[OPTIONS];

static unsigned now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000u + t.tv_nsec / 1000000;
}

static void put32(unsigned char *to, unsigned v) { for (int i = 0; i < 4; i++) to[i] = v >> i * 8; }
static unsigned get32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

static void pack(unsigned char *to, const ticcmd_t *c)
{
    to[0] = c->forwardmove; to[1] = c->sidemove; to[2] = c->angleturn; to[3] = c->angleturn >> 8;
    to[4] = c->chatchar; to[5] = c->buttons; to[6] = c->consistancy;
}

static void unpack(ticcmd_t *c, const unsigned char *p)
{
    memset(c, 0, sizeof *c);
    c->forwardmove = p[0]; c->sidemove = p[1]; c->angleturn = (short)(p[2] | p[3] << 8);
    c->chatchar = p[4]; c->buttons = p[5]; c->consistancy = p[6];
}

static void post(const struct sockaddr_in *to, int kind, const void *data, int size)
{
    unsigned char packet[1500];
    memcpy(packet, MAGIC, 8);
    packet[8] = kind;
    memcpy(packet + HEAD, data, size);
    sendto(sock, packet, HEAD + size, MSG_DONTWAIT, (const void *)to, sizeof *to);
}

/* The next packet's kind, or 0. Its contents are in data, *size bytes. */
static int receive(struct sockaddr_in *from, unsigned char *data, int *size)
{
    unsigned char packet[1500];
    for (;;) {
        socklen_t n = sizeof *from;
        int got = recvfrom(sock, packet, sizeof packet, MSG_DONTWAIT, (void *)from, &n);
        if (got < 0) return 0;
        if (got < HEAD || memcmp(packet, MAGIC, 8)) continue;
        *size = got - HEAD;
        memcpy(data, packet + HEAD, *size);
        return packet[8];
    }
}

static int same(const struct sockaddr_in *a, const struct sockaddr_in *b)
{
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

/* ---- Before the game ---- */

static void give_up(const char *why)
{
    fprintf(stderr, "doom: %s\n", why);
    exit(1);
}

/* A number for the game data in use: everyone must have the same. */
static unsigned checksum(int argc, char **argv)
{
    unsigned sum = 2166136261u;
    int data = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            data = !strcmp(argv[i], "-iwad") || !strcmp(argv[i], "-file");
            continue;
        }
        FILE *f = data ? fopen(argv[i], "rb") : NULL;
        unsigned char part[4096];
        if (!f) continue;
        /* The start, and the directory of contents at the end */
        for (int end = 0; end < 2; end++) {
            size_t n = fread(part, 1, sizeof part, f);
            for (size_t k = 0; k < n; k++) sum = (sum ^ part[k]) * 16777619;
            fseek(f, -(long)sizeof part, SEEK_END);
            sum = (sum ^ (unsigned)ftell(f)) * 16777619;
        }
        fclose(f);
    }
    return sum;
}

/* The options that shape the game. The rest of the command line stays private, and
 * whatever a host sends goes through here too. */
static int is_option(const char *word, int *has_number)
{
    static const char *const plain[] = { "-deathmatch", "-altdeath", "-nomonsters", "-fast", "-respawn" };
    static const char *const number[] = { "-skill", "-episode", "-warp", "-timer" };
    *has_number = 0;
    for (unsigned i = 0; i < sizeof plain / sizeof *plain; i++) if (!strcmp(word, plain[i])) return 1;
    *has_number = 1;
    for (unsigned i = 0; i < sizeof number / sizeof *number; i++) if (!strcmp(word, number[i])) return 1;
    return 0;
}

static void collect_options(int argc, char **argv)
{
    int number = 0;
    for (int i = 1; i < argc; i++) {
        int digits = strspn(argv[i], "0123456789") == strlen(argv[i]) && strlen(argv[i]) < 4;
        if (!(number && digits) && !is_option(argv[i], &number)) { number = 0; continue; }
        if (strlen(options) + strlen(argv[i]) + 2 > sizeof options) break;
        strcat(strcat(options, argv[i]), " ");
    }
}

static struct sockaddr_in everyone(void)
{
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(PORT) };
    struct ifreq card = { 0 };
    strcpy(card.ifr_name, "eth0");
    if (ioctl(sock, SIOCGIFADDR, &card) || ioctl(sock, SIOCGIFBRDADDR, &card))
        give_up("the network is off. In Settings, above the screen, set Network to \"Between PicOS tabs\".");
    to.sin_addr = ((struct sockaddr_in *)&card.ifr_broadaddr)->sin_addr;
    return to;
}

static void start_player(int p)
{
    unsigned char start[2 + OPTIONS];
    start[0] = p;
    start[1] = net_players;
    memcpy(start + 2, options, sizeof options);
    post(&players_[p].at, START, start, sizeof start);
    players_[p].sent = now();
}

static void wait_for_players(unsigned sum, int wanted)
{
    unsigned char data[1500];
    struct sockaddr_in from;
    struct pollfd ready[2] = { { sock, POLLIN, 0 }, { 0, POLLIN, 0 } };
    int kind, size;

    printf("Waiting for players. In another PicOS tab, choose Join a Doom game, or type: doom -join\n"
           "Press Enter to start with whoever is here, or Ctrl-C to give up.\n");
    fflush(stdout);
    while (net_players < wanted) {
        poll(ready, 2, -1);
        if (ready[1].revents) {
            if (read(0, data, sizeof data) <= 0) give_up("nobody joined.");
            if (net_players > 1) break;
            printf("Nobody is here yet.\n");
            fflush(stdout);
        }
        while ((kind = receive(&from, data, &size))) {
            int p = 1;
            if (kind != JOIN || size != 4) continue;
            while (p < net_players && !same(&players_[p].at, &from)) p++;
            if (get32(data) != sum) {
                static const char why[] = "the host plays with other game data (Doom or Freedoom).";
                post(&from, SORRY, why, sizeof why);
                continue;
            }
            if (p == NET_PLAYERS) continue;
            if (p == net_players) {
                net_players++;
                players_[p].at = from;
                printf("Player %d is here, from %s.\n", p + 1, inet_ntoa(from.sin_addr));
                fflush(stdout);
            }
            data[0] = net_players;
            post(&from, WAIT, data, 1);
        }
    }
    for (int p = 0; p < net_players; p++) {
        players_[p].here = 1;
        players_[p].heard = now();
        if (p) start_player(p);
    }
}

static void join(struct sockaddr_in to, unsigned sum)
{
    unsigned char data[1500], mine[4];
    struct sockaddr_in from;
    struct pollfd ready = { sock, POLLIN, 0 };
    int kind, size, told = 0, found = 0;
    unsigned heard = now();

    printf("Looking for a game. Ctrl-C gives up.\n");
    fflush(stdout);
    put32(mine, sum);
    for (;;) {
        post(&to, JOIN, mine, 4);
        poll(&ready, 1, 250);
        while ((kind = receive(&from, data, &size))) {
            if (found && !same(&to, &from)) continue;
            if (kind == SORRY && size > 0) {
                data[size - 1] = 0;
                give_up((char *)data);
            }
            if (kind == WAIT && size == 1) {
                to = from; /* from here on, only this host */
                found = 1;
                heard = now();
                if (told != data[0]) printf("Found a game at %s, with %d players. Waiting for its host to start.\n",
                                            inet_ntoa(from.sin_addr), told = data[0]);
                fflush(stdout);
            }
            if (kind == START && size == 2 + OPTIONS && data[0] > 0 && data[0] < data[1] && data[1] <= NET_PLAYERS) {
                net_player = data[0];
                net_players = data[1];
                memcpy(options, data + 2, OPTIONS);
                options[OPTIONS - 1] = 0;
                players_[0].at = from;
                players_[0].here = 1;
                players_[0].heard = now();
                return;
            }
        }
        if (found && now() - heard > SILENCE) give_up("the host is gone.");
    }
}

char **net_lobby(int *argc, char **argv)
{
    struct sockaddr_in here = { .sin_family = AF_INET }, to;
    char *address = NULL;
    int joining = 0, wanted = NET_PLAYERS, on = 1;

    for (int i = 1; i < *argc; i++) {
        char *next = i + 1 < *argc && argv[i + 1][0] != '-' ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "-host")) {
            hosting = 1;
            if (next) wanted = atoi(next);
        }
        if (!strcmp(argv[i], "-join")) {
            joining = 1;
            address = next;
        }
    }
    if (!hosting && !joining) return argv;
    if (hosting && (joining || wanted < 2 || wanted > NET_PLAYERS)) give_up("usage: doom -host [2 to 4 players], or doom -join [host]");

    sock = socket(AF_INET, SOCK_DGRAM, 0);
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    to = everyone();
    if (hosting) here.sin_port = htons(PORT);
    if (bind(sock, (void *)&here, sizeof here)) give_up("a game is running here already.");
    unsigned sum = checksum(*argc, argv);
    if (hosting) {
        collect_options(*argc, argv);
        wait_for_players(sum, wanted);
    } else {
        if (address) {
            struct hostent *found = gethostbyname(address);
            if (!found || found->h_addrtype != AF_INET) give_up("no computer has that name.");
            memcpy(&to.sin_addr, found->h_addr_list[0], 4);
        }
        join(to, sum);
        /* Our own game options would make this a different game. Use the host's. */
        char **words = calloc(*argc + OPTIONS, sizeof *words);
        int n = 0, number = 0, spare;
        for (int i = 0; i < *argc; i++) {
            if (i && is_option(argv[i], &spare)) { number = spare; continue; }
            if (number && argv[i][0] != '-') continue;
            number = 0;
            words[n++] = argv[i];
        }
        char *theirs = strdup(options), *list[OPTIONS];
        int count = 1;
        for (char *word = strtok(theirs, " "); word; word = strtok(NULL, " ")) list[count++] = word;
        options[0] = 0;
        collect_options(count, list);
        for (char *word = strtok(options, " "); word; word = strtok(NULL, " ")) words[n++] = word;
        *argc = n;
        argv = words;
    }
    net_client_connected = true;
    return argv;
}

/* ---- During the game ---- */

/* Everyone who still plays has sent a move for this tic: run it, and pass it on. */
static void complete_sets(void)
{
    for (;;) {
        ticcmd_t cmds[8] = { 0 };
        boolean ingame[8] = { 0 };
        for (int p = 0; p < net_players; p++) {
            if (players_[p].here && players_[p].moves <= complete) return;
            ingame[p] = players_[p].moves > complete;
            if (ingame[p]) unpack(&cmds[p], moves[complete % RING][p]);
        }
        complete++;
        D_ReceiveTic(cmds, ingame);
    }
}

static void send_sets(int p)
{
    struct player *to = &players_[p];
    unsigned char data[12 + MOST * SET], *at = data + 12;
    int count = complete - to->sets;
    if (count > MOST) count = MOST;
    put32(data, to->moves);
    put32(data + 4, to->sets);
    put32(data + 8, count);
    for (int tic = to->sets; tic < to->sets + count; tic++) {
        *at = 0;
        for (int i = 0; i < net_players; i++) {
            if (players_[i].moves > tic) *at |= 1 << i;
            memcpy(at + 1 + i * MOVE, moves[tic % RING][i], MOVE);
        }
        at += SET;
    }
    post(&to->at, SETS, data, 12 + count * SET);
    to->told = complete;
    to->sent = now();
}

static void send_moves(void)
{
    struct player *host = &players_[0];
    unsigned char data[12 + MOST * MOVE];
    int count = made - host->moves; /* here: how many of ours the host has */
    if (count > MOST) count = MOST;
    put32(data, complete);
    put32(data + 4, host->moves);
    put32(data + 8, count);
    for (int i = 0; i < count; i++) memcpy(data + 12 + i * MOVE, moves[(host->moves + i) % RING][net_player], MOVE);
    post(&host->at, MOVES, data, 12 + count * MOVE);
    host->told = made;
    host->sent = now();
}

/* A packet's three numbers; 0 if they make no sense. */
static int read_head(const unsigned char *data, int size, int each, int *have, int *first, int *count)
{
    if (size < 12) return 0;
    *have = get32(data);
    *first = get32(data + 4);
    *count = get32(data + 8);
    return *have >= 0 && *first >= 0 && *count >= 0 && *count <= MOST && size == 12 + *count * each;
}

static void from_player(int p, int kind, const unsigned char *data, int size)
{
    struct player *who = &players_[p];
    int have, first, count;
    if (kind == QUIT) who->here = 0;
    if (kind != MOVES || !read_head(data, size, MOVE, &have, &first, &count)) return;
    who->started = 1;
    if (have > who->sets && have <= complete) who->sets = have;
    for (int i = 0; i < count; i++)
        if (first + i == who->moves && who->moves < complete + RING / 2) memcpy(moves[who->moves++ % RING][p], data + 12 + i * MOVE, MOVE);
}

static void from_host(int kind, const unsigned char *data, int size)
{
    struct player *host = &players_[0];
    int have, first, count;
    if (kind == QUIT) host->here = 0;
    if (kind != SETS || !read_head(data, size, SET, &have, &first, &count)) return;
    if (have > host->moves && have <= made) host->moves = have;
    for (int i = 0; i < count; i++) {
        const unsigned char *set = data + 12 + i * SET;
        ticcmd_t cmds[8] = { 0 };
        boolean ingame[8] = { 0 };
        if (first + i != complete) continue;
        for (int p = 0; p < net_players; p++) {
            ingame[p] = *set >> p & 1;
            unpack(&cmds[p], set + 1 + p * MOVE);
        }
        complete++;
        D_ReceiveTic(cmds, ingame);
    }
}

void net_send(const ticcmd_t *cmd, int tic)
{
    pack(moves[tic % RING][net_player], cmd);
    made = tic + 1;
    if (hosting) players_[0].moves = made;
}

void net_run(void)
{
    unsigned char data[1500];
    struct sockaddr_in from;
    int kind, size;

    if (!net_client_connected) return;
    while ((kind = receive(&from, data, &size))) {
        int p = hosting;
        while (p < net_players && !(players_[p].here && same(&players_[p].at, &from))) p++;
        if (hosting && p == net_players) {
            static const char why[] = "that game has started already.";
            if (kind == JOIN) post(&from, SORRY, why, sizeof why);
        } else if (p < net_players) {
            players_[p].heard = now();
            if (hosting) from_player(p, kind, data, size); else from_host(kind, data, size);
        }
    }
    if (hosting) {
        for (int p = 1; p < net_players; p++) {
            struct player *who = &players_[p];
            if (who->here && now() - who->heard > SILENCE) who->here = 0;
        }
        complete_sets();
        for (int p = 1; p < net_players; p++) {
            struct player *who = &players_[p];
            if (!who->here) continue;
            if (!who->started) {
                if (now() - who->sent > 250) start_player(p);
            } else if (complete > who->told || now() - who->sent > 50) send_sets(p);
        }
    } else {
        struct player *host = &players_[0];
        if (host->here && now() - host->heard > SILENCE) host->here = 0;
        if (!host->here) { /* play on alone */
            net_client_connected = false;
            D_ReceiveTic(NULL, NULL);
        } else if (made > host->told || now() - host->sent > 50) send_moves();
    }
}

void net_quit(void)
{
    if (!net_client_connected) return;
    for (int again = 0; again < 3; again++) /* any one of them will do */
        for (int p = hosting; p < (hosting ? net_players : 1); p++) post(&players_[p].at, QUIT, "", 0);
    net_client_connected = false;
}
