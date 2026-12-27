// Attendre le doigt ou un bouton.
#pragma once

// Attend qu'il se passe quelque chose sur le tactile ou les boutons (ceux qui sont ouverts),
// au plus timeout_ms (-1 : sans limite). 1 s'il y a quelque chose à lire, 0 sinon.
int input_wait(int timeout_ms);
