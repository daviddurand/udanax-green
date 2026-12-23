/*
 * stubs.c -- the globals and front-end hooks that the engine objects expect
 * the main program to define (cf. src/be.c), for linking the unit-test
 * drivers against ENGINE_OBJS + FEBE_OBJS without a real main program.
 */
#include "xanadu.h"
#include "players.h"

#define MAX_PLAYERS 5
int user = 0;
PLAYER player[MAX_PLAYERS];
bool isxumain = FALSE;
bool logstuff = FALSE;

void frontenddied(void) {
    gerror("frontenddied() called in a unit test");
}

void setmaximumsetupsize(typetask *taskptr) {
}

void sourceunixcommand(typetask *taskptr) {
}

bool decrementusers(void) {
    return (FALSE);
}

bool isthisusersdocument(tumbler *tp) {
    return (TRUE);
}
