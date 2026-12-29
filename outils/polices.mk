# Les polices de Caravelle, faites sur le PC depuis DejaVu et Liberation. PYTHON et OUT sont donnés par le Makefile qui inclut ce fichier.
# La police de la page : CaravelleA, faite sur le PC par outils/police.py depuis DejaVu Sans (licence Bitstream Vera,
# modifications DejaVu dans le domaine public), 10 pixels de large sur 9 de haut ; rendue lisible (--lisible, S30),
# corrigée par la revue de S32 (--revue), à fûts de 2 colonnes et mieux espacée (--plein --rythme, S34 : la largeur
# du texte de Chrome, sonde S33). Son gras, CaravelleB (--gras, S201) : épaissi vers l'intérieur des lettres. Deux tailles de
# plus pour les titres (S43) : « grand » (14 × 12 : 15 rangées) et « très grand » (18 × 17 : 20 rangées).
# Aucune police dans le dépôt : elle est faite ici, depuis la police installée, et livrée avec sa licence.
POLICE_A ?= /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf
# RF52 : la police de Chrome (Liberation Sans, mesures d'Arial) ; seules ses avances servent, aux polices d'Horizon
POLICE_CHROME ?= /usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf
# RF56 : le texte courant d'Horizon (DejaVu Sans Condensed, fûts de 2 pixels dans les largeurs de Chrome) et le « J »
# d'Horizon (DejaVu Sans Mono, posé sur la ligne) ; même licence que DejaVu Sans
POLICE_C ?= /usr/share/fonts/truetype/dejavu/DejaVuSansCondensed.ttf
POLICE_J ?= /usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf
# RF62 : le gras d'Horizon, et celui de Chrome pour ses largeurs
POLICE_D ?= /usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf
POLICE_DG ?= /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf
POLICE_JD ?= /usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf
POLICE_CHROME_GRAS ?= /usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf
LICENCE_A ?= /usr/share/doc/fonts-dejavu-core/copyright
# RF85 : le dossier des polices Liberation (sans, avec empattements, à chasse fixe)
POLICES_CHROME ?= /usr/share/fonts/truetype/liberation
POLICES := $(OUT)/polices
.PHONY: polices
polices: outils/police.py outils/polices_lisses.py
	rm -rf "$(OUT)/polices"
	mkdir -p $(POLICES)
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 9 CaravelleA $(POLICES) --largeur 10 --lisible --revue --plein --rythme
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 9 CaravelleB $(POLICES) --largeur 10 --lisible --revue --plein --rythme --gras
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 12 CaravelleA $(POLICES) --largeur 14 --lisible --plein --rythme
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 17 CaravelleA $(POLICES) --largeur 18 --lisible --plein --rythme
# Les titres des écrans à palette (S200). Aux points deux fois plus hauts que larges (écran non entrelacé) : 14, 16 et 19 rangées, aux proportions et aux
# avances de Chrome pour 19, 24 et 30 pixels ; les 15 et 20 d'avant y étaient étirées. Aux points carrés, elles restent. CaravelleB : le vrai gras
# des cinq ; celui de graphics.library remplit la colonne qui sépare deux lettres.
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 11 CaravelleA $(POLICES) --largeur 17 --lisible --jour \
	    --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 19/17
	"$(PYTHON)" outils/police.py police "$(POLICE_C)" 14 CaravelleA $(POLICES) --largeur 24 --lisible --jour \
	    --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 1/1
	"$(PYTHON)" outils/police.py police "$(POLICE_C)" 16 CaravelleA $(POLICES) --largeur 28 --lisible --jour \
	    --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 30/28
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 11 CaravelleB $(POLICES) --largeur 17 --lisible --jour \
	    --lettre J "$(POLICE_JD)" --chasses "$(POLICE_CHROME_GRAS)" 19/17
	"$(PYTHON)" outils/police.py police "$(POLICE_D)" 14 CaravelleB $(POLICES) --largeur 24 --lisible --jour \
	    --lettre J "$(POLICE_JD)" --chasses "$(POLICE_CHROME_GRAS)" 1/1
	"$(PYTHON)" outils/police.py police "$(POLICE_D)" 16 CaravelleB $(POLICES) --largeur 28 --lisible --jour \
	    --lettre J "$(POLICE_JD)" --chasses "$(POLICE_CHROME_GRAS)" 30/28
	"$(PYTHON)" outils/police.py police "$(POLICE_D)" 13 CaravelleB $(POLICES) --largeur 14 --lisible --jour \
	    --lettre J "$(POLICE_JD)" --chasses "$(POLICE_CHROME_GRAS)" 15/14
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 17 CaravelleB $(POLICES) --lisible --jour \
	    --lettre J "$(POLICE_JD)" --chasses "$(POLICE_CHROME_GRAS)" 19/17
