# Comment ça marche

Une interface pour la Kobo Libra Colour, en C, directement sur `/dev/fb0` et `/dev/input/event1`.
Un accueil (`apps/home`) lance les autres apps ; une app revient à l'accueil en quittant.

## Lancer

```sh
./run.sh apps/home        # l'accueil dans l'émulateur (dépôt kobo-emulator, cloné dans ../kobo-emulator)
./run.sh apps/mangas      # une app seule
./run.sh apps/snake.c     # un serpent qui avance
tools/kobo run            # sur la liseuse : compile tout, copie, relance l'accueil (arrête Nickel s'il tourne)
tools/kobo run apps/mangas           # une app seule sur la liseuse
tools/kobo stop           # arrête l'app lancée par run : l'accueil revient
```

Dans l'émulateur, chaque sauvegarde recompile et relance l'app, la fenêtre reste ouverte.

Piloter la liseuse (par ssh) ou l'émulateur (`--emu`) : toucher, glisser, appuyer, capturer l'écran.

```sh
tools/kobo --emu screenshot            # build/ecran.png
tools/kobo --emu swipe 600 1300 600 500
tools/kobo --emu press power           # le bouton de marche (Fin au clavier) : la veille
tools/kobo copy DOSSIER                # copie un dossier
tools/kobo log                         # ce que l'app a écrit
```

## Boot

La liseuse démarre sur Inkcat, sans Nickel. Le `rcS` de Kobo (`/etc/init.d/rcS`) est changé à trois endroits
(`tools/boot/patch-rcs.sh` ; l'original : `/etc/init.d/rcS.orig` sur la liseuse) :
`boot.sh` au lieu de Nickel, pas d'animation Kobo, pas de mise à jour Kobo (`Kobo.tgz`, `KoboRoot.tgz`).
`boot.sh` choisit la version à démarrer (voir « Mises à jour ») et lance `start.sh` : le wifi d'abord (pour ssh), l'heure par NTP, puis l'accueil en boucle ;
s'il plante 3 fois de suite : un écran d'erreur et un nouvel essai toutes les 30 s. Journal : `boot.log`.
Mesuré : l'accueil est là ~9 s après le début du système, le réseau ~8 s, ssh ~21 s après `reboot`.

```sh
tools/kobo install-boot   # démarrer sur Inkcat (sans risque à relancer)
tools/kobo nickel         # redémarrer sur Nickel (drapeau use-nickel)
tools/kobo os             # revenir sur Inkcat
tools/kobo uninstall-boot # remettre le rcS d'origine (d'abord tools/kobo nickel : sinon l'écran de remise à zéro peut venir)
tools/kobo log boot       # le journal du démarrage
```

| Drapeau dans `.adds/kobo-os/` | Effet |
|---|---|
| `use-nickel` | Nickel démarre, comme avant |
| `allow-kobo-update` | les mises à jour Kobo s'installent au démarrage |
| `boot-trial` | pour essayer un nouveau `start.sh` : sans réseau après 3 min, Nickel au démarrage suivant (une fois) |

Pas de retour à Nickel sans réseau : seulement par ssh. Sans wifi ni ssh, la seule issue est la remise à zéro de
Kobo (elle efface tout). Une mise à jour du firmware Kobo réécrit `rcS` : Nickel revient, relancer
`tools/kobo install-boot` (il garde le nouveau rcS comme original et prévient s'il n'est pas celui déjà essayé).

## Mises à jour

La liseuse se met à jour toute seule par le serveur, sans ssh. `bin/update`, lancé par l'accueil une fois par heure quand
le wifi est là, télécharge ce qui a changé ; une ligne « Update available » apparaît en bas de l'accueil : ce qui change,
Install ou Later. Settings → Version : chercher maintenant, installer, revenir à la version d'avant.

```sh
tools/release publish "Books open faster; New game: Sea Duel"   # publier main en beta, d'ici (les points séparés par ;)
tools/release promote       # la beta devient la version stable : les mêmes fichiers
tools/boot/test-update.sh   # l'installation et le retour, une coupure à chaque étape (aussi lancé avant de publier)
```

| Morceau | Rôle |
|---|---|
| `tools/release` | compile, compresse, signe (ECDSA P-256) et publie ; à la main seulement, jamais à un push |
| `server/releases/` | les fichiers publiés, un Worker à part : déployer le serveur ne les efface pas |
| `apps/update/`, `lib/update.h` | vérifie la signature, télécharge dans `update/next/`, refuse une version plus ancienne |
| `tools/boot/boot.sh`, `recovery/` | le secours : met la version en place au démarrage, menu, retour en arrière ; jamais changé par une mise à jour |
| `tools/contents` | les dossiers et scripts d'une version : y ajouter un nouveau dossier (push et release le lisent) |

Installer redémarre la liseuse : `boot.sh` échange les dossiers avant que rien ne tourne. La nouvelle version est à l'essai
tant que l'accueil n'a pas tenu une minute ; s'il plante 3 fois, ou ne tient jamais en 3 démarrages, le menu le dit et la
version d'avant revient ; la mauvaise n'est plus proposée. La version d'avant reste toujours entière dans
`update/previous/`. Avec deux versions, un menu au démarrage propose l'une ou l'autre (5 s, sinon celle en place).
`data/` n'est jamais touché : une version doit donc savoir lire les données écrites par la suivante (ajouter des champs,
ne pas changer le sens des anciens). Le journal : `update/log`.

`tools/kobo push` met une version « dev », que rien ne remplace toute seule (Settings → Version → Check now, puis
Install, pour revenir aux versions publiées), et efface la version d'avant. Sans recherche automatique :
Settings → Automatic (`"update_check": false` dans `data/system/settings.json`).

Deux canaux : `release` (stable) et `beta`. Une liseuse suit la stable ; Settings → Version → Beta versions la fait suivre la
beta (`"update_beta": true`). Revenue en stable, elle garde sa version jusqu'à une stable plus récente. Les deux listes et
leurs fichiers sont dans `server/releases/public/`, sur le PC qui publie (hors du dépôt) : publier depuis un autre PC demande
de le copier d'abord, `tools/release` refuse sinon. Le site propose les deux dernières stables, puis la beta. La landing et la
doc ne parlent d'une nouveauté qu'une fois stable.

À faire une fois :

1. `tools/release key`, commiter `apps/update/key.h`, garder une copie de la clé privée (perdue : plus de mise à jour sans ssh),
   puis `gh secret set UPDATE_PRIVATE_KEY < ~/.config/kobo-os/update-key.pem`.
2. Pousser sur main (le serveur se déploie et crée `kobo-releases`), puis publier une première version (`publish … --first`).
3. Sur chaque liseuse, par ssh : `tools/kobo install-boot` (`KOBO_HOST` choisit laquelle), redémarrer, puis Settings →
   Version → Check now et Install : elle passe d'une version dev à une version publiée.

Propre à chaque liseuse : le réseau wifi, l'adresse du serveur avec son mot de passe (Settings → Server), la ville de la
météo, la clé ssh.

## Compiler

```sh
make                      # toutes les apps : build/bin/<nom>
make kobo                 # pour la liseuse : build/kobo/bin/<nom>
make APP=apps/snake.c     # une seule : build/app (comme avant)
```

Une app = un fichier `apps/<nom>.c` ou un dossier `apps/<nom>/`. mbedTLS est compilé une fois (`build/libmbedtls.a`).

## Les dossiers

Sur la liseuse, tout est dans `/mnt/onboard/.adds/kobo-os/` : `bin/<app>`, `fonts/`, `certs/`, `data/<app>/`.
Sur le PC, `build/` a la même forme (`fonts` et `certs` sont des liens). `lib/paths.h` trouve ces dossiers à partir de l'exécutable.

