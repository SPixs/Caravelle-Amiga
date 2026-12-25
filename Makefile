# Caravelle. Sur le PC, sans rien de l'Amiga :   make test   make porter   make rendu   make polices
# Pour l'Amiga, avec m68k-amigaos-gcc :           make amiga   make paquet
OUT := build
PROG := $(OUT)/Caravelle
PYTHON ?= python3
CC_HOTE ?= cc
CC_AMIGA ?= m68k-amigaos-gcc
.PHONY: aide test porter rendu https test-https amiga paquet clean
aide:
	@echo "make test     les essais du cœur, sur le PC"
	@echo "make rendu    build/hote/rendu : une page mise en forme, sur le PC (voir outils/voir.py)"
	@echo "make porter   build/hote/porter : le plus petit programme autour du cœur (docs/PORTER.md)"
	@echo "make https    build/hote/https : une page en HTTPS ; BEARSSL=dossier de BearSSL 0.6 (https/LISEZMOI.md)"
	@echo "make polices  les polices, faites depuis DejaVu et Liberation"
	@echo "make amiga    build/Caravelle, avec m68k-amigaos-gcc"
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

# --- HTTPS : l'exemple et les essais de https/, avec un dossier de sources de BearSSL 0.6 ---
$(BEARSSL)/build/libbearssl.a:
	@test -f "$(BEARSSL)/inc/bearssl.h" || { echo "BearSSL introuvable : make https BEARSSL=dossier (voir https/LISEZMOI.md)"; exit 1; }
	$(MAKE) -C "$(BEARSSL)" lib
https: $(BEARSSL)/build/libbearssl.a
	mkdir -p $(OUT)/hote
	$(CC_HOTE) -std=c99 -O2 -g -Wall -Wextra -DSIGMEMO_HOST -Icore -Ihttps -I"$(BEARSSL)/inc" -o $(OUT)/hote/https https/https.c https/ecfast.c https/sigmemo.c core/url.c $<
test-https: $(BEARSSL)/build/libbearssl.a
	mkdir -p $(OUT)/hote
	"$(PYTHON)" https/test_ecfast.py $(OUT)/hote/vecteurs --per 20 --bearssl "$(BEARSSL)"

# --- Pour l'Amiga : 68020 sans coprocesseur, AmigaOS 3.0 ---
CFLAGS := -m68020 -mnobitfield -noixemul -std=gnu99 -Os -Wall -Wno-pointer-sign -finput-charset=UTF-8 -fexec-charset=ISO-8859-1 $(PLUS)
CFLAGS_COEUR := $(subst -Os,-O2,$(CFLAGS))
INCLUDES := -Iinclude -Iinclude/rivage -Icore -I$(OUT)/include -Ikit
OBJETS := $(patsubst src/%.c,$(OUT)/%.o,$(wildcard src/*.c)) $(patsubst core/%.c,$(OUT)/core/%.o,$(COEUR))
TEXTES := $(OUT)/include/textes.h
$(TEXTES): textes.json
	mkdir -p $(OUT)/include
	"$(PYTHON)" kit/catalogue.py textes.json --entete $@ --catalogues $(OUT)/Catalogs
$(OUT)/include/alize.h: outils/alize.py
	mkdir -p $(OUT)/include
	"$(PYTHON)" $< $@
$(OUT)/include/icones_cadre.h: outils/icones_cadre.py
	mkdir -p $(OUT)/include
	"$(PYTHON)" $< $@

$(OUT)/cadre.o: $(OUT)/include/icones_cadre.h
$(OUT)/vue.o: $(OUT)/include/alize.h
$(OUT)/%.o: src/%.c Makefile $(TEXTES)
	mkdir -p $(OUT)
	$(CC_AMIGA) $(CFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@
$(OUT)/core/%.o: core/%.c Makefile
	mkdir -p $(OUT)/core
	$(CC_AMIGA) $(CFLAGS_COEUR) $(INCLUDES) -MMD -MP -c $< -o $@
$(PROG): $(OBJETS)
	$(CC_AMIGA) $(CFLAGS) -o $@ $^ -lm kit/calls.s
amiga: $(PROG)

PAQUET := $(OUT)/paquet/Caravelle
paquet: $(PROG) polices
	rm -rf $(OUT)/paquet
	mkdir -p $(PAQUET)/Fonts
	cp app.json $(PROG) ressources/Caravelle.ancres ressources/VP8.licence LICENSE $(PAQUET)/
	cp -r $(OUT)/Catalogs $(PAQUET)/
	cp -r $(POLICES)/* $(PAQUET)/Fonts/
	for p in A C D G; do cp "$(LICENCE_A)" $(PAQUET)/Fonts/Caravelle$$p.licence; done
	"$(PYTHON)" kit/icone.py --tool --image assets/icone.png --selection assets/icone-selection.png --stack 16384 -o $(PAQUET)/Caravelle.info

clean:
	rm -rf $(OUT)

-include $(wildcard $(OUT)/*.d $(OUT)/core/*.d)
