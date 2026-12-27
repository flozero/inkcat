// Une version publiée par tools/release : une ligne, la signature (ECDSA P-256 de tout le reste, en base64), puis un JSON :
//   { "version": "2026-12-27.1530-74569f4", "notes": "…",
//     "files": [ { "path": "bin/home", "size": 1560432, "sha256": "…", "packed": 785342 }, … ] }
// Chaque fichier, compressé (zlib), est à /update/files/<sha256> sur le serveur.
#pragma once
#include "cJSON.h"

// Le JSON d'une version (à libérer avec cJSON_Delete), si elle est bien signée et ses chemins permis ; sinon NULL.
cJSON *release_open(const char *text);
