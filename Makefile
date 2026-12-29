# Caravelle. Sur le PC, sans rien de l'Amiga :   make test   make porter   make rendu   make polices
# Pour l'Amiga, avec m68k-amigaos-gcc :           make amiga   make paquet
.DELETE_ON_ERROR:
OUT := build
PROG := $(OUT)/Caravelle
PYTHON ?= python3
CC_HOTE ?= cc
CC_AMIGA ?= m68k-amigaos-gcc
.PHONY: aide test test-scripts test-doubles test-tas test-fenetre test-plans porter rendu scripts https test-https amiga paquet clean
aide:
	@echo "make test     les essais du cœur, sur le PC"
	@echo "make test-scripts  des pages à scripts, exécutées et comparées à ce que montre Chrome"
	@echo "make rendu    build/hote/rendu : une page mise en forme, sur le PC (voir outils/voir.py)"
	@echo "make scripts  build/hote/scripts : les scripts d'une page exécutés, sur le PC"
	@echo "make porter   build/hote/porter : le plus petit programme autour du cœur (docs/PORTER.md)"
	@echo "make https    build/hote/https : une page en HTTPS ; BEARSSL=dossier de BearSSL 0.6 (https/LISEZMOI.md)"
	@echo "make polices  les polices, faites depuis DejaVu et Liberation"
	@echo "make amiga    build/Caravelle et build/Caravelle.js, avec m68k-amigaos-gcc"
	@echo "make paquet   build/paquet/Caravelle/ : le tiroir à copier sur l'Amiga"

include outils/polices.mk