La barre d'état, en haut de chaque écran de chaque app (l'heure à gauche, l'accueil compris) : l'heure (la
toucher : la date, « Calendar » et « Timer » ; à côté, les minutes qui restent d'une minuterie en marche), le centre de contrôle (luminosité, chaleur, l'affichage : voir plus bas, Swap page buttons), le wifi (le réseau actuel, puis une page avec tous les réseaux, par
`wpa_cli`), rafraîchir l'écran (un flash) et la batterie. La barre de titre de l'app est dessous. Dans les lecteurs
(mangas, livres) et sur la page d'un carnet, elle n'apparaît qu'avec le menu. L'accueil : la météo en haut, puis une rangée d'icônes, comme sur un téléphone : Reading (un écran avec
`bin/mangas`, `bin/livres`, `bin/audiobooks` et `bin/words`), Drawing (`bin/notes`), `bin/files`, Games (`bin/games`), Timer (`bin/timer`), Settings : une app absente a « soon » sous son nom.
Settings → Apps (`apps/home/switches.c`) éteint celles qu'on ne veut pas, la météo comprise (`"hide_games": true` dans
`data/system/settings.json`) : plus de tuile, de « Continue reading » ni de recherche en fond ; leurs données restent.

Dessous (`apps/home/resume.c`) :
- le prochain événement du calendrier, d'ici une semaine ;
- « Continue reading » : la dernière lecture, manga ou livre (`data/<app>/recent.json`, `lib/recent.h`). La toucher rouvre
  le lecteur au même endroit (`mangas --continue`, `livres --continue`) ; « Home » dans son menu revient à l'accueil.
- trois séries au plus qui ont de nouveaux chapitres, les dernières lues d'abord ; les toucher ouvre leur page
  (`mangas --series SOURCE ID`). Nouveau : arrivé depuis qu'on a ouvert la série (`seen` dans `library.json`), lu ou non.
  L'accueil les cherche en fond une fois par jour (et au démarrage) si le wifi est là : `mangas --check` demande les totaux au
  serveur MesMangas, écrit `data/mangas/news.json` (jamais `library.json` : l'app peut être ouverte), et télécharge
  ces nouveaux chapitres sur la liseuse (pas ceux déjà lus ; 20 au plus par série et par recherche ; 500 Mo restent
  toujours libres). `data/mangas/auto.json` : combien de chapitres sont déjà passés ici, un chapitre effacé ne revient pas.
  Settings → Automatic (`"auto_download": false`) : pas de téléchargement tout seul.

Reading (`apps/home/stats_panel.c`) montre aussi le temps de lecture : aujourd'hui, les 7 derniers jours (une barre par
jour), les jours de suite, les chapitres de manga finis. Compté d'une page tournée à la suivante (`lib/stats.h`) ; plus de
5 minutes sur la même page : la liseuse était posée, ce temps ne compte pas. Un livre audio compte quand il joue.

| Dossier | Contenu |
|---|---|
| `apps/` | les programmes : `home` (l'accueil), `bootscreen` (l'écran du démarrage), `bootmenu` (quelle version démarrer), `usbscreen` (l'écran du mode données, avec « Disconnect »), `update` (les mises à jour), `backup` (la sauvegarde, en fond : voir plus bas), `mangas` (bibliothèque et lecteur de mangas), `livres` (les livres : EPUB, PDF…), `audiobooks` (les livres audio, en Bluetooth), `words` (le carnet de mots), `notes` (Drawing : des dessins au doigt ou au stylet), `meteo` (la météo), `files` (les fichiers et les drives WebDAV), `calendar` (le calendrier, ouvert depuis l'heure), `timer` (la minuterie et le chronomètre), `games` (les jeux à deux), `snake` |
| `lib/` | ce qui sert à tous (voir plus bas) |
| `fonts/` | Noto Sans, normale et grasse |
| `images/` | `sleep-cat.png` : le chat de la veille, un pixel par point |
| `dict/` | `en-fr.txt` : le dictionnaire anglais-français des livres (5,7 Mo), et ses licences |
| `certs/` | les certificats racine pour HTTPS (`ca-certificates.crt`, copié depuis le PC) |
| `tools/` | `kobo` : piloter la liseuse ou l'émulateur ; `boot/` : le démarrage (`boot.sh`, `start.sh`, le rcS) ; `release` : publier une version ; `kobo-ctl.c` : son aide sur la liseuse ; `net-test.c` : essayer une adresse ; `dictionary.py` : fabrique `dict/en-fr.txt` |
| `third_party/` | stb_image, stb_truetype, mbedTLS 3.6.8 (Apache 2.0), cJSON 1.7.19 (MIT), miniz 3.0.2 (MIT, pour les .cbz), libwebp 1.5.0 (BSD, son décodeur seulement : `src/dec`, `src/dsp`, `src/utils`, pour les images WebP), MuPDF 1.28.7 (AGPL 3, pour les livres ; sa licence : `third_party/mupdf/COPYING`), chacun avec sa licence |

## La bibliothèque (`lib/`)

