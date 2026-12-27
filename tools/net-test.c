// Teste lib/net : tools/net-test URL... (affiche le code, la taille, la durée et le début du contenu).
// Compilé par `make net-test` (build/net-test) ou `make kobo` (build/kobo/net-test).
#include <stdio.h>

#include "net.h"
#include "timing.h"

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        long start = now_ms();
        struct net_response r;
        if (net_get(argv[i], 1 << 20, &r) < 0) {
            printf("%s : erreur, %s (%ld ms)\n", argv[i], net_error(), now_ms() - start);
        } else {
            printf("%s : %d, %zu octets, %ld ms\n  %.200s\n", argv[i], r.status, r.size, now_ms() - start, r.body);
        }
        net_free(&r);
    }
    return 0;
}