# --- Sur le PC ---
COEUR := $(wildcard core/*.c)
ENTETES := $(wildcard core/*.h core/*.inc)
OPTIONS_HOTE := -std=c99 -O1 -g -Wall -Wextra -Icore
$(POLICES)/lisses/OFL.txt: outils/polices_lisses.py
	mkdir -p $(POLICES)/lisses
	"$(PYTHON)" outils/polices_lisses.py "$(POLICES_CHROME)" $(POLICES)/lisses
test: $(POLICES)/lisses/OFL.txt
	mkdir -p $(OUT)/hote
	$(CC_HOTE) $(OPTIONS_HOTE) -fsanitize=address,undefined -fno-omit-frame-pointer -o $(OUT)/hote/test_coeur tests/coeur/test_coeur.c $(COEUR)
	$(OUT)/hote/test_coeur
# L'exemple de docs/PORTER.md : le cœur seul, sans rien de l'Amiga ni du PC.
porter: $(OUT)/hote/porter
$(OUT)/hote/porter: outils/porter.c $(COEUR) $(ENTETES)
	mkdir -p $(OUT)/hote
	$(CC_HOTE) $(OPTIONS_HOTE) -o $@ outils/porter.c $(COEUR)
rendu: $(OUT)/hote/rendu
$(OUT)/hote/rendu: outils/rendu.c outils/police_fichier.c outils/police_fichier.h $(COEUR) $(ENTETES)
	mkdir -p $(OUT)/hote
	$(CC_HOTE) $(OPTIONS_HOTE) -Ioutils -o $@ outils/rendu.c outils/police_fichier.c $(COEUR)

# --- Les scripts des pages, sur le PC : QuickJS (js/quickjs), son DOM (js/dom.js) et la mise en page du cœur ---
QUICKJS := quickjs libregexp libunicode cutils dtoa
VERSION_QUICKJS := $(shell cat js/quickjs/VERSION)
$(OUT)/js/dom.inc: js/dom.js js/entites.txt outils/dom_inclus.py outils/dom_compile.c $(patsubst %,$(OUT)/hote/js/qjs-%.o,$(QUICKJS))
	mkdir -p $(OUT)/js
	"$(PYTHON)" outils/dom_inclus.py js/dom.js js/entites.txt > $(OUT)/js/dom_texte.inc
	$(CC_HOTE) -std=gnu99 -O1 -isystem js/quickjs -I$(OUT)/js -o $(OUT)/hote/dom_compile outils/dom_compile.c $(filter %.o,$^) -lm -lpthread
	$(OUT)/hote/dom_compile > $@
$(OUT)/hote/js/qjs-%.o: js/quickjs/%.c js/quickjs/quickjs.h
	mkdir -p $(OUT)/hote/js
	$(CC_HOTE) -std=gnu11 -O2 -fwrapv -fno-strict-aliasing -w -D_GNU_SOURCE -DCONFIG_VERSION='"$(VERSION_QUICKJS)"' -c -o $@ $<
scripts: $(OUT)/hote/scripts
$(OUT)/hote/scripts: outils/scripts.c js/hote.c js/hote.h js/places.c js/places.h js/tas.c js/tas.h $(OUT)/js/dom.inc $(patsubst %,$(OUT)/hote/js/qjs-%.o,$(QUICKJS)) $(COEUR) $(ENTETES)
	$(CC_HOTE) -std=gnu99 -O1 -g -Wall -Wextra -Wno-unused-parameter -DHOTE_TAS -Icore -Ijs -I$(OUT)/js -isystem js/quickjs -o $@ $(filter %.c %.o,$^) -lm -lpthread
test-scripts: $(OUT)/hote/scripts $(OUT)/hote/rendu $(POLICES)/lisses/OFL.txt
	"$(PYTHON)" tests/scripts.py
# Les nombres à virgule de Caravelle.js (js/doubles.c) contre le processeur du PC
test-doubles:
	mkdir -p $(OUT)/hote
	$(CC_HOTE) -std=gnu99 -O2 -Wall -Wextra -o $(OUT)/hote/doubles tests/doubles.c -lm
	$(OUT)/hote/doubles

# La mémoire de Caravelle.js (js/tas.c) : des demandes au hasard, une mémoire qui refuse ou en miettes
test-tas:
	mkdir -p $(OUT)/hote
	$(CC_HOTE) -std=gnu99 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $(OUT)/hote/tas tests/tas.c
	$(OUT)/hote/tas
# Les images rangées en plans de bits pour l'écran AGA (src/plans.c) : des pixels au hasard, rangés puis relus
test-plans:
	mkdir -p $(OUT)/hote
	$(CC_HOTE) $(OPTIONS_HOTE) -Iinclude -fsanitize=address,undefined -o $(OUT)/hote/plans tests/plans.c src/plans.c
	$(OUT)/hote/plans
# L'analyseur de QuickJS lit un script par une petite fenêtre (JS_EvalSource) : le même code que d'un trait, sur des scripts tirés au hasard
test-fenetre: $(patsubst %,$(OUT)/hote/js/qjs-%.o,$(QUICKJS))
	$(CC_HOTE) -std=gnu99 -O1 -g -Wall -Wextra -Wno-unused-parameter -isystem js/quickjs -o $(OUT)/hote/fenetre tests/fenetre.c $^ -lm -lpthread
	$(OUT)/hote/fenetre 2000

# --- HTTPS : l'exemple et les essais de https/, avec un dossier de sources de BearSSL 0.6 ---
$(BEARSSL)/build/libbearssl.a:
	@test -f "$(BEARSSL)/inc/bearssl.h" || { echo "BearSSL introuvable : make https BEARSSL=dossier (voir https/LISEZMOI.md)"; exit 1; }
	$(MAKE) -C "$(BEARSSL)" lib
https: $(BEARSSL)/build/libbearssl.a
	mkdir -p $(OUT)/hote
	$(CC_HOTE) -std=c99 -O2 -g -Wall -Wextra -DSIGMEMO_HOST -Icore -Ihttps -I"$(BEARSSL)/inc" $(if $(GCMFAST),-DGCMFAST) \
	    -o $(OUT)/hote/https https/https.c https/ecfast.c https/fast25519.c https/fastrsa.c https/gcmfast.c https/sigmemo.c core/url.c $<
test-https: $(BEARSSL)/build/libbearssl.a
	mkdir -p $(OUT)/hote
	"$(PYTHON)" https/test_ecfast.py $(OUT)/hote/vecteurs --per 20 --bearssl "$(BEARSSL)"
	"$(PYTHON)" https/test_fastrsa.py $(OUT)/hote/vecteurs-rsa --bearssl "$(BEARSSL)"
	$(CC_HOTE) -O2 -g -Wall -Wextra -fsanitize=address,undefined -Ihttps -I"$(BEARSSL)/inc" -o $(OUT)/hote/test_fast25519 https/test_fast25519.c https/fast25519.c https/ecfast.c $<
	$(OUT)/hote/test_fast25519
	$(CC_HOTE) -O2 -g -Wall -Wextra -fsanitize=address,undefined -Ihttps -I"$(BEARSSL)/inc" -o $(OUT)/hote/test_gcmfast https/test_gcmfast.c https/gcmfast.c $<
	$(OUT)/hote/test_gcmfast

# --- Pour l'Amiga : 68020 sans coprocesseur, AmigaOS 3.0. -mregparm : les paramètres en registres ; ce qu'un assembleur ou le système lit sur la pile se déclare __stdargs ---
CFLAGS := -m68020 -mnobitfield -mregparm -noixemul -std=gnu99 -Os -Wall -Wno-pointer-sign -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 $(PLUS)
CFLAGS_COEUR := $(subst -Os,-O2,$(CFLAGS))
# Le contrat de la fenêtre de Rivage Horizon, dont les fonctions sont dans un autre programme : le même en-tête, elles sur la pile (voir -mregparm).
CONTRAT := $(OUT)/include/rivage_ui_horizon.h
INCLUDES := -I$(OUT)/include -Iinclude -Iinclude/rivage -Icore -Ikit
OBJETS := $(patsubst src/%.c,$(OUT)/%.o,$(wildcard src/*.c)) $(patsubst core/%.c,$(OUT)/core/%.o,$(COEUR))
TEXTES := $(OUT)/include/textes.h
$(TEXTES): textes.json
	mkdir -p $(OUT)/include
	"$(PYTHON)" kit/catalogue.py textes.json --entete $@ --catalogues $(OUT)/Catalogs
$(CONTRAT): include/rivage/rivage_ui_horizon.h outils/contrat_pile.py
	mkdir -p $(OUT)/include
	"$(PYTHON)" outils/contrat_pile.py $< > $@

$(OUT)/include/alize.h: outils/alize.py
	mkdir -p $(OUT)/include
	"$(PYTHON)" $< $@
$(OUT)/include/icones_cadre.h: outils/icones_cadre.py
	mkdir -p $(OUT)/include
	"$(PYTHON)" $< $@

$(OUT)/cadre.o: $(OUT)/include/icones_cadre.h
$(OUT)/vue.o: $(OUT)/include/alize.h
$(OUT)/%.o: src/%.c Makefile $(TEXTES) $(CONTRAT)
	mkdir -p $(OUT)
	$(CC_AMIGA) $(CFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@
$(OUT)/core/%.o: core/%.c Makefile
	mkdir -p $(OUT)/core
	$(CC_AMIGA) $(CFLAGS_COEUR) $(INCLUDES) -MMD -MP -c $< -o $@
$(PROG): $(OBJETS)
	$(CC_AMIGA) $(CFLAGS) -o $@ $^ -lm kit/calls.s
# Caravelle.js : le programme des scripts. QuickJS compte sur -fwrapv ; sans -fno-strict-aliasing, gcc pour 68k perd l'indice d'un texte parcouru.
SCRIPTS := $(OUT)/Caravelle.js
# La bibliothèque mathématique livrée avec le compilateur, avant celle du système (voir js/doubles.c)
MATHS = $(dir $(shell command -v "$(CC_AMIGA)"))../m68k-amigaos/lib/libm020/libm.a
OBJETS_JS := $(patsubst js/%.c,$(OUT)/js/%.o,$(wildcard js/*.c)) $(OUT)/depot_lecture.o $(patsubst %,$(OUT)/js/qjs-%.o,$(QUICKJS))
# Le cœur en archive : seuls les fichiers qui servent entrent (ni images, ni moteur en flux)
$(OUT)/js/coeur.a: $(patsubst core/%.c,$(OUT)/core/%.o,$(COEUR))
	mkdir -p $(OUT)/js
	rm -f $@
	$(patsubst %gcc,%ar,$(CC_AMIGA)) rcs $@ $^
$(OUT)/js/hote.o: $(OUT)/js/dom.inc
$(OUT)/js/%.o: js/%.c Makefile $(TEXTES)
	mkdir -p $(OUT)/js
	$(CC_AMIGA) $(CFLAGS_COEUR) -DHOTE_TAS $(INCLUDES) -Ijs -I$(OUT)/js -isystem js/quickjs -MMD -MP -c $< -o $@
$(OUT)/js/qjs-%.o: js/quickjs/%.c Makefile
	mkdir -p $(OUT)/js
	$(CC_AMIGA) -m68020 -mnobitfield -mregparm -noixemul -std=gnu11 -O2 -fwrapv -fno-strict-aliasing -fomit-frame-pointer -D_GNU_SOURCE \
	    -DCONFIG_VERSION='"$(VERSION_QUICKJS)"' -w -fpermissive -Wno-incompatible-pointer-types -c $< -o $@
$(SCRIPTS): $(OBJETS_JS) $(OUT)/js/coeur.a
	$(CC_AMIGA) $(CFLAGS) -s -o $@ $^ "$(MATHS)" -lm
amiga: $(PROG) $(SCRIPTS)

PAQUET := $(OUT)/paquet/Caravelle
paquet: $(PROG) $(SCRIPTS) polices
	rm -rf $(OUT)/paquet
	mkdir -p $(PAQUET)/Fonts
	cp app.json $(PROG) $(SCRIPTS) ressources/Caravelle.ancres ressources/VP8.licence ressources/Brotli.licence LICENSE $(PAQUET)/
	cp js/quickjs/LICENSE $(PAQUET)/QuickJS.licence
	cp -r $(OUT)/Catalogs $(PAQUET)/
	cp -r $(POLICES)/* $(PAQUET)/Fonts/
	for p in A B C D G; do cp "$(LICENCE_A)" $(PAQUET)/Fonts/Caravelle$$p.licence; done
	"$(PYTHON)" kit/icone.py --tool --image assets/icone.png --selection assets/icone-selection.png --stack 16384 -o $(PAQUET)/Caravelle.info

clean:
	rm -rf $(OUT)

-include $(wildcard $(OUT)/*.d $(OUT)/core/*.d $(OUT)/js/*.d)