| Fichier | Rôle |
|---|---|
| `ui.h` (`ui.c`, `ui_keyboard.c`, `ui_input.c`) | l'apparence commune : barre de titre (avec l'icône des filtres), menu des filtres, pages (Previous, « 2 / 5 », Next), boutons, lignes de liste, « Continue reading », curseur, interrupteur, clavier QWERTY, pavé numérique, message, question oui/non, dessin (traits, cercles, arcs, polygones), gestes (toucher, appui long, glissé), affichage DU ou propre (flash) |
| `ui_press.h` | le retour sous le doigt : ce qui se touche devient noir dès l'appui (une couverture : un cadre épais). Les éléments de `ui.h` s'inscrivent seuls en se dessinant ; un élément dessiné à la main : `ui_pressable(zone, arrondi)` après l'avoir dessiné |
| `display.h`, `waveform.h` | l'affichage de tous les écrans (voir plus bas) : la préparation des images et la couleur (`display_prepare.c`), nos transitions chargées dans le driver, la charge de chaque point |
| `status_bar.h`, `panels.h`, `wifi.h`, `status.h` | la barre d'état (dessinée par `ui_title_bar`, ses touchers pris dans `ui_wait`), le centre de contrôle et la fenêtre du wifi, les réseaux (`wpa_cli`), l'heure, la batterie, l'éclairage |
| `net.h` | GET en HTTP ou HTTPS, en mémoire ou dans un fichier (avec la progression : `net_set_progress`), redirections, délai, un en-tête en plus ; `net_request` : une autre méthode (PROPFIND…), des en-têtes, un corps ; JSON avec `cJSON.h` |
| `paths.h`, `settings.h`, `json_file.h` | les dossiers `bin/`, `fonts/`, `certs/`, `data/<app>/` ; les réglages communs (`data/system/settings.json`) ; lire et écrire un fichier JSON |
| `recent.h` | la dernière lecture de chaque app, pour l'accueil |
| `stats.h`, `words.h` | le temps de lecture, jour par jour ; le carnet de mots |
| `draw.h` | dessiner une image ou une couverture dans un rectangle |
| `forecast.h`, `weather.h`, `weather_icons.h` | la météo d'Open-Meteo (la ville, les prévisions gardées), l'unité, la mise à jour en fond, ses icônes |
| `backup.h`, `backup_files.h` | la sauvegarde sur le serveur : envoyer, la liste, remettre ; ce qui est gardé, l'archive |
| `pen_ink.h` | l'encre tout de suite au stylet (A2, morceau par morceau) : Drawing, les livres, Doodle Duo |
| `countdown.h`, `stopwatch.h` | la minuterie (son état, « Time's up » dans `ui_wait`, pour toutes les apps) et le chronomètre |
| `sleep.h`, `power.h` | la veille (dans `ui_wait`, pour toutes les apps) ; la liseuse endormie : éclairage, wifi, suspend, alarme du RTC |
| `reader_menu.h` | le menu des lecteurs (mangas, livres) |
| `screen`, `text`, `touch`, `buttons`, `input`, `image`, `timing`, `cpu` | l'écran, le texte, le doigt, les boutons, l'attente, les images (JPEG, PNG, WebP, PGM), le temps, la vitesse du processeur |

Sur la liseuse (wifi, mesuré) : première requête HTTPS ~230 ms (avec la lecture des certificats), les suivantes ~160 ms, HTTP ~75 ms.

## La veille (lib/sleep, lib/power)

Le bouton de marche, ou 5 minutes sans toucher l'écran ni un bouton : l'écran de veille (l'heure en grand, la date,
la météo, le chat, puis le prochain événement s'il est aujourd'hui ou demain, la minuterie et le chronomètre en marche), l'heure mise à jour chaque minute. N'importe quel bouton réveille : le même écran revient, avec un flash (sans, la trace du chat et de l'heure reste).
Pendant la veille : éclairage éteint, wifi coupé (`tools/boot/wifi.sh down`, revenu en fond au réveil), la liseuse
endormie (`mem`, comme KOReader : `state-extended`, 3 s, sync ; à 2 s, le driver de l'écran refusait), réveillée chaque minute par l'alarme du RTC pour
l'heure, et quand une minuterie ou un rappel sonne (`lib/alarm.h`). Branchée : pas de suspend (le noyau MediaTek peut s'y bloquer), juste l'écran et l'éclairage éteint. Si le
noyau refuse : on réessaie à la minute suivante ; cinq fois de suite, on reste éveillé, l'écran d'avant revient. Pas de veille automatique pendant une session ssh.
Chaque étape va dans le journal de l'app (`sleep: …`, avec l'heure).

À la place du chat, une image du dossier `Sleep` de la mémoire (`lib/sleep_image.h`, `"sleep_image"`), sur tout l'écran avec un cadre blanc
pour l'heure : Settings → Sleep la choisit, la page « From phone » en envoie une (coupée à 1264 × 1680 dans le navigateur).

| Réglage | Effet |
|---|---|
| Settings → Sleep (`"sleep_after": 300` dans `data/system/settings.json`) | le délai, en secondes (0 : jamais) |
| `SLEEP_AFTER=20` | le même, pour essayer |
| `SLEEP_TICK_MS=5000` | dans l'émulateur : une « minute » de 5 s |
| `POWER_FAKE=1`, ou le drapeau `no-suspend` dans `.adds/kobo-os/` | sur la liseuse : la veille sans suspend ni wifi coupé |

## Le SSH

Celui de Kobo (`/etc/init.d/ssh`), ouvert si `.kobo/ssh-enabled` est là. `ssh.sh` (`tools/boot`) l'ouvre, le ferme et met
le mot de passe, toujours avant d'ouvrir. Settings → SSH s'en sert. L'installateur écrit le mot de passe dans
`.kobo/ssh-password` ; `start.sh` le met puis efface le fichier au démarrage.

## Débranchée pendant une copie

Un ordinateur garde jusqu'à 45 s ce qu'il a à écrire : la Kobo partie avant, des fichiers restent vides ou coupés. Donc :
- la dernière ligne de `boot.sh` dit qu'il est entier : sans elle, rcS lance l'interface de Kobo (`patch-rcs.sh`), et les
  installateurs refont tout ; `start.sh` remet la copie gardée dans `/tmp` au démarrage ;
- `sums` (`tools/release package`) liste les fichiers d'une version : une copie coupée est abandonnée (`start.sh`, `install.sh`) ;
- « Disconnect » attend 45 s sans écriture du PC, et la page web attend 50 s avant de dire d'éjecter.

## L'heure

Settings → Date and time (`lib/clock.c`). Le fuseau est dans nos réglages (`"timezone"`), pas dans `/etc/localtime` : une
remise à zéro de Kobo l'efface, et rien n'est à changer dans le système. `ui_open` le met dans `TZ`, pour l'app et celles
qu'elle lance. La ville se cherche chez Open-Meteo, comme pour la météo ; les fichiers des fuseaux sont ceux de Kobo.
`clock.sh` met à l'heure par NTP : au démarrage, puis chaque minute tant que le wifi n'est pas venu. Une heure s'affiche
toujours avec `clock_text` (16:47 ou 4:47 PM) ; dans les fichiers, elle reste sur 24 h.

## La langue (lib/lang, lib/french.c)

Settings → Language : anglais ou français (`"language"` dans `data/system/settings.json`). Un texte s'écrit en anglais, dans
`tr("…")` ; sa traduction est une ligne de `lib/french.c`. `tools/check-french` dit ce qui manque, ce qui ne sert plus, et les
`%…` qui diffèrent ; une version ne se fabrique pas sans lui. En français, le clavier est en AZERTY.

## Les tailles (lib/ui.h)

Une seule échelle (300 points par pouce : 1 mm ≈ 11,8 pixels), la même dans toutes les apps :

| Mesure | Pixels | mm |
|---|---|---|
| marge des bords (`UI_MARGIN`) : l'heure, la flèche retour, les listes et la batterie s'alignent dessus | 64 | 5,4 |
| écart entre deux éléments (`UI_GAP`) | 32 | 2,7 |
| intérieur d'une fenêtre ou d'un menu (`UI_PAD`) | 48 | 4 |
| zone de toucher minimale (`UI_TOUCH`), boutons, barre d'état, ligne d'une ligne | 104 | 8,8 |
| icône de barre (`UI_ICON`) : retour, filtres, barre d'état, outils | 48 | 4 |
| trait des icônes et des bordures (`UI_STROKE`) ; séparateurs fins (`UI_HAIRLINE`) | 4 ; 2 | 0,34 ; 0,17 |
| barre de titre ; ligne de liste à deux lignes | 112 ; 136 | 9,5 ; 11,5 |
| texte : titre, normal, petit | 48, 40, 32 | 4, 3,4, 2,7 |
| arrondi (`UI_RADIUS`) | 20 | 1,7 |

## L'affichage (lib/display, lib/ui)

Une seule façon d'afficher, pour tous les écrans (menus, mangas, livres, fichiers, accueil…) : les 16 gris de l'écran, sans
trame ni flash. Le centre de contrôle ne garde que la couleur (`data/system/settings.json`). L'ancien mode Fast (noir et blanc
tramé, DU) a disparu en décembre 2026 : l'encre de ses pages ne bougeait pas moins longtemps (~130 à 150 ms pour les deux,
mesuré).

