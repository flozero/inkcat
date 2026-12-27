// Écrit par tools/ink/export.py : les séquences de Best (lib/waveform.h). Le code d'un point y est sa poussée (track.py).
// [ligne][côté][gris voulu] : le code est 2 * la ligne + le côté.
#include "waveform.h"

const char *const once_sequences[16][2][16] = {
    { // 0
        {"............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............"},
        {"BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB", "BBBBBBBBBBBB"},
    },
    { // 1
        {"BBBBB.BBBBBB", "............", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB", "BBBBB.BBBBBB"},
        {"BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB", "BB.BBBBB.BBB"},
    },
    { // 2
        {"B.BBB.BBB.BB", "B.BBB.BBB.BB", "............", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB", "B.BBB.BBB.BB"},
        {"B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B", "B.BB.BB.BB.B"},
    },
    { // 3
        {"B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "............", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B", "B.B.B.BB.B.B"},
        {".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B", ".B.B.B.B.B.B"},
    },
    { // 4
        {".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", "............", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B.", ".B.B..B.B.B."},
        {".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B.", ".B..B..B..B."},
    },
    { // 5
        {"..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "............", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B.", "..B...B...B."},
        {"...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B..", "...B.....B.."},
    },
    { // 6
        {"......B.....", "......B.....", "......B.....", "......B.....", "......B.....", "......B.....", "............", "......B.....", "......B.....", "......B.....", "......B.....", "......B.....", "......B.....", "......B.....", "......B.....", "......B....."},
        {"............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............"},
    },
    { // 7
        {"......W.....", "......W.....", "......W.....", "......W.....", "......W.....", "......W.....", "......W.....", "............", "......W.....", "......W.....", "......W.....", "......W.....", "......W.....", "......W.....", "......W.....", "......W....."},
        {"...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W..", "...W.....W.."},
    },
    { // 8
        {"..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "............", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W.", "..W...W...W."},
        {".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W.", ".W..W..W..W."},
    },
    { // 9
        {".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", "............", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W.", ".W.W..W.W.W."},
        {".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W", ".W.W.W.W.W.W"},
    },
    { // 10
        {"W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "............", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W", "W.W.W.WW.W.W"},
        {"W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W", "W.WW.WW.WW.W"},
    },
    { // 11
        {"W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "............", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW", "W.WWW.WWW.WW"},
        {"WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW", "WW.WWWWW.WWW"},
    },
    { // 12
        {"WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "............", "WWWWW.WWWWWW", "WWWWW.WWWWWW", "WWWWW.WWWWWW"},
        {"WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW", "WWWWWWWWWWWW"},
    },
    { // 13
        {"............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............"},
        {"............", "BBBBB.BBBBBB", "B.BBB.BBB.BB", "B.B.B.BB.B.B", ".B.B..B.B.B.", "..B...B...B.", "......B.....", "......W.....", "..W...W...W.", ".W.W..W.W.W.", "W.W.W.WW.W.W", "W.WWW.WWW.WW", "WWWWW.WWWWWW", "............", "............", "............"},
    },
    { // 14
        {"BBBBBB", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "WWWWWW"},
        {"BBBBBBBBBBBB", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "WWWWWWWWWWWW"},
    },
    { // 15
        {"............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............"},
        {"............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............", "............"},
    },
};
