// The program's version, written once: the code reads it here, and island.rc puts it where Windows shows a file's
// properties. It goes up before a release is made, or the released program goes on offering itself.
#pragma once
#define ISLAND_MAJOR 0
#define ISLAND_MINOR 1
#define ISLAND_PATCH 0
#define ISLAND_AS_TEXT_(parts) #parts
#define ISLAND_AS_TEXT(parts) ISLAND_AS_TEXT_(parts)
#define ISLAND_VERSION ISLAND_AS_TEXT(ISLAND_MAJOR.ISLAND_MINOR.ISLAND_PATCH)   // "0.1.0"