# CaravelleC (G3, S76) : la même DejaVu Sans à pixels carrés, pour les écrans en couleurs
# vraies (Rivage Horizon). RF52 (S144) : sur tous les écrans, texte courant en 18 rangées (RF56 : DejaVu
# Sans Condensed 16 px ; en 15 px de DejaVu Sans, des fûts d'un pixel, 73 % de l'encre de Chrome) ;
# titres « grand » 23 rangées (19 px), « très grand » 30 (25 px) ; la petite taille (RF7) en 15 (12 px) ; le titre
# (RF39) en 52 (44 px, RF53 : 45,9 à 48 pixels chez Chrome) ; l'intertitre (RF61) en 34 (29 px, les 27 à 36 pixels
# de Chrome) ; chaque caractère à sa largeur chez Chrome (--chasses,
# Liberation Sans à 16/15 de la taille).
	"$(PYTHON)" outils/police.py police "$(POLICE_C)" 16 CaravelleC $(POLICES) --lisible --rythme --serre \
	    --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 1/1
	for t in 12 19 25; do \
	    "$(PYTHON)" outils/police.py police "$(POLICE_A)" $$t CaravelleC $(POLICES) --lisible --rythme \
	        --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 16/15 || exit 1; done
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 29 CaravelleC $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 30/29
	"$(PYTHON)" outils/police.py police "$(POLICE_A)" 44 CaravelleC $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 23/22
# CaravelleD (RF62) : le vrai gras des mêmes tailles, dans les largeurs de Liberation Sans Bold, à la hauteur et à la ligne
# de base de CaravelleC : DejaVu Sans Condensed Bold pour le texte courant, DejaVu Sans Bold ailleurs ; le géant garde le
# gras décalé de l'Amiga.
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 12 CaravelleD $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_JD)" --comme $(POLICES)/CaravelleC/15 --chasses "$(POLICE_CHROME_GRAS)" 16/15
	"$(PYTHON)" outils/police.py police "$(POLICE_D)" 16 CaravelleD $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_JD)" --comme $(POLICES)/CaravelleC/18 --chasses "$(POLICE_CHROME_GRAS)" 1/1
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 18 CaravelleD $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_JD)" --comme $(POLICES)/CaravelleC/23 --chasses "$(POLICE_CHROME_GRAS)" 152/135
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 25 CaravelleD $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_JD)" --comme $(POLICES)/CaravelleC/30 --chasses "$(POLICE_CHROME_GRAS)" 16/15
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 28 CaravelleD $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_JD)" --comme $(POLICES)/CaravelleC/34 --chasses "$(POLICE_CHROME_GRAS)" 15/14
	"$(PYTHON)" outils/police.py police "$(POLICE_DG)" 42 CaravelleD $(POLICES) --lisible --rythme \
	    --lettre J "$(POLICE_JD)" --comme $(POLICES)/CaravelleC/52 --chasses "$(POLICE_CHROME_GRAS)" 23/21
# RF40 : le géant (72 pixels et plus chez Chrome), CaravelleG en 131 rangées (112 px, RF53 : 119 pixels chez Chrome) ;
# une police Amiga tient en 64 Kio : quatre parties, CaravelleG1 à G4 (caractères 32-79, 80-127, 128-191, 192-255).
# RF52 : largeurs de Chrome. tests/polices.py contrôle le « I » et le « J » de toutes ces tailles (RF56).
	for t in 112; do p=1; for r in 32-79 80-127 128-191 192-255; do \
	    "$(PYTHON)" outils/police.py police "$(POLICE_A)" $$t CaravelleG$$p $(POLICES) --lisible --rythme \
	        --lettre J "$(POLICE_J)" --chasses "$(POLICE_CHROME)" 16/15 --plage $$r || exit 1; p=$$((p + 1)); done; done
# RF85 (S159) : les lettres lissées d'Horizon, Liberation réduite (OFL.txt à côté)
	"$(PYTHON)" outils/polices_lisses.py "$(POLICES_CHROME)" $(POLICES)/lisses