Le driver choisit la séquence d'un point par son état d'avant ; on écrit à la place un code
(`/dev/regal_wb`, `screen_write_states`), et nos séquences prennent la place de GCC16. On suit chaque
point (`struct track`, lib/display.c) : la teinte où il est vraiment et une mémoire de ses poussées, mises à jour à
chaque page par un modèle appris à la caméra (`tools/ink/track.py`). Le code envoyé est la poussée elle-même
(-12 à 12 trames, 12 au plus par page) : droit vers la couleur, sans passer par le noir ni le blanc, depuis là où le point
est, pas depuis le gris demandé. Ses voisins comptent : un point qu'on assombrit à côté de blancs immobiles est freiné (jusqu'à
1,4 niveau de trop en couleur) ; c'est compensé d'avance. Filmé, la même page après des pages différentes : 0,34 niveau
d'écart (0,41 avec des poussées fixes par paire de gris, 0,31 en passant par les bords, qui clignote, 0,27 avec un refresh complet à
chaque page). Un noir gardé reçoit une trame noire par page (il pâlit tout seul), un blanc gardé à côté d'un point qui
change, deux blanches. La charge est rendue au changement de chapitre (to_edge), et déjà sur l'écran de fin, pendant qu'on le lit
(`display_repay` : les points déjà blancs ou noirs, invisible) : le chapitre suivant n'attend plus ; en lisant, jamais
de refresh. Le modèle est appris à 29 °C. L'encre va environ
4 % plus vite par degré : la force de chaque poussée est recalculée au degré près (`waveform_speed`, d'après les trames de DU de
chaque zone), et la part des points qui prennent une trame de plus avec elle. Hors de 27 à 33 °C, les séquences sont en plus
allongées ou raccourcies comme DU, en trames entières réparties également. Avec les mêmes poussées de 27 à 33 °C, un point parti du
noir arrivait trop clair dans un gris à chaud, et le texte d'une bulle se lisait sur la page d'après : filmé dans l'app vers 30 °C,
0,7 niveau d'écart, 0,2 à 0,3 ensuite. Les autres températures sont calculées, pas filmées. Ce qui reste dépend du temps passé sur
la page d'avant (0,5 niveau entre 1 et 4 s, mesuré, pas corrigé). La forme d'onde s'écrit droit dans la
mémoire du driver (`/dev/regal_waveform`), sans sa commande « reload », qui perdait de la mémoire.

Une page du lecteur a deux passages (`display_show_page`) : l'image tout de suite, puis, 200 ms après, un second qui ne touche que
les points encore loin de leur teinte. Le premier prend la charge en compte : un point chargé vers le blanc est poussé plus fort
vers le noir, moins fort vers le blanc (au-delà de 40 seulement : sinon l'ancienne image reste dans les blancs). Le second corrige un
blanc dès 0,45 niveau, les autres dès 1,2 ; il rend la charge dans les points qui viennent d'arriver au noir et au milieu des blancs, où
rien ne se voit (au milieu des noirs gardés, ça redessinait les vieilles pages). Filmé à 60 images par seconde : aucun flash ; sur une page noire, la trace de la page d'avant
passe de 1,98 à 1,59. Après 115 pages à la suite, la charge moyenne s'arrête vers +34, et 0,5 % des points dépassent 65 ; le flash
du chapitre d'après la rend. La base est la même en gris et en couleur ; seule la poussée vers le noir change
(`display_set_colours`) : plus longue en couleur, trace dans les grands noirs 3,2 → 2,7. Essayés sans gain : pousser tous les
noirs plus fort, nettoyer un point sur huit à chaque page.

Un écran qui en remplace un autre (un quart de l'écran ou plus, peu de gris avant comme après) passe en GLR16
(REAGL, sans flash) : mesuré à la caméra sur six navigations de l'accueil, la trace de l'écran d'avant passe de
0,05–0,16 niveau à 0,04–0,08 (bruit 0,04). Avec beaucoup de gris (une page, une image), GLR16 les ferait passer
par le sombre (flash 34–45 sur une page en couleur) : nos séquences, alors. Au démarrage, la vidange : tout au noir, où les points chargés
vers le blanc prennent leurs courses noires en plus (invisibles), puis, s'il y en a de chargés vers le noir,
tout au blanc, où ils prennent leurs courses blanches ; puis l'image, deux fois (display_boot ; 1,2 à ~4 s ; au
premier essai, la charge moyenne de +4,2 à -3,9 ; la trace de l'écran d'avant, 0,06 niveau, comme avec un
flash). À la mise en veille (display_rest), quand on ne regarde plus, la même vidange si plus d'un point sur 20 est
au-delà de quatre courses, ou si la charge moyenne dépasse une demi-course ; sinon un flash. Un bouton ou un doigt
l'arrête entre deux tours. Au réveil, deux flashs. Ailleurs (l'ouverture d'une app, le retour à l'accueil, un nouveau
chapitre, le lecteur fermé), un simple flash GC16 : après 90 pages, la caméra n'y voit plus rien de la charge (moins de
0,2 niveau pour 100 trames). REFRESH_FLASH à 0 : sans flash.
Colour : Auto (chaque image, selon sa
part de pixels colorés), Black & white (toujours en gris, 300 ppp), Colour (toujours). Le stylo des notes garde
son A2. Une image (page, couverture) se prépare une fois (`display_prepare`) ; le texte et les
cadres sont en noir et blanc pur.

| Appel | Quand |
|---|---|
| `ui_show(zone)` | un écran qui s'ouvre, la page suivante d'une liste, une fenêtre qui se ferme ; une grande zone avec peu de gris, GLR16 |
| `ui_show_fast(zone)` | un retour sous le doigt (curseur, touches du clavier), en DU ; la zone est réaffichée avec `ui_show` à la fin du geste. Les boutons et les lignes le font seuls (`ui_pressable`) |
| `ui_show_open()` | l'ouverture d'une app, tout retour à l'accueil, l'écran qui revient d'une autre app (Files), le lecteur fermé : GC16 avec un flash, voulu |
| `ui_show_clean()` | tout l'écran au propre, sans flash : comme `ui_show` sur tout l'écran |
| rafraîchir (barre d'état) | GC16 avec un flash, voulu : il efface toutes les traces |

## La sauvegarde (lib/backup)

Une fois par jour, avec le wifi et si quelque chose a changé, l'accueil lance `bin/backup` en fond : il envoie les
données au serveur de l'app Mangas (`server/`, la même adresse et le même mot de passe), qui garde les 7 dernières de
chaque liseuse. Settings → Backup : la date de la dernière, le nom de la liseuse, « Back up now », « Restore… » (les
sauvegardes de toutes les liseuses).

| | |
|---|---|
| Gardé | les bibliothèques et la progression (mangas, livres, audio), le temps de lecture, le carnet de mots, les annotations, les carnets, les réglages, la ville de la météo, les réglages des jeux (la liste : `lib/backup_files.c`) |
| Pas gardé | les livres et les mangas eux-mêmes, les caches, les couvertures, les téléchargements, la charge de l'écran, les drives de Files (ils ont des mots de passe), l'adresse du serveur |
| L'archive | un zip, 50 Mo au plus ; les mêmes données donnent le même zip : son SHA-256 dit si quelque chose a changé |
| `data/system/backup.json` | l'identifiant de la liseuse, au hasard : ne pas le copier sur une autre |

Remettre une sauvegarde : tout est d'abord écrit dans `data/restore/`, puis mis en place par des renommages ; coupé au
milieu, l'accueil finit au démarrage suivant. Les données d'avant restent dans `data/before-restore/<date>/`. L'adresse
du serveur reste celle de la liseuse : sur une liseuse neuve, la régler d'abord dans Manga, copier les livres, puis
remettre la sauvegarde (Books oublie la progression d'un livre qu'il ne trouve pas).
Journal : `/tmp/kobo-os-backup.log`.

## Mangas

Comme Tachimanga : une bibliothèque (grille de couvertures, « Continue »), des sources, une page par série, un lecteur
vertical (webtoon) ou horizontal (une page par écran). Seuls les boutons de page tournent les pages (dans toutes
les apps) ; l'écran sert au reste. Dans le lecteur, un appui long ouvre le menu (avec la barre d'état en haut) : le
rendu, la force du zoom, le chapitre d'avant ou d'après, « Series » (la page de la série ; Back remonte de là). Un double
toucher zoome autour du doigt (50 % par défaut), repris des images d'origine pour lire les bulles ; un glissé
déplace la vue, un autre double toucher dézoome. L'ajustement, gardé par série : Fit page (la page entière ; en vertical, les images
étroites gardent leur taille) ou Fill width (toute la largeur ; en horizontal, les boutons parcourent la page
écran par écran avant de passer à la suivante). Le menu est dans `lib/reader_menu.h`, pour les autres lecteurs.
Après la dernière page (ou le bas de la bande), un écran de fin : « End of Chapter 12 », le suivant, et ce que font
les boutons (avancer : le chapitre suivant ; reculer : retour à la dernière page), et « Read again » : le chapitre
depuis le début. Le chapitre est alors marqué lu.
La liste des chapitres de la série : « Go to » ouvre un pavé numérique, le
numéro tapé amène à la page du chapitre (le numéro que donne la source, sinon celui du nom, sinon le rang) et le
montre en noir ; l'ordre (Oldest first / Newest first, gardé par série) est dans les filtres.
La page tourne dès l'appui, pas au
relâché. Pendant qu'on lit, et déjà pendant que l'encre bouge, les écrans d'un appui en avant ou en arrière sont
dessinés et préparés d'avance, avec leurs poussées (~170 ms, sur les deux cœurs) : l'encre bouge ~60 ms après l'appui.
La charge électrique de chaque point (ce que nos transitions lui donnent en plus des modes d'origine, qui ne la
changent pas) est comptée pour tout l'écran et gardée (`data/system/charge`).
La couleur : devant chaque point de l'écran, un filtre rouge, vert ou bleu, en diagonales (le point (x, y) montre
la composante (x + y + 1) % 3). L'app écrit elle-même dans chaque point la valeur de sa composante, la couleur
poussée de 50 % sans changer de teinte, et le driver l'affiche telle quelle. Son traitement couleur (CFA G2) triple
l'écart de chaque composante à la moyenne : avec notre +60 % d'avant, des aplats et des teintes fausses. Mesuré à
la caméra contre l'image d'origine (R² après la meilleure correction des couleurs, 1 = parfait) : 0,70 → 0,81.

