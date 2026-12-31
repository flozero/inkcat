# Compile les apps avec la bibliothèque commune (lib/) :
#   make                     →  toutes les apps : build/bin/<nom> (apps/snake.c → snake, apps/home/ → home)
#   make kobo                →  pareil pour la liseuse : build/kobo/bin/<nom>, et build/kobo/kobo-ctl
#   make APP=apps/snake.c    →  une seule app : build/app (un fichier, ou un dossier : tous ses .c)
#   make kobo APP=...        →  build/kobo/app, pour la liseuse
# Les fichiers de lib/ et mbedTLS ne sont recompilés que s'ils ont changé (mbedTLS : une seule fois).
BUILD ?= build
MBEDTLS = third_party/mbedtls
CFLAGS = -O2 -Wall -Wextra -g -iquote lib -iquote third_party/cjson -iquote third_party/miniz -isystem $(MBEDTLS)/include \
	-isystem third_party/libwebp/src -isystem third_party
# L'identifiant de Google Drive (apps/files/google.c), hors du dépôt : deux lignes, GOOGLE_ID = … et GOOGLE_SECRET = …
-include $(HOME)/.config/kobo-os/google.mk
$(BUILD)/bin/files: CFLAGS += $(if $(GOOGLE_ID),-DGOOGLE_ID='"$(strip $(GOOGLE_ID))"' -DGOOGLE_SECRET='"$(strip $(GOOGLE_SECRET))"')
$(BUILD)/bin/files: $(wildcard $(HOME)/.config/kobo-os/google.mk) # refaite si l’identifiant change
STRIP = # -s : sans les symboles, pour une version publiée (tools/release)
LDLIBS = -lm -lpthread $(STRIP)

