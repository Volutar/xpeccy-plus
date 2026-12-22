#pragma once

// The ports programs on this computer control the emulator by. The emulated machine's own
// network does not connect to them, in this copy of the program or in another

enum {OWN_PORT_CONTROL = 0, OWN_PORT_DEZOG, OWN_PORT_COUNT};

// before listening on it: a new port replaces the last, 0 is not listening
void own_port_set(int who, int port);
// some copy of the program listens on it. Any thread
bool own_port(int port);