| Source | Où |
|---|---|
| On device | `/mnt/onboard/Mangas/<Série>/<Chapitre>/` (images JPEG, PNG, WebP) ou `<Chapitre>.cbz` ; sur le PC : `build/Mangas/` |
| MangaDex | l'API publique, séries « safe » et « suggestive », chapitres en français (ou en anglais, au choix dans les filtres de MangaDex) |
| Suwayomi | le serveur Suwayomi du PC et ses extensions (voir plus bas) |

Discover → Genres : les manhwas de MangaDex par genre (Action, Romance, Fantasy…), les plus suivis d'abord ; Latest est
dans les filtres, et Search y cherche dans le genre. En haut des genres (et dans les filtres), la source : MangaDex, ou celles du
serveur qui ont des genres (`genre` dans `server/src/sources/`).

### Suwayomi

[Suwayomi-Server](https://github.com/Suwayomi/Suwayomi-Server) v2.4 tourne sur le PC et fait tourner les extensions
Tachiyomi qu'on y installe : il va chercher sur les sites, l'app ne parle qu'à lui, par son API GraphQL (`POST /api/graphql`) ;
seules les images (couvertures, pages) sont des GET sur `/api/v1/…`, en HTTP sur le réseau local. Discover → MesMangas : les sources du serveur (relues à chaque ouverture : une extension ajoutée
apparaît), et au-dessus « Search all sources » : un titre cherché dans toutes les sources, un groupe par source
(ses premières séries, « Failed » si elle ne répond pas), chacune affichée dès qu'elle répond. Une source choisie
marche comme MangaDex (Popular / Latest dans les filtres, Search, la série, le lecteur ; les pages passent
par le serveur et vont dans le cache). Le sens par défaut : Vertical si les genres disent Manhwa, Manhua, Webtoon,
Long Strip, Full Color (ou une origine coréenne ou chinoise), sinon Horizontal. L'adresse du serveur, la même pour toutes les
apps : Settings → Server, sur l'accueil ; s'il ne répond pas : « Server not
reachable: check its address in Settings » et Retry.
Pour les tests : `SUWAYOMI_ONLY_SOURCES=0` (des identifiants séparés par des virgules) limite la recherche partout à
ces sources (`0` : Local source), pour ne pas interroger les sites.

Les données : `data/mangas/library.json` (bibliothèque, progression, réglages), `data/mangas/cache/` (les pages
téléchargées, 500 Mo au plus), `data/mangas/covers/`, `data/mangas/downloads/`.

Lire sans wifi : sur la page d'une série, la flèche au bout de chaque chapitre le garde sur la liseuse (« … » :
en attente, « 35% » : en cours, la flèche sur fond noir : il y est ; un toucher propose alors de l'effacer). La flèche
de la barre de boutons : From Ch 151 to the end (depuis là où on en est), Download all, Stop. La corbeille, à côté, efface
tous les chapitres gardés de la série, après confirmation. Les chapitres vont dans `data/mangas/downloads/`, hors du
cache ; un programme à part les prend : il continue quand on quitte l'app, attend si le wifi manque, et l'app le
relance après un redémarrage.
Le téléchargement s'arrête s'il reste moins de 500 Mo.
En lisant, le chapitre ouvert et le suivant sont gardés en entier, tout seuls. Quand les deux sont là, le wifi se coupe
(`wifi_pause`, le drapeau `/tmp/kobo-os-wifi-pause`) ; il revient au chapitre d'après ou en quittant le lecteur. Pas de
coupure sur le chargeur, pendant une session ssh, avec le Bluetooth, ou si on le rallume à la main. « Continue » sur un
chapitre gardé s'ouvre sans rien demander au serveur.

Le cloud : le serveur (`server/`) garde dans R2 les chapitres qu'on lui demande, et seulement eux ; ils se lisent ensuite
même si le site ne les a plus. Tous les Kobo réglés sur ce serveur le partagent, sans compte. Pour les séries de MesMangas,
la flèche d'un chapitre ouvre un menu : Download to this device, Save to the cloud (ou retirer de l'un, de l'autre) ; celle
de la barre fait pareil pour la série. L'icône d'un chapitre : sur fond noir, il est sur la liseuse ; un nuage, il est dans
le cloud (trois points dessous : le serveur ne l'a pas encore pris, environ 40 pages par minute).
En haut de la bibliothèque, trois vues : Library, On device (les séries qui ont des chapitres téléchargés, sans wifi aussi)
et Cloud (ce que le serveur garde, et la place prise ; sans wifi : la dernière liste connue, `data/mangas/cloud.json`). La
pastille : combien de chapitres y sont. Tout se fait depuis la page de la série : la corbeille efface ses téléchargements, le
menu de la flèche la retire du cloud (pour tous). À 8 Go il ne garde plus rien de nouveau (gratuit jusqu'à 10). À faire une fois, dans l'ordre : `server/README.md`, « Cloud ».

Ce que consomme la liseuse allumée, sur une page (`tools/battery/drain.sh`, le 22 décembre ; batterie : 2188 mAh) :

| Lumière | Wifi | Courant |
|---|---|---|
| 84 | allumé | 229 mA |
| 40 | allumé | 162 mA |
| 0 | allumé | 130 mA |
| 84 | coupé | 128 mA |
| 0 | coupé | 33 mA |

L'économie d'énergie du wifi (`iwconfig wlan0 power on`) n'y change rien : 127 mA au lieu de 130.

## Livres

`bin/livres` (« Books », dans Reading) : les livres par MuPDF 1.28.7 (`third_party/mupdf`, AGPL, comme Inkcat). EPUB, FB2, MOBI (le texte se met en page à la taille de l'écran), PDF, CBZ, XPS (des pages fixes).
Les livres achetés chez Kobo (DRM, dans `.kobo/kepub/`) ne sont pas lus ; un livre qui ne s'ouvre pas :
« This book can't be opened (protected or damaged) ».

Toucher un livre ouvre sa page, comme une série de mangas : lire (ou Continue), le garder dans le cloud (100 Mo par fichier au
plus), l'effacer (avec ses passages surlignés et ses notes). Pareil dans Audiobooks, avec les pistes dessous : en toucher une la
joue (`lib/media_bar` : les boutons communs). « Continue reading » lit tout de suite, puis montre la page en sortant.
Dans le lecteur audio, « Sleep timer » (en haut à droite) arrête le son après 15 ou 30 minutes, 1 heure, ou à la fin de la
piste, la liseuse en veille aussi.

La bibliothèque : les couvertures en grille (la première page rendue en petit, gardée en cache), le titre dessous,
« Continue » pour le dernier livre, l'ordre (Recent, Title, Author) dans les filtres. Les livres sont cherchés sous
`/mnt/onboard` (sans les dossiers cachés comme `.kobo` et `.adds`, ni `Mangas`) ; sur le PC, sous `build/Books/`.
Les `.txt` (lus par MuPDF) ne comptent que dans `Books/`. `livres CHEMIN` ouvre ce livre (il entre dans la
bibliothèque), et quitte à sa fermeture : c'est ce que fait Files.

Discover (dans la barre de titre de Books et d'Audiobooks, `lib/media_screen`) : les livres de Project Gutenberg, les livres
audio de LibriVox, en anglais ou en français (les plus demandés, ou Search), et ceux du cloud. Toucher un livre : Download to
this device, Save to the cloud, chacun à part ; les icônes sont celles des mangas. Tout passe par
le serveur (`server/src/media.js`) ; les fichiers se prennent en fond, l'app fermée aussi (`lib/media`, `media --downloads`,
le journal : `/tmp/kobo-os-media.log`). Pas d'autres sources : Standard Ebooks réserve son catalogue aux donateurs, Ebooks
libres et gratuits ne répond pas, Litterature audio bloque les programmes.

Le lecteur : une page par écran, en gris lissé, avec l'affichage choisi (sans flash). Les boutons de page tournent les pages,
un appui long ouvre le menu (`lib/reader_menu`, avec la barre d'état en haut) : la taille du texte (7 tailles, de 7 à 20 points), l'interligne,
le zoom, Fit page / Fill width (PDF, gardé par livre), Contents (la table des matières), Search, Annotate, Annotations,
Book, la page du livre (« Files » si le livre vient de Files). Un double toucher zoome autour du doigt, un autre dézoome, un glissé déplace la vue.
En bas : la page dans le chapitre, le pourcentage du livre, l'heure.

Le dictionnaire (`apps/livres/dict.h`), sans wifi : un appui long sur un mot d'une page en anglais montre sa carte
(ses traductions, sous son mot de base : « left » : leave, left), loin du mot. Un toucher ou un bouton la ferme ;
« Menu » dessus ouvre le menu, comme un appui long ailleurs (marges, entre deux paragraphes, bas de l'écran). Une page
est en anglais si 5 % de ses mots sont « the », « and »… : dans un livre en français, l'appui long ouvre toujours le menu.
Le fichier : WikDict (le Wiktionnaire, CC BY-SA) et les formes des mots d'AGID, 153 000 mots et formes, une ligne
chacun, triées, cherchées par dichotomie sur le disque. Sur trois romans : 99,5 % des mots en minuscules trouvés (les
noms propres, non). Le refaire : `tools/dictionary.py` (les adresses des sources sont au début).
Chaque mot trouvé entre dans le carnet (`data/livres/words.json`), avec sa traduction et sa phrase. L'app Words
(`apps/words.c`, dans Reading) : la liste (To learn, Known), et Review : une carte par mot, la traduction après « Show ».

Search (le menu du livre) : un mot ou un bout de phrase dans tout le livre, sans regarder les majuscules ni les accents, les
mots coupés en fin de ligne aussi. Toucher un passage y va ; il reste sur fond gris jusqu'à la page suivante. 200 au plus.

Annoter (`apps/livres/annot.h`) : des surlignages et des dessins, chacun avec un commentaire ou non. Au stylet, tenir le bas
du bouton en écrivant annote avec l'outil choisi : Marker surligne les mots que le trait couvre, Pen garde l'encre. Un
clic en haut (moins de 300 ms, sans toucher l'écran) ouvre le menu des annotations : l'outil, 5 couleurs, 3 épaisseurs
(aussi par Annotate dans le menu du livre ; « Use finger » : chaque trait du doigt annote, jusqu'à Done). Sans bouton,
le stylet fait comme le doigt. L'encre s'affiche tout de suite en A2, puis sa zone est réaffichée proprement, sans flash.
Toucher une annotation : sa couleur, son commentaire (au clavier ; vide : supprimé), le passage, Delete ; un
commentaire a un petit carré dans la marge. Annotations (le menu) : la liste.
La position et les surlignages sont repérés par le chapitre et le nombre de caractères avant (sans les espaces ni les
traits d'union) : ils restent sur les mêmes mots quand la taille du texte change. Un dessin : chaque point est accroché au
caractère le plus près, en hauteurs de ce caractère ; à une autre taille, chaque morceau suit son mot (un trait que la
nouvelle mise en page coupe sur deux lignes est coupé en morceaux). Les tailles de texte fixées par le livre (px, pt)
suivent aussi la taille choisie (MuPDF, `html-layout.c` : comptées pour un texte de 12 pt ; un px fait 0,75 pt).

À la première ouverture d'un PDF qui a du texte, une fenêtre propose Reflow et l'explique (`offer_reflow`).
Un PDF : Layout dans le menu, Original (ses pages) ou Reflow (son texte remis en page comme un EPUB, à la taille du
texte choisie, images gardées), gardé par livre. Reflow convertit le PDF une fois (« Loading… ») en un EPUB caché
(`data/livres/reflow/<livre>.epub`, refait si le PDF change) : le texte structuré de MuPDF, page par page, par
chapitres de 20 pages (et à chaque partie du sommaire) ; les colonnes mêlées (lignes côte à côte dans un bloc) sont
redécoupées par régions. `<livre>.map` donne l'ancre de chaque page du PDF : on passe d'une version à l'autre à la
même page. Les passages surlignés en Reflow sont à part (`marks/<livre>-reflow.json`).
Mesuré sur le PC : 300 pages en ~0,5–0,7 s (~38 Mo au plus), 1747 pages en ~2,7 s (~66 Mo).

MuPDF est compilé une fois par son propre Makefile (`build/mupdf`, `build/kobo/mupdf` avec zig), sans X11, OpenGL,
curl, JavaScript, OCR ni les grandes polices CJK et Noto (`TOFU_CJK`, `TOFU_NOTO`) : `bin/livres` fait ~6 Mo sur la liseuse.
Mesuré sur la liseuse : ouvrir un livre ~0,8 à 1,3 s (avec le flash), tourner une page ~440 ms de l'appui à la fin de
l'encre (la page suivante est rendue d'avance), changer la taille du texte ~0,3 s de mise en page, ~1,2 s en tout.

Les données : `data/livres/library.json` (les livres, leur progression, les réglages), `data/livres/covers/`,
`data/livres/marks/<livre>.json` (les annotations : surlignages, dessins, commentaires), `data/livres/reflow/` (les PDF en Reflow).

## Drawing

L'app `notes` (son nom, ses données et l'export gardent « notes ») : des dessins au doigt ou au stylet. Le stylet : un stylet MPP (Metapen M1, Kobo Stylus 2), vu par la dalle
sans Bluetooth (`lib/touch` : MT_TOOL_PEN, la pression 0..4095 ramenée à 0..1, le survol, les boutons
BTN_STYLUS / BTN_STYLUS2). L'épaisseur suit la pression (30 à 150 % du stylo choisi), le survol n'écrit pas. Le
bouton latéral (une bascule, deux moitiés ; laquelle est en haut : `PEN_UPPER_BUTTON` dans `lib/touch.h`, ou
`PEN_UPPER=stylus|stylus2`, chaque appui écrit dans le journal) : le haut tenu gomme, le bas tenu surligne (jaune
clair, sous l'encre, une trame pendant le trait), pas de double clic ; pendant le stylet et 2 s après, un doigt ou la paume n'écrit pas sur la page (la
barre d'outils marche toujours). Dans l'émulateur : `P` fait de la souris le stylet (survol sans bouton, la
pression à la molette, le bouton droit : le bouton du stylet), ou `pen`, `hover` et `click` par le tube de pilotage.
La liste : les carnets en grille (vignette de la première page, nom, date), « New » (le nom au clavier), un appui long
pour renommer ou supprimer. Un dessin : la page sous une barre d'une ligne (retour, le stylo : le toucher
change l'épaisseur, 3 au choix, gomme qui retire les traits entiers, annuler, refaire, le menu : modèle
Blank / Lined / Grid et export PNG, avec la barre d'état entière, nouvelle page, supprimer la page ; à droite
« 2 / 5 », rafraîchir : la page redessinée et un flash, et la batterie). Ce qui est gommé ou annulé : son rectangle
en GC16 avec un flash, une seconde après (les modes sans flash laissent la trace d'un point qui reste blanc). Les boutons de page changent de page (ils n'en créent pas).

L'encre (`lib/pen_ink.h`, la même que les livres et Doodle Duo) : chaque morceau de trait est affiché aussitôt
en A2, un affichage à la fois (les suivants s'additionnent pendant ce temps) ; une seconde après le dernier trait, la
zone est redessinée depuis les vecteurs et réaffichée au propre. Mesuré sur la liseuse (un glissé
rapide) : du toucher à la fin de l'encre ~195 ms (médiane), le premier morceau ~105 ms ; plusieurs
affichages à la fois, ou DU : pire (le driver les fait l'un après l'autre).

Les données : `data/notes/<id>/` (`notebook.txt`, `page-001.txt` : les traits en points, `v` au lieu de `s` avec
l'épaisseur de chaque point au stylet, `h` le surligneur, `thumb.pgm`), sauvées
3 s après un changement, en changeant de page, en quittant et à l'arrêt de l'app. L'export : `/mnt/onboard/Notes/<carnet>/page-N.png`.

## Météo

Un seul écran : la ville (la toucher pour en chercher une autre au clavier), maintenant (icône, température,
ressenti, vent, pluie), les 16 prochaines heures, les 7 jours (icône, pluie, min–max sur une barre).
Les données : Open-Meteo, sans clé (prévisions et recherche de ville). La ville par défaut vient du fuseau de la
liseuse (`/etc/localtime` → Toronto). Mises à jour à l'ouverture, avec « Refresh » et toutes les 30 minutes ;
sans réseau, les dernières gardées (« Updated 18:07 »). Les données : `data/meteo/place.json`, `data/meteo/forecast.json`.

Sur l'accueil, en haut, sur deux lignes : l'icône, la température, le temps en mots, puis le max et le min du jour, la
ville (et « 3 h ago » si les données ont plus d'une heure). Mises à jour en fond (un processus à part) quand elles ont
plus de 30 minutes et que le wifi est là : l'accueil ne les attend jamais. La toucher : Location (la recherche de
ville), Units (°C / °F, `"temperature_unit"` dans `data/system/settings.json`), « Open Weather » (la seule entrée de l'app Météo : pas de tuile).
Sur l'écran de veille : une ligne entre la date et le chat ; vieilles et wifi là, mises à jour d'abord (2 s au plus).
Le code commun : `lib/forecast.h` (Open-Meteo, le cache), `lib/weather.h` (l'unité, la mise à jour en fond, le
choix de la ville), `lib/weather_icons.h`. Pour essayer sans réseau : `WEATHER_OFFLINE=1`.

## Calendar

`bin/calendar` : un mois en grille, les semaines commencent le lundi, aujourd'hui dans un rond noir. Pas de tuile
sur l'accueil : on l'ouvre en touchant l'heure de la barre d'état, puis « Calendar », depuis n'importe quelle app ;
la flèche retour ramène à cette app. Les boutons de page changent de mois ; « Today » (à droite du titre, quand
un autre mois est affiché) revient au mois d'aujourd'hui.

Un point sous un jour : il a des événements. Toucher un jour ouvre sa liste (`day.c`), puis un événement (`edit.c`). Ils sont dans
`data/calendar/events.json` (`lib/events.h`), lu aussi par l'accueil et l'écran de veille. `ring` : quand le rappel sonne, enlevé une
fois sonné. La fenêtre est celle de la minuterie (`lib/alarm.h`), dans toutes les apps.

## Timer

`bin/timer` : une minuterie (des durées toutes faites, ou + et − ; 23 h 59 au plus) et un chronomètre (99 tours). La
tuile de l'accueil, ou l'heure de la barre d'état, puis « Timer ». Les deux continuent sans l'app, en veille et après un
redémarrage : `data/timer/timer.json` garde l'heure de fin, `data/timer/stopwatch.json` l'heure de départ.

À la fin (`lib/countdown.h`), dans n'importe quelle app : « Time's up », Stop ou « +5 min » ; la lumière clignote
doucement une minute au plus, puis revient à son réglage ; des bips dans le casque Bluetooth s'il est connecté et que
rien ne joue. En veille, la liseuse se réveille à l'heure de fin. Éteinte à ce moment-là, elle sonne au démarrage
suivant (« ended at 14:05 »).

## Files

`bin/files` : les fichiers. Le premier écran : On device (`/mnt/onboard` ; sur le PC `build/onboard/`, avec les liens
`Books` et `Mangas` vers `build/Books` et `build/Mangas`), chaque drive, « Add drive ». Un dossier : les dossiers
d'abord, le nom et une ligne (« EPUB · 7.0 MB », « Folder », « Image folder · Manga »), les pages, l'ordre (Name, Date,
Size, gardé dans `data/files/settings.json`) dans les filtres ; les fichiers cachés (`.xxx`) ne sont pas montrés.

Toucher ouvre : EPUB, PDF, FB2, MOBI, TXT, XPS dans `livres CHEMIN` ; un CBZ ou un dossier d'images dans
`mangas CHEMIN` ; le reste : « Can't open this file ». Le lecteur a un bouton « Files » pour revenir.
Un appui long : Open, Add to library (un livre est copié dans `Books/` ; un manga dans `Mangas/<Série>/`, le nom de la
série au clavier, puis `mangas --add SÉRIE` le met dans la bibliothèque), Rename, Delete (avec confirmation).

Les drives : WebDAV (Nextcloud, un NAS, `rclone serve webdav`), avec un utilisateur et un mot de passe (Basic).
« Add drive » : Name, Address, User, Password, Test (un PROPFIND), Save ; un appui long sur un drive : Edit, Remove.
Dans un drive, un appui long : Open (téléchargé dans `data/files/cache/`, un seul fichier gardé), Download (dans
`Books/`, `Mangas/<Série>/` ou `Downloads/`, avec « Downloading… 42% »), Add to library. Les données :
`data/files/drives.json` (mode 600 : les mots de passe y sont en clair).

Google Drive (`apps/files/google.c`) : seulement les fichiers choisis (permission `drive.file`, sans vérification longue par
Google). La liseuse montre un QR code vers elle-même, renvoie le téléphone chez Google (connexion et choix en une fois),
Google revient à `https://inkcat.app/drive/`, et cette page rend le code à la liseuse, qui l'échange contre un jeton (PKCE),
gardé dans `drives.json`. L'identifiant vient de `~/.config/kobo-os/google.mk` (`GOOGLE_ID = …`, `GOOGLE_SECRET = …`), hors du
dépôt : sans lui, Google Drive n'est pas proposé. Essai sans Google : `INKCAT_GOOGLE=http://127.0.0.1:9000`, un faux Google.

`mangas CHEMIN` lit un CBZ ou un dossier d'images d'où qu'il vienne (sous `Mangas/`, c'est la série locale).
Plus tard : la remise en page des PDF.

## Games

`bin/games` (« Games » sur l'accueil) : des jeux à deux. Le menu, en portrait : une grille de cartes (deux colonnes,
huit jeux au plus), chacune avec son petit dessin, son nom et une ligne pour y jouer. Chaque jeu choisit son sens :
Snake et Crosswind en paysage, les boutons de page en bas, un bouton par joueur (dans l'émulateur : ↓ → celui de
gauche, ↑ ← celui de droite) ; les autres en portrait, au toucher ou au stylet. La croix en haut à droite revient au
menu ; la flèche ‹ du menu, à l'accueil. Avant chaque manche aux boutons, les deux appuient (« Ready ») ; « Swap sides » sur cet
écran si les côtés sont inversés (gardé dans `data/games/sides`).

| Jeu | Le bouton | But |
|---|---|---|
| Snake | appui court : un quart de tour à droite ; tenu (280 ms) : à gauche | 3 manches |
| Crosswind | à son tour : tenir, l'angle balaie, lâcher le garde ; tenir, la puissance monte, lâcher tire | 3 manches |
| Hidden Word | au toucher, la liseuse droite (portrait) | trouver le mot de l'autre en 10 essais |
| Last Leaf | au toucher, la liseuse droite (portrait) | trouver le secret de l'autre, lettre par lettre |
| Doodle Duo | au stylet (ou au doigt), en portrait | faire deviner le plus de mots en 60, 90 ou 120 s |
| Sea Duel | au toucher, en portrait, la liseuse qu'on se passe | couler toute la flotte de l'autre |
| Colour Code | au toucher, en portrait (à deux, ou seul : un code au hasard) | trouver le code de 4 couleurs en 10 essais |

| Fichier (`apps/games/`) | Rôle |
|---|---|
| `main.c` | le menu (les cartes) |
| `common.c` | les jeux en paysage : la toile tournée, les deux boutons, l'écran « Ready », la croix |
| `portrait.c` | les jeux en portrait : l'affichage, « Pass the reader », l'écran de fin |
| `wordkit.c` | les jeux de mots : les cases, le clavier, le secret, le résultat |
| `snake2.c`, `crosswind.c`, `words.c`, `leaf.c`, `doodle.c` (+ `doodle_words.c`), `seaduel.c`, `colourcode.c` | un jeu chacun |

Crosswind : un duel d'artillerie, du vent à chaque tour, l'obus creuse le sol ; sa trajectoire reste en points.

Hidden Word (`apps/games/words.c`) : un joueur tape en secret un mot de 3 à 9 lettres (des points, « Show » pour le
voir), passe la liseuse ; l'autre a 10 essais de la même longueur. Chaque lettre : à sa place (verte, pleine),
ailleurs (orange, bordée de noir, un point dans le coin), absente (le contour, la lettre en gris) ; une lettre
répétée n'est « ailleurs » qu'autant de fois qu'il en reste. Le clavier garde ces couleurs. Pas de dictionnaire.
« Play again » échange les rôles. L'encre : une lettre tapée en DU, la rangée validée préparée pour la couleur et
affichée sans flash ; un flash au choix du secret, au début de la recherche et sur le résultat.

Last Leaf (`apps/games/leaf.c`) : le secret est un mot ou une courte phrase (24 caractères, « Space » entre les
mots). L'autre touche une lettre à la fois : trouvée, elle se montre partout (verte) ; absente, une des 9 feuilles
de l'arbre tombe (orange, sur le sol). Les touches jouées gardent leur couleur. Perdu : le secret se montre en
gris. Les écrans communs aux deux (le secret, « Pass the reader », le résultat, le clavier) : `apps/games/wordkit.c`.

Doodle Duo (`apps/games/doodle.c`) : en vrai, à deux. Celui qui dessine voit seul un mot tiré au hasard (nos listes,
~200 choses faciles à dessiner en anglais et en français : `doodle_words.c` ; la langue et la durée gardées dans
`data/games/doodle`), le cache (« Draw ») et le dessine ; l'autre devine à voix haute. « Got it » (un point) ou
« Skip » montrent le mot suivant, le temps arrêté ; « Peek » le remontre 1,5 s ; « Erase all ». À la fin du temps,
« Pass the reader » : l'autre dessine. Le plus de mots gagne ; « Play again » échange qui commence. L'encre : celle
des livres (`lib/pen_ink.h`, A2 morceau par morceau, un seul affichage à la fois), le trait lu au tactile par le crochet
du stylet ; la paume ne dessine pas, les boutons marchent toujours. Le temps en DU chaque seconde. Le mot caché et
« Erase all » : au propre, sans flash (vu à la caméra : aucune trace).

Sea Duel (`apps/games/seaduel.c`) : la bataille navale, la liseuse qu'on se passe. Chacun cache 5 navires (5, 4, 3,
3, 2) sur 10 × 10 : toucher une case pose le suivant, toucher un navire le choisit, encore une fois le tourne ; une
case vide déplace le choisi ; « Random », « Clear », « Done ». Puis un tir par tour : la grille de l'autre en grand
(un point : manqué, une croix : touché, le navire coulé se montre), la sienne en petit avec les tirs reçus, la
flotte adverse rayée à mesure. « Pass the reader » entre chaque tour. « Play again » : l'autre commence.

Colour Code (`apps/games/colourcode.c`) : l'un cache un code de 4 couleurs parmi 6 (répétitions permises), l'autre a
10 essais ; « Solo » : un code au hasard. Après chaque essai : un rond plein et un nombre (bonne couleur, bonne
place), un rond vide et un nombre (bonne couleur, mauvaise place ; une couleur comptée au plus autant de fois
qu'elle est dans le code). Les couleurs : rouge, orange, jaune, vert, bleu, violet, saturées, écrites pour le filtre
couleur (`display_prepare`, comme les annotations des livres), chacune avec une petite forme (triangle, losange,
carré, croix, point, anneau) pour le noir et blanc. Jamais de DU ni d'A2 sur des pions : chaque rangée redessinée
est affichée au propre. L'émulateur ne montre pas ces couleurs (pas de filtre) : à voir sur la liseuse. Les cartes
du menu sont préparées une à une (une carte en couleur reste en couleur en Auto).

L'encre des jeux en portrait (`portrait.c`) : « Pass the reader » avec un flash (rien ne reste de la flotte ou du
mot de l'autre), l'écran d'après sans flash ; pendant le jeu, un toucher en DU sur sa zone, le reste au propre (la
couleur préparée).

L'encre de Snake et Crosswind (`common.c`) : tout est dessiné sur une toile en paysage, recopiée tournée dans
l'écran. Ce qui bouge s'affiche en A2 sur de petites zones, ~8 images par seconde sur la liseuse ; le jeu suit le
temps réel. La place quittée (la queue du serpent) s'efface en GL16 partiel, sans flash (A2 vers le blanc laisse
une trace). Un flash seulement au début d'une partie, d'une manche ou d'un tour de Crosswind.