# Les apps : un fichier apps/<nom>.c, ou un dossier apps/<nom>/ (tous ses .c).
APPS = $(sort $(basename $(notdir $(wildcard apps/*))))
# Un fichier .zig remplace le .c du même nom : il est compilé à sa place.
pick = $(filter-out $(patsubst %.zig,%.c,$(filter %.zig,$(1))),$(1))
app_files = $(call pick,$(wildcard apps/$(1).c apps/$(1).zig apps/$(1)/*.c apps/$(1)/*.zig))
app_sources = $(patsubst %.zig,$(BUILD)/%.o,$(call app_files,$(1)))

# Zig : un .o par fichier .zig, lié avec le reste comme un .o de C.
ZIG_TARGET = # vide : ce PC
ZIG_FLAGS = -O ReleaseSafe -fPIC -fno-stack-check -lc
# Zig commence par zig/root.zig (il règle panic), qui charge le fichier. c : zig/c.h traduit en Zig.
ZIG_C_MODULE = -Mc=$(BUILD)/c.zig
ZIG_MODULES = --dep file -Mroot=zig/root.zig $(ZIG_FLAGS) --dep c -Mfile=$(1) $(ZIG_C_MODULE)
ZIG_C_FLAGS = -D_FORTIFY_SOURCE=0 -lc -I lib -I third_party/cjson -I third_party/miniz -I third_party

# libwebp : son décodeur seulement (src/dec, src/dsp, src/utils), pour les images WebP.
WEBP = third_party/libwebp
WEBP_SOURCES = $(wildcard $(WEBP)/src/dec/*.c $(WEBP)/src/dsp/*.c $(WEBP)/src/utils/*.c)
LIB_OBJECTS = $(patsubst %,$(BUILD)/%.o,$(basename $(call pick,$(wildcard lib/*.c lib/*.zig)))) $(patsubst %.c,$(BUILD)/%.o,third_party/cjson/cJSON.c third_party/miniz/miniz.c third_party/qrcodegen/qrcodegen.c $(WEBP_SOURCES))
MBEDTLS_OBJECTS = $(patsubst $(MBEDTLS)/library/%.c,$(BUILD)/mbedtls/%.o,$(wildcard $(MBEDTLS)/library/*.c))
LIBS = $(BUILD)/libkobo.a $(BUILD)/libmbedtls.a

# La liseuse : un processeur ARM en 32 bits. zig cc fait un binaire statique,
# qui ne dépend pas des bibliothèques installées sur la liseuse.
KOBO_CC = zig cc -target arm-linux-musleabihf -mcpu=cortex_a53
KOBO_CXX = zig c++ -target arm-linux-musleabihf -mcpu=cortex_a53

# Sans APP : toutes les apps. Avec APP : celle-là seulement, dans build/app (comme avant).
.DEFAULT_GOAL := $(if $(APP),app,all)
.PHONY: all app ctl kobo links net-test zig-test

all: $(APPS:%=$(BUILD)/bin/%) links

# Chaque app : build/bin/<nom>, refaite si un de ses fichiers ou la bibliothèque change.
.SECONDEXPANSION:
$(BUILD)/bin/%: $$(call app_sources,$$*) $$(wildcard apps/$$*/*.h apps/$$*/*.html) $(LIBS)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -o $@ $(call app_sources,$*) $(LIBS) $(LDLIBS)

# Sur le PC, build/ ressemble au dossier de la liseuse : fonts/, certs/, images/ et dict/ à côté de bin/ (des liens).
links:
	@mkdir -p $(BUILD)
	@[ -e $(BUILD)/fonts ] || ln -s ../fonts $(BUILD)/fonts
	@[ -e $(BUILD)/certs ] || ln -s ../certs $(BUILD)/certs
	@[ -e $(BUILD)/images ] || ln -s ../images $(BUILD)/images
	@[ -e $(BUILD)/dict ] || ln -s ../dict $(BUILD)/dict

APP_SOURCES = $(if $(filter %.c,$(APP)),$(APP),$(wildcard $(APP)/*.c))
app: $(LIBS)
	$(CC) $(CFLAGS) -o $(BUILD)/app $(APP_SOURCES) $(LIBS) $(LDLIBS)

# L'outil de pilotage (tools/kobo-ctl.c) : captures, touchers et boutons, lancé par tools/kobo.
ctl:
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $(BUILD)/kobo-ctl tools/kobo-ctl.c $(STRIP)

# Les tests d'un fichier Zig : make zig-test FILE=lib/clock.zig
zig-test: $(LIBS) $(BUILD)/c.zig
	zig test -fllvm -flld $(ZIG_FLAGS) --dep c -Mroot=$(FILE) $(ZIG_C_MODULE) $(LIBS) -lm

# Un essai d'Internet (lib/net) : build/net-test URL...
net-test: $(LIBS)
	$(CC) $(CFLAGS) -o $(BUILD)/net-test tools/net-test.c $(LIBS) $(LDLIBS)

kobo:
	$(MAKE) -s BUILD=build/kobo CC="$(KOBO_CC)" CXX="$(KOBO_CXX)" AR="zig ar" ZIG_TARGET="-target arm-linux-musleabihf -mcpu cortex_a53" $(if $(APP),app,$(APPS:%=build/kobo/bin/%)) ctl net-test

$(BUILD)/libkobo.a: $(LIB_OBJECTS)
	$(AR) rcs $@ $^

$(BUILD)/libmbedtls.a: $(MBEDTLS_OBJECTS)
	$(AR) rcs $@ $^

$(BUILD)/c.zig: zig/c.h $(wildcard lib/*.h apps/*/*.h)
	@mkdir -p $(@D)
	zig translate-c $(ZIG_TARGET) $(ZIG_C_FLAGS) $< > $@ || { rm -f $@; exit 1; }

# Avant la règle des .c : si les deux existent, c'est le .zig qui est pris.
$(BUILD)/lib/%.o: lib/%.zig zig/root.zig zig/panic.zig $(BUILD)/c.zig
	@mkdir -p $(@D)
	zig build-obj $(ZIG_TARGET) $(ZIG_FLAGS) -femit-bin=$@ $(call ZIG_MODULES,$<)

$(BUILD)/apps/%.o: apps/%.zig zig/root.zig zig/panic.zig $(BUILD)/c.zig
	@mkdir -p $(@D)
	zig build-obj $(ZIG_TARGET) $(ZIG_FLAGS) -femit-bin=$@ $(call ZIG_MODULES,$<)

$(BUILD)/lib/%.o: lib/%.c $(wildcard lib/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c -o $@ $<

# libwebp : ses fichiers s'incluent depuis la racine de libwebp (« src/dec/… »).
$(BUILD)/$(WEBP)/%.o: $(WEBP)/%.c
	@mkdir -p $(@D)
	$(CC) -O2 -g -I$(WEBP) -c -o $@ $<

$(BUILD)/third_party/%.o: third_party/%.c
	@mkdir -p $(@D)
	$(CC) -O2 -g -c -o $@ $<

# mbedTLS (HTTPS) : sa configuration par défaut, sans nos avertissements.
$(BUILD)/mbedtls/%.o: $(MBEDTLS)/library/%.c
	@mkdir -p $(@D)
	$(CC) -O2 -I$(MBEDTLS)/include -I$(MBEDTLS)/library -c -o $@ $<

# MuPDF (les livres : EPUB, PDF…), compilé une seule fois par son propre Makefile, dans build/mupdf
# (build/kobo/mupdf pour la liseuse). Sans X11, OpenGL, curl, JavaScript ni OCR ; sans les grandes
# polices CJK et Noto (TOFU) : les polices de base (PDF) et SIL (EPUB) suffisent.
MUPDF = third_party/mupdf
MUPDF_LIBS = $(BUILD)/mupdf/libmupdf.a $(BUILD)/mupdf/libmupdf-third.a
MUPDF_OPTIONS = build=release HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no HAVE_OBJCOPY=no USE_SYSTEM_LIBS=no \
	brotli=no mujs=no extract=no barcode=no USE_CMARK_GFM=no tofu_cjk=yes \
	XCFLAGS="-DTOFU_NOTO -DFZ_ENABLE_MD=0 -DFZ_ENABLE_OFFICE=0 -DFZ_ENABLE_HYPHEN_ALL=0 -DFZ_ENABLE_OCR_OUTPUT=0 \
	-DFZ_ENABLE_ODT_OUTPUT=0 -DFZ_ENABLE_DOCX_OUTPUT=0"

$(BUILD)/mupdf/libmupdf.a:
	$(MAKE) -s -j2 -C $(MUPDF) OUT=$(abspath $(BUILD)/mupdf) CC="$(CC)" CXX="$(CXX)" AR="$(AR)" $(MUPDF_OPTIONS) libs
$(BUILD)/mupdf/libmupdf-third.a: $(BUILD)/mupdf/libmupdf.a

# L'app livres : avec MuPDF (sans les informations de débogage de MuPDF : 40 Mo → 6 Mo).
$(BUILD)/bin/livres: CFLAGS += -isystem $(MUPDF)/include
$(BUILD)/bin/livres: LDLIBS := $(MUPDF_LIBS) $(LDLIBS) -Wl,-S
$(BUILD)/bin/livres: $(MUPDF_LIBS)
