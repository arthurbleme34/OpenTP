# Rétro-ingénierie de MAIN.EXE

> **À LIRE EN PREMIER — lot de 50 fonctions (analyse parallèle).**
> Six rapports détaillés dans `findings/` : `visiteurs.md`, `attractions.md`, `boutiques.md`,
> `economie.md`, `personnel.md`, `carte.md`. Ils priment sur la suite de ce fichier là où ils
> le contredisent. Chaque règle y est marquée établie ou hypothèse ; chaque rapport finit par
> une liste « À implémenter » et des « Questions ouvertes ».
>
> **Corrections aux notes ci-dessous :**
> - **Temps** : un mois = **1 000** unités d'horloge, une année = 12 000 (rapport économie) ;
>   table des jours à 0xB7E06 (à confirmer : 12 valeurs de 32 à 35).
> - **0x7401C n'est pas la simulation** : c'est l'écran de fin d'année.
> - Le décompilé lit parfois le pointeur du parc 0xD3818 comme un tableau de u16 :
>   « +0x41 » y désigne en réalité **l'octet +0x82 = nombre d'attractions construites**.
> - **0x4C9DD et la table 0xB537A sont les INTRUS** (voyous, voleurs ; classe d'objet 0x1A),
>   pas le personnel. **Le personnel = classe d'objet 8**, aiguillage 0x21D61 / 0x21D80,
>   9 types décrits dans 0xD35C0 (copie de 0xB3C18) avec leurs salaires.
> - Dans un objet du monde : **+0x04 = classe** (10 = boutique, 8 = personnel, 4 = attraction…),
>   **+0x0C = état**.
> - États 76 / 78 / 24 = **toilettes** ; états 40 à 72 = contournement d'obstacle et chute.
> - **0xCCA70** = 20 fiches de **décors et équipements** (arbres, toilettes, fontaine) :
>   +0x31 durée de base, +0x32 file maximale, +0x33 places simultanées.
> - **0x6EE22** = simulation des 25 parcs concurrents. Les actions du joueur passent par
>   l'outil 0xD6670 → commande de 6 octets → exécuteur 0x2CCF8 (36 codes).
> - **Empreinte des attractions** : 22 cases ; décalages en +0x34, **tuiles de sol en +0x60**
>   (et non +0x5C — corrigé dans le code).
> - **Boutiques** : coût de construction en **+0x49** (vérifié : Coffee Shop 1 000,
>   Salle d'arcade 40 000) ; empreinte de 3, 6 ou 9 cases ; 0xD3C04 = quantités des
>   **stocks** (6 produits par type de boutique, 50 au départ), pas le personnel.
> - Coût d'une construction : engagé à la pose, débité à la fin du chantier (premier client
>   ou 1 000 unités d'horloge) ; démolir avant = remboursement total.
>
> **Prochaines implémentations (dans l'ordre)** : horloge et calendrier ; arrivée en bus,
> création des visiteurs et affluence ; départ en bus ; cycle complet des attractions
> (embarquement, tour, débarquement, usure, pannes, nausée) ; boutiques réelles (empreinte,
> coût, stocks, jeux, assaisonnement) ; toilettes et saleté ; personnel (mécanicien,
> nettoyeur, artistes, garde) et intrus ; pose de l'entrée, de la sortie et de la file par
> le joueur ; économie mensuelle, banque, prêts, bourse, recherche, fin d'année.

Objectif : retrouver les **règles exactes** du jeu (formules, constantes, comportements)
et les réécrire dans notre propre code. On ne recopie pas le code d'EA dans le projet :
ces notes décrivent *ce que fait* le jeu, le code d'OpenThemePark est écrit à partir d'elles.

## Binaire

- Watcom C/C++32 (1993), extender DOS/4GW, format LE. Frames `ebp` classiques sur
  la plupart des fonctions ; appels « registres » Watcom (EAX, EDX, EBX, ECX).
- 3 objets après chargement (`le_load.py`) :

| objet | base | taille | contenu |
|---|---|---|---|
| obj1 | 0x00010000 | 0x84DEB | code |
| obj2 | 0x000A0000 | 0x110 | données |
| obj3 | 0x000B0000 | 0x32340 | données + BSS |

- Point d'entrée : 0x7E2CC (obj1 + 0x6E2CC). 19 746 relocations (toutes 32 bits).
- Pas de tables de saut : les `switch` sont des suites de `cmp`/`jne`.

## Chargement des fichiers

Table de descripteurs de 0x4F octets dans obj3 (0xB0Bxx…) : nom du fichier
(`data/mspr-0.dat`…) + pointeurs début/fin vers une variable globale.
Globales identifiées **par leur usage dans le code** :

| adresse | contenu | indice |
|---|---|---|
| 0xD3B7C / 0xD3B74 | début / fin de MELE (éléments, 10 o.) | boucle pas 10, doublement des champs +2/+4 (x, y) en haute résolution |
| 0xD3B80 / 0xD3B50 | début / fin de MFRA (frames, 8 o.) | boucle pas 8, doublement des octets +2/+3 (l, h) |

(La lecture « pointeur juste avant le nom » est décalée d'une entrée : se fier à l'usage.)

## Structures repérées (à confirmer)

| adresse | taille d'un élément | usages | hypothèse |
|---|---|---|---|
| 0xCCED0 | ? | 87 | pool d'objets du jeu, adressé par décalage u16 (champ +0x16 d'un autre objet) |
| 0xD3B00 | 546 (0x222) | 198 | enregistrement par parc / joueur |
| 0xCF1E0 | 592 (0x250) | ~80 | autre tableau par parc / joueur |
| 0xD3B10 (pointeur) | 200 (0xC8) | 351 | tableau alloué dynamiquement (carte ?) |
| 0xD35E2 | 54 (0x36) | ~80 | ? |
| 0xCCA70 | 56 (0x38) | ~40 | ? |
| 0xD3818 | 29 (0x1D) | ~55 | ? |
| 0xD3C84 | 107 (0x6B) | ~50 | ? |
| 0xCE9DA | 13 | ~50 | ? |

Objet du pool 0xCCED0 :
- `+0x0C` (u8) : type d'objet. Valeurs testées le plus souvent : 6, 0x0C, 8, 0x0A, 4, 5, 2.
- `+0x16` (u16) : décalage vers un objet lié dans le pool.
- `+0x22` (u16) : numéro d'animation (comparé à 219 = une série de marche de visiteur).
- `+0x4B` (u8) : drapeau 0/1.

## Ghidra

`./run_ghidra.sh` (Ghidra 12.2 via `brew install ghidra`) : 1 134 fonctions décompilées
sans échec, dans `out/decompiled.c` (reste local, dérivé du code d'EA). Quelques
« fonctions » au-delà de 0xB0000 sont des faux positifs dans les données.

## Objets du jeu

- Pool à **0xCCED0**, objets de **200 octets**, référencés par décalage u16.
- Tableau alloué dynamiquement pointé par **0xD3B10**, éléments de 200 octets, indexé par
  la sélection courante (`0xD6678`) : la fiche affichée dans le panneau d'info.

## Table des attractions et boutiques — 0xB179A

29 enregistrements de 200 octets (`tables.py` les affiche). Champs dont le rôle est établi
par le code (fonction d'achat **0x7376C**) :

| décalage | type | rôle |
|---|---|---|
| +0 | u32 | **coût de construction** (retiré de la caisse du parc, ajouté au total dépensé) |
| +4 | u16 | ajouté à un compteur du parc à l'achat |
| +6 | u8 | entre dans une moyenne du parc |
| +7 | u8 | ajouté à un total du parc |
| +10 | u16 | entre dans une moyenne du parc ; avec +6 : `(+10 × +6) >> 14` donne un indice 0..9 d'adjectif affiché dans le panneau d'info |
| +12 | u16 | entre dans une moyenne du parc |
| +22 | u16 | entre dans une moyenne du parc |
| +29 | u16 | **animation** (MSTA) de l'objet |
| +31 | u8 | 0..24, doublons pour 9/18 et 19/20/26/27/28 : type ou nom ? |

Coûts : 45000, 4000, 42500, 26000, 8000, 20000, 57500, 5000, 20000, 10000, 40000, 50000,
33000, 5000, 2000, 39978, 25000, 5000, 1000, 3000, 34000, 17000, 27000, 10000, 37000,
29000, 12000, 15000, 5000.

Les enregistrements 22 à 25 ont `+10 = 0`, `+14 = 30` et une 2ᵉ animation en +26
(393, 394, 400, 410) : probablement les attractions à **circuit** (« BUY TRACK »).

## Fiche de parc — tableau à 0xCF1E0, 592 octets par parc

Indexé par le u16 en +2 de la structure « joueur ». Champs mis à jour à l'achat :
+0x82 nombre d'attractions, +0x8A total, +0x8E total, +0x90 moyenne, +0x92/0x93/0x95/0x97
moyennes glissantes des caractéristiques ci-dessus, +0x9B décroît à chaque achat.

## Structure « joueur » (paramètre des fonctions d'achat)

+2 (u16) numéro de parc, **+10 (i32) argent**, +0x1A (u8) niveau (sert d'indice 0..4 dans
la table à 6 niveaux), +0x37 (i32) total dépensé en constructions, +99+n : mois
d'achat de l'attraction n (`horloge 0xD3AFC / 12000`, donc **12 000 ticks par mois**).

## Table à 6 niveaux — 0xBDD92, 39 octets

Coûts 15 000 → 60 000, chaque champ décliné en 5 valeurs (indice = niveau du joueur).
Même traitement que l'achat d'attraction (fonction 0x73969) : peut-être les améliorations
ou les boutiques. À confirmer.

## Textes (LANG0-0.DAT)

En-tête de 27 `u16` (tailles des groupes), puis chaînes. Noms : 18–30 attractions
(MERRY-GO-ROUND… TREE HOUSE), 31–35 boutiques (SALTY DOG, POKEY COLA, MR. WHIPPY ICES,
BIG TIME FRIES, BIG TIME BURGER), 36–51 décors et allées, 52–57 personnel,
90–97 types de visiteurs, 98–102 autres attractions. Il reste à trouver comment le code
associe un enregistrement de la table à son nom.

## Carte du programme (depuis le point d'entrée)

Hypothèses de rôle, déduites de la taille, des appels et des données touchées.
À confirmer fonction par fonction ; les noms seront reportés dans le projet Ghidra.

```
0x7E2CC  entry (thunk) -> 0x7E346 démarrage Watcom -> 0x87274
  0x10010  main
    0x104A3  initialisation (chargement des fichiers, son, vidéo)
    0x108B1  arrêt / nettoyage
    0x11C45  session de jeu
      0x12452  préparation d'une partie (nouveau parc / chargement)
      0x21681  menus / écrans hors partie ?
      0x12B1F  BOUCLE DE JEU (une itération par image)
        0x7401C  SIMULATION (49 Ko, ~440 fonctions atteignables)
          0x3A8EF  utilise la table des attractions et le pool d'objets
          0x7C36D, 0x729D8, 0x76FA3, 0x55507, 0x51111 : gros sous-systèmes à identifier
          0x6E7E6  lit la table des attractions
        0x44EA5  RENDU de la vue du parc (31 Ko)
        0x6EE22  ACTIONS DU JOUEUR / construction (appelle l'achat 0x7376C)
        0x49B5B  entrées (clavier / souris) ?
        0x53F13  panneaux d'interface (lit la table des attractions)
```

Le hasard passe par 0x7F0B0 / 0x7F1A0 (à confirmer : générateur pseudo-aléatoire).

## Objets du monde (« things ») — tableau pointé par 0xD3B10

Enregistrements de **200 octets**. La sélection courante est l'indice `0xD6678`.
La fiche d'info (fonction 0x3854C) affiche des pages différentes selon `0xD6652`,
ce qui révèle les champs :

| champ | type | rôle (établi par l'affichage) |
|---|---|---|
| +0x0C | u8 | type d'objet (0x1C = un type particulier de bâtiment, cf. page 0x42) |
| +0x12 | u8 | **direction** 0..3 (animation = base + direction) |
| +0x14 | i16 | valeur affichée (page 0x16, 0x23) |
| +0x16 | u16 | indice/décalage vers l'enregistrement détaillé dans un pool selon le type |
| +0x26, +0x3C | u16 | valeurs affichées (page 0x14 : visiteur ?) |
| +0x3E | i16 | horodatage (affiché : horloge − valeur) |
| +0x54 | i16 | note comparée à des seuils autour de deux références globales (0xD3818[0], [1]) : +1000/+500/+200/0/−50… → libellé |
| +0x59 | u8 | sous-type ; indexe la table de 54 octets à **0xD35C0/0xD35EC** et les noms (0xD7BD0 + 0x168 + 4×n) |
| +0x5B | u32 | date de construction (âge = horloge − valeur ; < 12 000 = moins d'un mois) |
| +0x81, +0x6F, +0x9A, +0x42, +0x2A, +0x34 | | valeurs affichées (à nommer) |

Pools détaillés :
- **0xCCED0** : une fiche de 200 octets **par type d'attraction** (indexée en parallèle de
  la table 0xB179A ; environ 44 places jusqu'à 0xCF1E0). Commence par un **nom**,
  +0xA2 (u32, recettes ?), +0xA6 (i16), +0xA9 (u8 0..99 → 10 adjectifs), +0xC6 (u8 « x.y »).
- **0xD3C62** (attractions/boutiques ?) : +0x69 (u8 → adjectif).
- **0xCCA70** : enregistrements de 56 octets (page 0x60 ; personnel ?).

Tables de textes : pointeurs à 0xD7B78, 0xD7B7C (adjectifs, 10 niveaux), 0xD7BD0.

## Visiteurs — établi

- Les visiteurs sont des **objets du monde** (fiches de 200 octets du tableau 0xD3B10).
- **+0x59 = type de visiteur, 0 à 7** (les 8 noms LANG 90–97 : homme blond, femme en vert,
  jeune garçon, fille en robe rouge, homme branché, grosse dame, garçon en jean,
  fille aux cheveux longs).
- **+0x0A = frame d'animation courante**, +0x12 = direction 0..3.
- **Table 0xB49F4** : 8 lignes × 18 animations (u16). Emplacement 0 = marche
  (animation = base + direction). Bases de marche : 0, 18, 36, 54, 219, 237, 255, 273.
  Emplacements 11 (251), 12 (328) et 14 (16) sont communs à tous les types.
  Le rôle des autres emplacements est à établir en suivant le code qui les utilise :
  +2 (empl. 1), +4 (2), +6 (3), +8 (4), +0xA (5), +0xC (6), +0x12 (9), +0x16 (11),
  +0x18 (12), +0x1A (13), +0x1C (14), +0x1E (15), +0x20 (16), +0x22 (17).
- **Code de comportement des visiteurs** : ~30 fonctions entre 0x223C1 et 0x28700
  qui lisent cette table ; `0x22E22` (30 Ko, teste les types d'objet 2/4/6/8) est le
  candidat principal. À suivre : 0x243DD (10 Ko), 0x2789A (9 Ko), 0x26BDE (8 Ko).
- **0x398DF** : 40 « acteurs » de 15 octets à 0xCC818 (foule hors du parc ou vue
  rapprochée ?), mêmes animations de visiteurs.

### Aiguillage des états des visiteurs — 0x21681

L'état (+0x0C) est cherché (`repnz scas`) dans une liste de 37 valeurs à 0x21723 ;
la position donne l'entrée de la table de saut 0x21747. Correspondance :

| état | fonction | rôle (établi ou supposé) |
|---|---|---|
| 2 | 0x2223B | arrive depuis le bord de carte jusqu'à une allée → 8 |
| 4 | 0x223C1 | **entre dans le parc** (paie l'entrée) |
| 6 | 0x2293A | égaré : recherche d'allée (0x349EB), demi-tour |
| **8** | **0x22E22** | **se promène** |
| 10 | 0x243DD | |
| 12 | 0x24DFE | attend devant un objet (abandon après 6000) |
| 14 | 0x24F41 | (sur une attraction ?) |
| 16 | 0x24F82 | (sort d'une attraction ?) |
| 18 | 0x254D2 | |
| 20 | 0x25E1B | va dans une boutique |
| 22 | 0x2634B | |
| 24 | 0x2641F | |
| 26 | 0x273C8 | **pause d'humeur** (32 ticks) |
| 30 | 0x266D7 | sort par le portail |
| 32 | 0x2276C | |
| 34 | 0x2698E | |
| 40/42/44/46/50/68/70/72 | 0x64F03, 0x65820, 0x6521B, 0x65A20, 0x665AE | (personnel / animations spéciales ?) |
| 52 | 0x24D4B | |
| 54 | 0x258D9 | |
| 56 | 0x25FE7 | |
| 58 | 0x260F4 | |
| 60 | 0x27494 | pause forcée |
| 62 | 0x25339 | **vomit** jusqu'à la fin de l'animation, puis 8 |
| 64 | 0x22BA6 | se dirige vers la sortie |
| 66 | 0x253BD | |
| 74 | 0x272DE | |
| 76 | 0x275F3 | **entre dans une file** |
| 78 | 0x2775A | **dans la file** |

Drapeau de frame MFRA (octet +5, bit 0) = **fin d'animation**.

### Lot 1 — règles établies

- **Entrée (état 4)** : à l'arrivée au portail, un tirage dépend de l'affluence (0x6804A comparé
  au réglage du parc +0x47) : le visiteur attend 10 pas, ou repart **avec −250 de bonheur**.
  En entrant : visiteurs dans le parc +1, total +1, dernière activité = maintenant,
  séjour = 0, **argent −= prix d'entrée (fiche du parc +0x1D)**, sans descendre sous 0 ;
  le prix est ajouté aux recettes.
- **Pause (état 26)** : dure **32 ticks** ; ensuite le délai +0x8B repart à **48** (décompté à
  chaque case) ; l'état et la direction sauvegardés sont restaurés.
- **Entrée en file (état 76)** : arrivé au centre de l'entrée → état 78 ; temps d'attente =
  octet +0x31 de l'attraction + (nourriture + boisson) × 4 ; compteur de la file +1.
- **Attente (état 12)** : toutes les 24 ticks ; abandon (état 52) si l'objet ferme ou après 6000.
- **Après un tour d'attraction (état 16, dans 0x672A5)** : bonheur += hasard(32) + excitation/2 ;
  **boisson et nourriture −= ((6 − intensité) × 16 + excitation) / 64** ; dernière activité = maintenant.
  (excitation = note 0..99 de l'attraction, octet +0xA9 de sa fiche 0xCCED0 ; intensité = +0xB8.)
- **Pendant un tour (état 14)**, toutes les 8 cases : bonheur += facteur du parc × excitation / 256
  + (6 − octet +0x13 de l'attraction) × 2.
- **En marchant (0x672A5)** : humeur contagieuse avec les visiteurs de la même case (selon qu'ils
  sont au-dessus/au-dessous des seuils du parc ± 250/150) ; **case sale** (drapeaux & 7) :
  bonheur −= inactivité/512 + facteur du parc/32, **nausée +1**.

### Lot 2 — règles établies

- **Fiche du parc, valeurs de départ (0x1A2CA)** : **seuil « content » = 200**, **seuil
  « mécontent » = −100** (le bonheur +0x54 est une échelle centrée sur 0 ; très mécontent
  sous −250), **prix d'entrée = 50** (+0x1D), argent du joueur = valeur choisie à la création
  de la partie (0xD6718). Fiches du joueur sélectionnées par numéro : 0xD443C + n×0x6C2,
  0xD3B00 + n×0x222 (argent en +10), 0xCF1E0 + n×0x250 (parc).
- **Le bus (0x6160D)** : les visiteurs arrivent en bus ; toutes les 4 ticks il dépose un
  passager (liste chaînée +0x47) au centre de l'arrêt (case +0x49), tourné à gauche ou à
  droite au hasard, état 2. Vide : état 0x18 pendant 100 ticks.
- **Transaction d'achat (0x68616)** : argent −= prix (+0x4F) ; **nourriture += +0x56,
  boisson += +0x57** de la boutique (quantités réglables) ; bonheur += ces deux valeurs ;
  minuteur de nausée = 2 + hasard(10). Selon le produit, l'assaisonnement agit sur la soif
  (réglage +0x5F / 2) et le bonheur ±((2 − n) × 32 + 8 − hasard(16)).
- **Pickpocket (dans 0x4C9DD)** : vole un quart de l'argent d'un visiteur (son 47) ; la victime
  prend la posture « très mécontent » et perd 100 + hasard(64) de bonheur.
- Création des visiteurs : pas d'écriture directe des champs ; probablement une copie de
  modèle. À chercher depuis la fonction qui remplit le bus.

### Lot 3 — modèles d'attractions et de boutiques (fonction d'initialisation 0x12452)

**Correction importante** : la « table 0xB179A » n'était qu'un décalage. Les vrais
enregistrements sont des **modèles d'attraction de 200 octets à 0xB16F8** (fin quand +0x22 = 0) ;
l'initialisation copie dans chacun son nom (`LANG[+0x22]`). Les fiches de suivi 0xCCED0 en
sont les copies vivantes (mêmes décalages).

| champ | rôle |
|---|---|
| +0x00 | nom (rempli au lancement) |
| **+0x22** | **numéro du nom dans LANG** |
| **+0xA2** | **coût de construction** (u32) |
| +0xA6 | places par tour (u16) |
| **+0xA9** | **excitation 0..99** (sert aux gains de bonheur, à la nausée) |
| +0xB8 | intensité (u16 ; 4 en général, 0 pour les attractions à circuit) |
| **+0xBF** | **animation** |

Les 29 modèles, avec leurs noms LANG4 : Simulateur de vol, Arbre-cabane, Bateau pirate,
Avions, Labyrinthe, Train fantôme, Maison hantée, *Rivière*, *Circuit auto*, *Mont. russes*,
*Looping*, *Tire-bouchon*, Grande roue, Tasses, Château mou, Navette spatiale,
*Train de l'ouest*, *Méga splash*, *Monorail*, Serpent, Tour panoramique, Parasols,
Cow-boys, Clowns, Dauphins, Chevaliers (spectacles avec gradins), Super toupie,
Observatoire, Fusée. *En italique : à circuit (pas encore gérées).*

**Modèles de boutique : 107 octets à 0xB2FF8** (17 modèles, copiés vivants à 0xD3C62) :

| champ | rôle |
|---|---|
| +0x22 | numéro du nom dans LANG |
| **+0x25** | **type : 1 nourriture, 2 boisson, 3 les deux, 4 objet, 8 jeu** |
| **+0x26** | **animation** (+0x2B : même valeur, autre usage) |
| **+0x4D** | **valeur de référence** |
| **+0x4F** | **prix de vente par défaut** |
| **+0x56 / +0x57** | **quantité de nourriture / boisson donnée (signée : −1 = donne soif)** |
| +0x58 | masque de l'objet vendu (pour « déjà acheté ») |
| +0x5D | qualité ; +0x69 : octet utilisé dans la note des jeux |

Glaces Motto (25 ; +2/+1), Frites la Frite (45 ; +3/−1), Géant Burger (65 ; +4/−1),
Steak House (165 ; +6/0), Caca Cola (40 ; 0/+4), Saloon (125 ; −1/+4), Coffee Shop (12 ; 0/+2),
Monde du jouet, Ballons, Souvenirs ×2 (objets), Salle d'arcade, Jeu du cocotier,
Petits chevaux, Tir aux canards, Stand de tir, Jeu de massacre (jeux, valeur 1200).

Dans la formule d'achat, les « réglages » sont en fait **les quantités +0x56 / +0x57**.

**Empreinte au sol (lot 4)** — dans le modèle d'attraction :

| champ | rôle |
|---|---|
| +0x24, +0x26, +0x28 | animations (principale, et deux variantes : arrêt / marche ?) |
| +0x2A..+0x33 | cinq i16 : décalages particuliers (entrée, sortie… ?) à établir |
| **+0x34** | **20 décalages i16 des cases occupées**, en indice de carte (64 de large), depuis la **case d'ancrage = coin bas-droit** (−1 = case à gauche, −64 = case au-dessus) |
| **+0x5C** | **20 tuiles de sol MBLK** (une par case ; 0 = fin) : plateformes 163–171 |

Exemples : bateau pirate, château mou, tour, tasses = 4 × 4 ; spectacles = 20 cases sur 5 rangées ;
labyrinthe = forme propre. L'animation se dessine depuis le centre de la case d'ancrage
(aucun calage supplémentaire).

Dans Theme Park, l'entrée et la sortie d'une attraction sont posées par le joueur, reliées par
une file : à reproduire (pour l'instant l'entrée est placée automatiquement devant).

À trouver : coût de construction d'une boutique, longueur maximale de file, empreinte des boutiques.

### Décision d'achat — 0x68149

Fiche de boutique : 107 octets à **0xD3C62** (décalages relatifs) : +0x25 drapeaux
(1 nourriture, 2 boisson, 4 ?, 8 objet), **+0x4F prix de vente**, **+0x4D valeur de référence**,
+0x56 / +0x57 réglages (sel / sucre ?), +0x58 masque des objets vendus, +0x5D qualité.
Visiteur : +0x6F argent, +0x52 objets déjà possédés.

Nourriture / boisson (boutique qui vend ce dont il a besoin, réserve < 9, argent > prix) :
```
note = (réglage1 + réglage2) × 32 + bonheur/16 + (+0x14 de l'objet boutique)/256
       − (nourriture + boisson) × 32 + argent/8 − prix
       − 2 × ((prix × 100 / valeur − 100) − réglage du parc +6)
achète si note > 0
```
Sinon, bulle (50 ticks) : rassasié (540) / désaltéré (541), trop cher (563, majoration > 100 %),
mauvais réglage (559/558), plus d'argent (554), mécontent (628), sinon 562.

Objet (balle, peluche…), s'il ne l'a pas déjà :
`argent/16 + bonheur/8 − 2 × prix + qualité × 32 − 320 + valeur/8 + 2 × octet+0x69 > 0`.

### Marche d'un visiteur — fonction 0x22E22 (état 8 = « se promène »)

Champs : **+6/+8 position fine** (octet haut = case, octet bas = position dans la case, 0..255),
+0x12 direction, **+0x13 vitesse**, **+0x14 pas restants avant la case suivante**,
+0x0C état, +0x0D état sauvegardé, +0x16 lien vers un autre objet, +0x49 case cible,
**+0x54 bonheur (i16)**, +0x56/+0x57 case sauvegardée, +0x58 direction sauvegardée,
+0x50/+0x51 envies (comparées à 4), +0x63 drapeaux (bit 4 = « écœuré »),
+0xC7 minuteur, **+0x75 date de la dernière activité**, **+0x82 temps passé dans le parc**,
+0x96 date de la dernière visite de boutique, +0xB7/+0xB9 bulle de pensée (anim, durée).

Carte : **64 × 64 cases**, 4 octets par case à `0xD3B08` : i16 (lien vers objets),
u8 **type de case** (indice dans la table de propriétés `0xB44D9`, 4 octets par type),
u8 drapeaux (bit 0x20 = sens imposé, bits 6–7 = ce sens ; bit 0x10 = panneau).
Directions : 0 nord (0,−1), 1 est (+1,0), 2 sud (0,+1), 3 ouest (−1,0) ;
voisins en indice de case : −64, +1, +64, −1 ; opposés : 2, 3, 0, 1.

Déroulement, à chaque tick :
1. Tant qu'il reste des pas : avance de `vitesse` dans la direction ; l'animation avance
   d'une frame tous les 4 ticks.
2. Arrivé sur une case (pas = 0) :
   - minuteur +0xC7 : à zéro, si le visiteur était écœuré, il **vomit** (état 0x3E,
     animation de l'emplacement 4, son 13) et la case d'allée est salie (compteur du parc +0x80).
   - appel de **0x2789A** (besoins / décisions) : s'il prend la main, on s'arrête là.
   - nouveaux pas = 256 / vitesse.
   - **départ** si : temps dans le parc ≥ réglage du parc (+0x82) × 2000, ou > 11 999,
     ou plus de **4 000** unités d'horloge depuis la dernière activité, ou parc fermé.
     → état 0x40 (se diriger vers la sortie, case donnée par la fiche du parc).
   - case à sens imposé : prend ce sens.
   - examine les 4 voisins (sauf celui d'où il vient) :
     - **sortie du parc** (type de case 0xED) et conditions de départ (seuil 8 000) → état 0x1E.
     - **entrée d'attraction** : rejoint la file (état 0x4C) si la file n'est pas pleine,
       s'il en a envie (+0x50 ou +0x51 > 4) et s'il reste de la place ; sinon,
       file aux ¾ : devient écœuré (minuteur 1–8) et **bonheur −= file/4 + (octet +0x31
       de l'attraction)/2** ; file à moitié : **bonheur −= octet +0x31 + file/2**.
     - **boutique** : y entre (état 0x14) si elle a de la place (moins de 4 clients,
       0 pour un certain type) et s'il en veut (fonction 0x68149).
     - autre visiteur en face sur un objet particulier → état 0x4A ; entrée du parc → état 4.
   - **carrefour** : directions possibles selon la forme de l'allée (table `0xB4990`,
     `0xB533A`) ; sans le demi-tour ; **tirage au hasard** ; si continuer tout droit est
     possible, **une chance sur deux** de continuer tout droit.
   - **panneaux** (case avec bit 0x10) : vers la sortie si le visiteur veut partir ;
     vers une boutique avec 7 chances sur 16 ; vers une attraction si
     `hasard(256) + 4×popularité + … > 200`.
   - aucune direction : demi-tour (0x22834), état 6.

### Besoins, bulles et pauses — fonction 0x2789A (appelée à chaque case)

Champs (identifiés grâce aux images des bulles) :
**+0x50 = nourriture dans le ventre**, **+0x51 = boisson** (réserves : 0 = faim / soif),
+0x6F = argent (u16 ; < 400 = « plus d'argent »), +0x81 = nombre d'attractions faites,
+0xC6 = nausée (> 8 : bulle « malade », remise à 0), +0x82 = temps de séjour,
+0x20 = date d'entrée dans la file, +0x5A = variante de pause (0..3),
+0x8B = délai avant la pause suivante, **+0xB7 = bulle (animation) / +0xB9 = durée**,
+0xBA = dernière bulle affichée, +0xBC = état sauvegardé pendant une pause.
Fiche du parc (pointeur 0xD3818) : [0] = **seuil « content »**, [1] = **seuil « mécontent »**
(bonheur +0x54 comparé à ces deux valeurs), +0x41 = nombre d'attractions qui suffit.

**Bulles** : quand la bulle en cours a moins de 50 ticks (moins de 37 si le visiteur est
sélectionné), on parcourt en boucle les 19 situations à partir de celle qui suit la
dernière affichée, et on affiche la première vraie (durée 200 ticks, 50 pour la nausée) :

| n° | situation | bulle (anim) |
|---|---|---|
| 0 | séjour > 12 000 | sortie (553) |
| 1 | séjour > 8 000 | sortie verte (622) |
| 2 | séjour > 7 000 | maison (557) |
| 3 | nausée > 8 (puis remise à 0) | malade (564), 50 ticks |
| 4 | argent < 400 | billet barré (554) |
| 5 | attractions faites ≥ réglage du parc (si réglage ≠ 0) | liste (556) |
| 6 | attractions faites ≥ ¾ du réglage (si réglage > 3) | liste (556) |
| 7 | nourriture < 1 | hamburger (537) |
| 8 | boisson < 1 | canette (538) |
| 9 | nourriture entre 4 et 8 | hamburger barré (540) |
| 10 | boisson entre 4 et 8 | canette barrée (541) |
| 11 | nourriture > 8 | hamburger bleu (624) |
| 12 | boisson > 8 | canette bleue (625) |
| 13 | nourriture > 5 ou boisson > 5 | toilettes (631) |
| 14 | champ +0x75 > 3000 | maison rouge (629) |
| 15 | dans une file (état 0x0C) depuis plus de 3000 | zZz (630) |
| 16 | bonheur < seuil « mécontent » | visage fâché (628) |
| 17 | entre les deux seuils | visage moyen (627) |
| 18 | bonheur > seuil « content » | visage content (626) |

**Pauses** : une fois tous les 256 tops d'horloge (quand l'octet bas de l'horloge égale
celui de la date de construction du visiteur), si le délai +0x8B est écoulé :
le visiteur s'arrête (délai remis à 32), joue une animation sur place puis reprend.
- variante +0x5A ≠ 0 : animation tirée de la table 0xB4B3C ;
- séjour ≥ réglage × 2000 ou > 12 000 : **fatigué** (emplacement 2) ;
- bonheur < seuil mécontent − 150 : **très mécontent** (empl. 9) ;
- bonheur > seuil content : **content** (empl. 3) ;
- activité il y a moins de 3001 tops : **mécontent** (empl. 5) si bonheur < seuil mécontent,
  sinon rien de particulier ;
- sinon : **ennuyé** (empl. 6).
État pendant la pause : 0x1A (0x3C si la pause est forcée).

Emplacements d'animation des visiteurs (table 0xB49F4), d'après les images :
0 marche, 1 sur une bouée, 2 fatigué, 3 content, **4 vomit**, 5 mécontent, 6 ennuyé,
9 très mécontent, 11 et 12 objets communs, 16/17 chute.

**Correction** : la condition « +0x50 ou +0x51 > 4 » pour rejoindre une file (0x22E22)
signifie « a bien mangé ou bien bu ».

## Personnel — établi

- **Table 0xB537A** : 5 sous-types × 5 animations. Bases de marche 411, 415, 491, 421, 454.
- **0x4C9DD** : comportement du personnel (11 Ko).

## Animations

Indice MSTA = base + direction (+0x12). Bases relevées en dur dans le code :
186 (0x33742, 0x33BF1, 0x33E3F), 191, 195, 199, 205, 109, 106, 213, 190…
Les visiteurs prennent leur base ailleurs (pas de constante) : à suivre.

## Méthode pour le remake 1:1

1. Pour chaque fonction de la simulation : noter ce qu'elle fait (entrées, sorties,
   formules, constantes) dans ce fichier, en nos mots.
2. Réécrire ce comportement dans `src/` (code original), en remplaçant les règles
   marquées `PROVISOIRE`.
3. Vérifier contre le jeu d'origine dans DOSBox (même situation → même résultat).

## Pistes écartées

- Les animations 383/385/386/392 de mon prototype ne sont pas toutes des attractions :
  seule 386 est dans la table. Le prototype sera refait à partir de la table.

## Prochaines étapes

1. Associer chaque enregistrement de la table 0xB179A à son nom ; nommer les champs restants.
2. Trouver la boucle principale (depuis le point d'entrée) puis la mise à jour des objets
   (fonction qui parcourt le pool 0xCCED0 et aiguille sur le type +0x0C).
3. Nommer les types d'objets (visiteur, attraction, boutique, employé…) via les
   animations qu'ils prennent.
4. Comportement des visiteurs : choix de destination, envies, argent, bonheur.
5. Économie : prix, entretien, prêts, bourse.

## État de l'implémentation (8 novembre 2026)

Les 9 étapes de la liste « Prochaines implémentations » sont codées, dans l'ordre, à partir des
rapports `findings/`. La simulation n'est plus dans `game.c` :

| fichier | contenu |
|---|---|
| `src/sim.h` | objets du monde (classe, état, positions fines 0..255 par case, listes par case), fiche du parc |
| `src/rules.c` | lecture des tables de MAIN.EXE (types de case, modèles, personnel, décors, stocks, pays, bus…) |
| `src/world.c` | horloge (1 000 ticks/mois, jours 0xB7E06), livre de comptes 0x78943, chercheur de chemin 0x349EB, bus |
| `src/peep.c` | états des visiteurs 2→4→8…64→30→34→28, humeur 0x672A5 (relue dans le décompilé), bulles/pauses 0x2789A |
| `src/ride.c` | cycle mode 2 et spectacles, file en chaîne, usure, destruction, boutiques 0x68149 / 0x68616, jeux |
| `src/build.c` | allées à 8 voisins, file ≤ 2 raccords, attraction + entrée/sortie posées par le joueur, boutiques, toilettes, démolition |
| `src/staff.c` | mécanicien, nettoyeur, artistes, garde ; intrus (apparition, vol, sabotage, agression) |
| `src/economy.c` | affluence 0x67CD4, mensuel (intérêts, salaires, historiques), recherche, fin d'année, prêts, bourse, stocks |

Correction : la capacité du bus 0xB78CC est une table d'**octets** (20, 24, 28, 33…), pas de u16.
Découverte : le séjour +0x82 augmente **à chaque case** dans 0x672A5 : état 8 : +32 − bonheur/128
− (4 − hasard(8)) ; état 6 : +128 − bonheur/128 − (8 − hasard(16)) ; toilettes +durée×8 ; vomi +3000 ;
+ nombre d'attractions × 1024 quand le visiteur les a toutes faites.

### Reste PROVISOIRE (marqué dans le code) — liste du début du projet, dépassée
(Conservée pour l'historique : la plupart de ces points ont été portés depuis ; l'état à jour est dans « Points
PROVISOIRE tranchés » et dans les sections datées plus bas.)
- Réglages de la fiche du parc jamais écrits dans le code lu (copie de bloc à trouver) : +0x04 = 160,
  +0x08 = 128, +0x0A = 32, +0x0B = 64, +0x0D = 64, tolérance +0x06 = 0, réputation +0x21 = 0.
- Abords du parc (route y 61-62, arrêt (32,60), portail (31,58), sortie (33,58)) ; le portail est
  un objet propre au remake.
- **Calage du dessin des bâtiments** : 0x1D87A dessine les objets en haut à gauche de leur case
  + sous-position, mais le fond (sol) est précalculé ailleurs avec un décalage non retrouvé ; les
  visiteurs sont calés à (+4, +19), les attractions demanderaient ≈ (+20, +56). En attendant,
  chaque bâtiment est calé sur son emprise. Piste : la table de saut des visiteurs 0x1CA0F
  (états → 0x1CF61 surtout) à désassembler.
- Bus dessiné en silhouette (son sprite passe par un autre chemin) ; saleté en simples points.
- Aucun prélèvement trouvé pour allées, files, toilettes : posées gratuitement (seulement grisées
  si l'argent manque). Découvert permis pour les boutiques (+0x1AD) pris à 0.
- Simplifiés : éjection (états 50/66/68/70 → le visiteur repart à −1000), tour de l'empreinte par
  le mécanicien, tonte de l'herbe, tournées du nettoyeur, grève, panneaux, sens uniques (lus mais
  pas posables), météo, parcs concurrents, enchères, dividendes, variantes de pause 0xB4B3C.
- Attractions à circuit (rivière, circuit auto, montagnes russes, monorail…) : pas encore posables.
- Signe du bonus des toilettes (état 78) appliqué tel quel : il est **retiré** du bonheur.

### Corrections du 8 novembre (après essai en jeu)
- **Sprite de sol = type de case + 1** (l'entrée 0 de MBLK est vide). Vérifié en redessinant la carte
  de `SAVE/DEMO.GY` : avant, toutes les allées, la route et les plateformes étaient décalées d'un cran.
- **`SAVE/DEMO.GY` contient la carte** (64 × 64 × 4 octets : lien, type, drapeaux), repérée par ses trois
  rangées de route (types 238-242, y 60-62). Abords d'origine : mur d'enceinte 199-204 (colonnes 0 et 63,
  rangée 55), entrée à deux voies x 31-33, trottoir 0xED en y 59 avec l'arrêt 0x88 en (32,59), bordure
  238/239 en y 60, route 241 avec « BUS » 242 en (32,61). Le remake reprend ces abords au lancement.
- **Bus (0x1DD27)** : avant / milieu répété « niveau du bus » fois / arrière, animations de la table
  0xB7870 (2 jeux de 3, le 2ᵉ à partir du niveau 9).
- L'arrêt (32,59) est à deux rangées de la voie du bus (y 61) : le test « voisin de type 0x88 » de
  0x613CA ne peut pas le voir tel quel — à revérifier (autre champ testé ?). Le remake regarde à 2 cases.
- Le parc démarre fermé ; un clic sur l'entrée l'ouvre (le portail reste un objet propre au remake).
- **Dessin des objets (à finir)** : sol (0x1B837) et objets (0x1C22A) partent de la même origine de case ;
  0x209B5 ajoute simplement les décalages des éléments MELE. Appliquée telle quelle (objet = case +
  24·sx/256 + sy/32, sy/16), cette règle dessine les visiteurs ~18 px trop haut et les boutiques ~65 px
  trop haut : ce n'est pas une constante. Il manque une étape par classe d'objet (0x1C9E2 visiteurs →
  table de saut 0x1CA0F, 0x1ECD6 boutiques, 0x1D87A attractions). En attendant : calage (+4, +19) des
  visiteurs et calage des bâtiments sur leur emprise.
- **Passagers dessinés par l'attraction (0x69840)** : les éléments MELE au drapeau 0x80 sont des places.
  Sans passager (+0x47 vide) ou pour les catégories +0xB3 ≠ 0, 1, 5, 7, 8 (et 9 à l'arrêt), ils ne sont
  pas dessinés. Sinon chaque place reçoit un passager (rotation selon +0x20 pour les catégories 0-1) et
  le sprite est remplacé selon le type du visiteur : table 0xB9A78, 8 types × 47 sprites (pas 0x5E),
  recalé par le milieu en x et par le bas en y. En phase 0 l'animation est figée.
- **Portique d'entrée du parc** : sprites 317 (moitié gauche) et 318 (moitié droite, +110 px).

### Dessin des objets — RÉSOLU (vérifié en redessinant SAVE/DEMO.GY avec ses objets)
- Tableau des objets de la sauvegarde : fiches de 200 octets, à `carte + 13 728` dans ce format.
- **Règle** : écran = origine de la case (24·x + 8·y, 16·y) + (24·sous-x/256 + sous-y/32, sous-y/16)
  **+ (0, +32)** : la couche des objets est 2 rangées sous celle du sol. Plus aucun calage à l'œil.
- **Objet attraction = ancrage + (+0x2A) + 64** (rangée du bas de l'emprise ; −66 donne (−2, 0)),
  sous-position (+0x2C, +0x2D). Guichet : (128, 255). Boutique : (128, 128). Toilettes : (0, 0).
  Bus : (32, 128). Portail : 3 objets classe 0x14 en (30,58) (32,58) (34,58), le guichet est celui
  d'état 0 (images reprises de la sauvegarde).
- **Sortie d'une attraction classique = une case** (+0x73), pas un objet ; les objets « sortie »
  (animations 620/621) ne servent qu'aux attractions à circuit. La tuile de plateforme côté sortie
  devient l'**escalier 159 + direction** ; côté entrée 163-166 → 167-170, sinon 171.
- **Plateforme** (relevé dans SAVE/DEMO.GY) : chaque tuile a des murets (bits N1 E2 S4 O8) :
  163 S|O, 164 N|O, 165 N|E, 166 S|E, 167 E, 168 S, 169 O, 170 N, 171 aucun. Le guichet retire le
  muret de son côté (ex. coin 164 + guichet à l'ouest → 170). La règle « +4 » du rapport carte était fausse.
- Remake : (dépassé) l'accès direct état 0x4A est porté (entrée sans file, attraction ouverte, phase 0, pas déjà
  faite) ; les partants suivent 0x349EB vers l'arrêt (voir « Points PROVISOIRE tranchés »).

## Pose entrée / sortie, files, carrefours : relu dans le code (8 novembre, suite)

- **Carte de SAVE/DEMO.GY** : la carte commence une rangée plus tôt que lu jusqu'ici (route y 61-63,
  mur y 56) ; avec ce départ, la plateforme, le guichet et l'escalier du parc d'origine tombent
  exactement sur les cases du code (ex. attraction (39,52) : 165 -> 167 sous le guichet (41,49),
  escalier 161 sur +0x73 = (38,53)). Les objets sont à début de carte + 13 984.
- **Position de l'attraction** (création 0x2EE..) : objet = ancrage + (+0x2A) ; emprise = ancrage + (+0x34[k]) ;
  sortie par défaut +0x73 = ancrage + (+0x32) (−9999 : pas de sortie). Le dessin des objets passe à
  (+8, +48) par rapport à l'origine de la tuile : même rendu qu'avant (l'ancien +32 et le +64 sur
  l'objet compensaient la rangée d'écart).
- **Entrée (0x193FD)** : elle suit le curseur. Candidates : les 4 voisines de chaque case d'accroche
  (+0x8C ≠ 0) de propriété 0, ou 0x4000 portant déjà cette entrée ; distance de Manhattan au curseur.
  À chaque déplacement : la plateforme modifiée (0xD662A/0xD662E) et la case d'entrée (+700/+0x2BA)
  reprennent leur type ; nouvelle case = 0x86 ; plateforme 0xA3→0xA9/0xA8, 0xA4→0xA9/0xAA,
  0xA5→0xA7/0xAA, 0xA6→0xA7/0xA8, sinon 0xAB. Côté : S si +0x40, E si plus grand, N si −0x40, sinon O ;
  anim MSTA[0xB7ADA[côté]] (106, 105, 109, 213). Une voisine de propriété 0x10 (bout de file) est
  raccordée (0x2BCEE puis 0x28E5A(0x79, case, 1)) et le guichet se tourne vers elle.
- **Sortie (0x19A9E)** : c'est la case d'accroche elle-même (pas une voisine) qui devient l'escalier
  0x9F + côté et +0x73. Côté : 1/2/4/8 -> 0xB4B14 ; coin 3/6/9/12 -> l'axe où le curseur est le plus
  loin (|dy| < |dx| : E ou O, sinon N ou S). L'ancienne case reprend son type.
- **Clic (outil 0x11)** : fige l'entrée (0xD662A = 0) et passe à la sortie ; si +0x73 vaut 0, fin.
- **File (0x28E5A)** : une entrée voisine ne se raccorde que si son côté (+0x12) regarde la case
  (0xB48EC) et qu'elle n'a pas déjà de file ; puis au plus deux liaisons ; tuile = 0x79 + 0xB8BEF[masque].
- **Carrefour (0x22E22)** : sorties = 0xB4990[forme de la case] ; couloir : 0xB533A[sorties*4+dir] ;
  carrefour : sans le demi-tour, index = hasard & n (au-delà : n/2), puis une chance sur deux de
  garder la ligne droite si la case visée y mène. Un panneau (objet 0x14 état 8, drapeau 0x10 de
  la case) oriente vers attraction (+0x66), boutique (+0x67), sortie (+0x68) : pas encore fait.
- (Tranché) le masque « on reste de son côté du portail » de peep.c a été retiré.

## Dessin : ce que dit le code (0x1B837, 0x1C22A, 0x209B5)

- Le sol est dessiné à (x, 16·rangée + 16 − hauteur) et les listes d'objets à (x, 16·rangée) avec
  le même x : même origine dans le code. Pourtant, sur SAVE/DEMO.GY, guichets, visiteurs et
  boutiques ne tombent juste qu'à (+8, +48) : le décalage vient d'ailleurs (blit en assembleur
  0x5ED21 non décompilé). PROVISOIRE mais mesuré.
- Attractions (0x1D87A -> 0x69840) : mesuré sur les 18 attractions de DEMO.GY (bas du sprite contre
  le bas de la plateforme), une rangée de plus : (+16, +64). PROVISOIRE.
- Visiteur qui descend (0x150xx) : centre (128,128) de la case +0x73, direction = forme de la case
  d'escalier (propriété 0x20) ; sans sortie, case de l'entrée et vitesse 0.

## Recoupement avec les guides (FAQ « themeprk.txt », manuel)

- Attractions standard 4×4 : seulement une entrée (« Ent ») ; la sortie est l'escalier sur la
  plateforme. Labyrinthe : entrée + sortie (« Ent/Exit »). Conforme à 0x193FD / 0x19A9E / +0x32 = −9999.
- Une attraction n'est utilisée que si la file relie l'entrée à une allée et que la sortie donne
  sur une allée. Réglages par attraction : vitesse, durée, capacité, réparations.
- Peep sur une case d'escalier : posé au centre de +0x73, il fait d'abord un pas complet dans le
  sens de l'escalier (+0x14 = 256 / vitesse) ; la décision de route se prend sur l'allée suivante.
- Reprise de l'entrée/sortie d'une attraction déjà posée : les cases quittées reprennent le type
  d'origine du modèle (+0x60[k], comme 0x2BA à l'appel de 33869).

## Panneaux (0x2B62F, 0x22E22, 0x1F8F8) — faits

- Pose (0x2B62F) : sur une allée (propriété 2, sans drapeau 8) ; objet 0x14 état 8 + drapeau 0x10
  de la case. Cible = l'objet sélectionné (0xD4704) : case 0 attraction, 1 boutique, 2 portail.
  1er pointage : axe le plus long vers la cible (cible à l'est -> 1, à l'ouest -> 3, au sud -> 2,
  au nord -> 0) ; si la case a déjà une cible : sens + 1 & 3 (chaque clic tourne la flèche).
- Effet (0x22E22, après le choix de carrefour) : sortie si le visiteur veut partir et que la
  cible est le portail ; boutique si 0x68149 accepte et hasard % 16 > 8 ; attraction pas encore
  faite si hasard % 256 + 4·(+0xB8) + (+0xA9) + 4·(+0xA6) > 200. Il faut que la case ait une
  sortie dans ce sens.
- Dessin (0x1F8F8 état 8) : poteau MSTA[172] à (+15, +31) de l'origine de la case, puis l'élément
  (case·4 + sens) de MSTA[173] (0x20BEB). Sur les 7 panneaux de DEMO.GY, le poteau tombe juste sur
  sa case SANS le (+8, +48) empirique des autres objets : ce décalage reste inexpliqué
  (guichets, boutiques, visiteurs le demandent, les panneaux non).

## LA cause des décalages : coordonnées SVGA divisées par 2 (0x105xx) — RÉSOLU

- 0xDE5F6 = mode d'affichage : 1 = SVGA (case 48×32, 0xD663A = 0x30, 0xD6654 = 0x20),
  8 = 320×200 (case 24×16). En passant en mode 8, le jeu DIVISE PAR 2 les x, y de tous les
  éléments MELE (+2, +4) et la largeur/hauteur de toutes les frames MFRA (+2, +3). MSPR-0 et MBLK-0
  sont les sprites du mode 24×16 : sans cette division, chaque sprite était posé avec des décalages
  doubles (guichets flottants, attractions hors plateforme, tête seule des passagers, bus troué).
- Avec la division, la règle du code s'applique telle quelle : objets à l'origine de la case
  (pas de +8/+48), attractions comprises. Vérifié sur DEMO.GY (attractions, boutiques, guichets,
  passagers, panneaux) et sur le bus (avant, n × milieu, arrière, avance = largeur MFRA / 2).
- Décalages fixes en mode 8 : guichet 6 et toilettes 0x18 : (12 + 7, 15) sans sous-position ;
  panneau : (12 + 7, 15) ; portail état 6 : (12 + 4, 8).
- Portail (0x1F8F8) : +0x0A = n° d'animation. État 6 : parc fermé -> 319 (gauche) / 544,
  ouvert -> 317 / 318 (arche). Autres états : MSTA[+0x0A] à (19, 15). Sur l'arche gauche, le jeu
  fait défiler le nom du parc (ou le message de fermeture) à (+14, −50) : pas encore fait.
- Blit (0x5ED21, assembleur) : RLE, octet > 0 = copie, < 0 = saut PUIS une copie (compte suivant),
  0 = ligne suivante ; drapeau 1 = miroir, 2 = renversé.

## Abords du parc (0x18BC0) — refaits d'après le code, plus de copie de DEMO.GY

- Appel 0x18BC0(0x1000 + x), x = 32 au départ (0x1020) ; le joueur peut déplacer l'entrée (x du curseur).
- Table 0xB4CCA (6 octets : décalage, animation, type ; fin −99) : allées (0x55) en x−1 et x+1 de
  y 54 à 59 + (x, 59) ; objets 319 (x−2, 58) et 544 (x+2, 58) = barrières état 6, 543 (x, 58) =
  guichet ; arrêt de bus 0x88 en (x, 60) -> +0x2CA ; 242 (x, 62) et 240 (x+1, 62) ; bouts de mur
  201/204 en (x−2, 56/57), 200/204 en (x+2, 56/57). Toutes ces cases interdites (drapeau 8).
- Puis : mur 0xCB rangée 0 et rangée 56 (sauf x 30-34), rangée 55 interdite sauf x 31-33, colonnes
  0 et 63 en 0xCC (y 1-55), coins 200/0xC9/199/0xCA, trottoir 0xED (y 60), marquage 0xEE toutes
  les 6 à 11 cases sinon 0xEF (y 61, hasard 0x18B92), route 0xF1 (y 62-63), (32, 58) interdite.
- Pas d'allée de départ dans le parc : les voies s'arrêtent en y 54.
- (Tranché, dépassé) Le paiement n'est plus lié à une voie : 0x22E22 fait entrer au portail (état 4, 0x223C1 : contrôle
  d'affluence, paiement, demi-tour) le visiteur encore dehors dont une case voisine est le guichet (propriété 0x80),
  quelle que soit la voie par laquelle il arrive.

## Guichet et file (0x28E5A, fin)

- Poser une file à côté d'une entrée : refus si l'entrée est d'un circuit (état = mode +0xB0 = 4, 6
  ou 0x1C) et ne regarde pas la case ; sinon elle se raccorde si la case devant elle n'est pas une
  file qui la relie, et le guichet se TOURNE vers la nouvelle case (MSTA +0xDA/+0xD4/+0x1AA/+0xD2).
- Marche (0x22E22) : une voisine à sens unique (drapeau 0x20) dont le sens (bits 6-7) revient vers
  la case est exclue des sorties (local_24).

## Entrée des visiteurs (0x2223B, 0x22E22, 0x223C1) — lue

- État 2 (0x2223B) : descend du bus, avance ; au bout du pas, la première voisine qui est une allée
  donne le sens, état 8.
- 0x22E22 (sur une allée) : une voisine de propriété 0x80 (type 5 = les deux cases barrières de
  0xB4CCA, en x−2 et x+2 rangée 58) avec +0x4F = −1 (hors du parc) et parc ouvert -> il se tourne
  vers elle, +0x14 = distance au bord / vitesse (N sous-y, E sous-x, S 255 − sous-y, O 255 − sous-x),
  +0x0D = état, +0x58 = sens, état 4. Dans le parc, les barrières sont ignorées. Les deux voies
  servent donc à entrer ; on repart vers l'arrêt (+0x2CA).
- État 4 (0x223C1) : pas 0 = avance au bord, puis affluence 0x6804A contre fiche +0x47 : refoulé
  (−250, état 0x40 vers l'arrêt) ou 10 ticks d'arrêt ; pas 1 = paie (fiche +0x1D), compteurs +0x1F
  et +0x33, +0x4F = joueur, demi-tour, retour au centre ; pas 2 = centré, état et sens d'avant.

## Passagers : banques de sprites par type de visiteur (0x6A658) — RÉSOLU

- MSPR-0.INF = 28 u32 : débuts de banques de sprites (146, 269, 438, … 2015, 2159, 2285, 2458…).
- 0x6A658 (démarrage) : pour t = 1..7, base = INF[idx[t]] avec idx = 8 × u16 en 0x6A648 (code) =
  0, 0, 1, 2, 19, 20, 21, 22 ; on ajoute 6 × base à la rangée t de 0xB9A78 (47 sprites de passager),
  de 0xB9D68 (23, stride 0x2E) et aux deux valeurs de 0xB9A58 + 4t. La table du fichier ne vaut donc
  que pour le type 0 : sans cette relocation, boîtes rouges et mauvais personnages dans les sièges.
- Siège (0x69840) : type 0 -> sprite de l'élément tel quel ; sinon la rangée du type, centrée
  (x + l/2 − l'/2, y + h − h').

## Musique : MUSIC*-*.DAT = archives de fichiers HMP (HMIMIDIP), .TAB = noms (RIDE1.HMP…) et
   décalages ; INST.BNK / DRUM.BNK = instruments FM.

## Musique — faite (music.c, music_mac.c)

- Choix du morceau (0x1B837 / 0x1D87A) : pendant le dessin, la première attraction en marche
  (+0x32 ≠ 0) dont le modèle a un morceau (+0xB7) — ou la sélectionnée — devient l'attraction
  écoutée (0xD3AE8, 0xD6632 = 1). Après le dessin : aucune -> arrêt (0x80990) ; sinon 0x80A20(morceau),
  tempo 0x80E40(0x70 − 2 × (+0x13)), et si usure (+0x2E) > fiabilité (+0xA8) : 0x66BA0, vibrato de
  hauteur (toutes les 50 images, ±500 entre 500 et 12 000) ; sinon 0x66D18. Pas de musique de fond.
- Autres morceaux : 0x12 HRTBEAT (écran 0x44EA5), 0x14 TOVER et 0x16 FUNERAL (fin de partie).
- Fichiers : variante 0 = pilote FM (INST.BNK/DRUM.BNK, format AdLib, note fixe des percussions dans
  l'octet de drapeau du nom), 1 = pilotes 0xA003/0xA004, 2 = 0xA008 (utilisée pour le MIDI système).
- PROVISOIRE : cadence = +0x38 pas par seconde ; enveloppes et modulation OPL approchées ;
  +0x13 de l'attraction pris pour son réglage de lenteur (delay).

## Bruitages (SNDS0-v) — faits pour l'essentiel

- Banque 0 (0x83540(0)) ; variante 1 avec Sound Blaster (0x6058B : 22 050 Hz, 8 bits non signés).
  Fiches comme la musique ; le jeu joue (décalage +0x12, longueur +0x1A − 0x10).
- 0x80C80 : joue toujours ; 0x80FE0 : pas si (0, n°) joue déjà ; 0x805A4/0x80568 : boucle avec fondu
  vers un volume (minuterie 0x803E0) ; 0x80350 : arrêt ; 0x80DC0 : tout arrêter. 32 voies.
- Appels branchés : 1 BUTTON (clics d'interface), 3 BUSCOME (bus en x 36, sous-x 0x80), 4 BUSAWAY
  (bus état 0x18, +0x14 = 1), 6 DIG (démolition 0x205D7), 13 SICK (vomi, 0x22E22), 21 ATMOS2 (foule,
  0x12B1F : toutes les 32 horloges, volume = présents / 4 + 20, max 70, 0 = arrêt), 35 EXPLOD3
  (destruction 0x6662D), 40 HURRAY2 (pose d'attraction 0x2EBB7), 47 CRY (vol à la tire 0x4C9DD),
  48 RESRCH (recherche 0x53F13).
- Pas encore branchés (écrans non refaits) : 9 ROLBLD (terrain), 12/39 fin d'année (0x44EA5),
  15 THUNDER (météo 0x47606), 45 THUGBKE (0x4C696), 0x19-0x1F, 0x25, 0x29 boutons d'autres écrans,
  0x1B/0x20 feux d'artifice (0x6D508), 0x13 et table +0x15 des animations (0x1DD27), banque 1
  (annonces AD*, intro).

## Sortie du parc et file du bus (0x22BA6, 0x266D7, 0x26BDE, 0x2698E) — faite

- État 0x40 (0x22BA6) : chemin (0x349EB) vers l'arrêt (+0x2CA) ; arrivé, il se tourne vers une case
  0xED (trottoir) voisine et passe en 0x1E.
- État 0x1E (0x266D7) : pas de 128 (0xB8B9C) ; à chaque pas 0x26BDE ; 0 -> sens vers l'arrêt par
  l'axe le plus long ; 1 -> état 0x22 ; −1 -> sens donné par la file ; au-delà de 62 : disparaît.
- 0x26BDE : file à deux places par case. Sur la case : le dernier de la file (place max pour N/O,
  min pour E/S) ; juste derrière -> calé au milieu de sa place, même sens, +0x28 = 128 ; plus loin ->
  avance dans son sens ; devant -> demi-tour. Case vide : voisine = arrêt 0x88 et dans la moitié
  qui y touche -> tête de file ; voisine avec un visiteur en file dans ce sens, au bord commun ->
  derrière lui.
- État 0x22 (0x2698E) : rangé et devant = arrêt : bus voisin en état 0x18/0x16 -> il monte
  (+0x1F −1, sommes de bonheur +0x43 et d'attractions, +0x4F = −1, chaîne +0x45, état 0x1C) ;
  sinon il attend. Devant occupé par la file -> attend ; sinon retour en 0x1E.

## Corrections (bus, file)
- Les bruits du bus (BUSCOME/BUSAWAY) sont dans la routine de DESSIN 0x1DD27 : ils ne jouent que
  si le bus est à l'écran. Le bus ne repasse plus par le même arrêt (drapeau « arrêt servi »).
- 0x22BA6 vise l'arrêt lui-même : le visiteur monte sur la case 0x88, puis prend au hasard une
  voisine 0xED (trottoir) : la file se forme à gauche ET à droite de l'arrêt.
- Musique : le jeu tourne à 30 images/s, le séquenceur avance de 33 ms par image.

## Terrain (0x1A0E0, 0x12B1F, 0x6284C) et ordre de dessin (0x1B837)

- Nouvelle partie (0x1A0E0) : la carte est mise à zéro (0x7F1A0, 0x4000 octets) -> tout en type 0
  = herbe haute ; seuls les abords de 0x18BC0 sont posés. Aucun arbre, rocher ni lac n'est généré
  dans le code lu (types 22-37 = haies/arbres, 38-40 = rochers : posés par le joueur).
- Tonte (0x6284C) : type < 3 -> type + 1 (de l'herbe haute 0 à l'herbe rase 3), saleté effacée.
  Aucune repousse trouvée.
- Bordures (0x12B1F) : chaque tick, une case au hasard ; si allée/file/rail (& 0x4A), la première
  voisine en herbe libre devient 0xB7E12[y % 5] = 108 ; sinon une voisine 108/109 libre gagne 1
  (jusqu'à 110) : les allées se bordent de massifs fleuris qui poussent.
- Dessin : le sol puis les objets, rangée par rangée, et dans chaque rangée de DROITE À GAUCHE
  (x décroissant). L'ordre inverse faisait se chevaucher les murets de travers.

## Besoins des visiteurs et pensées (session 2026-11-08)
- Faim (+0x50) / soif (+0x51) : AUCUNE baisse avec le temps. Écritures seulement : 0 à la création (0x2845A met la fiche à 0),
  descente d'attraction 0x672A5 état 0x10 : −((6 − modèle+0xB8)·16 + modèle+0xA9) / 64 chacune, boutique +0x56/+0x57,
  effets d'objets (table 0xD3CC0, ±puVar3[0x5F]/2), toilettes → −1/−1, vomi −8/−4. Notre code était déjà conforme.
- 0x2789A choix de bulle : seulement si +0xB9 < 50 ET (+5 & 0x40 OU appel avec param_2 = 1 [artiste, 0x15511]),
  ou si c'est le visiteur suivi (0xD6678) et +0xB9 < 0x25. +5 |= 0x40 est posé par l'affichage (0x1D270) quand le
  visiteur est dans la vue et +0x8B ≤ 0. +0x8B décrémenté à chaque appel. Pause si (octet bas horloge = +0x5B OU 0x40
  OU param_2) et +0x8B < 1 ; puis +0x8B = 32, 0x40 effacé. → Avant on choisissait une bulle pour tout le monde à
  chaque case : trop de bulles « besoins ». Corrigé (Obj.seen, World.watch).
- Cas 0x0E : `cmpl $0xBB8, 0x75(peep)` : date absolue du dernier tour > 3000 (pas une durée) → bulle 0x275 presque
  toujours vraie. Reproduit tel quel.
- Légende des pensées : 0xB7958 (bonnes) / 0xB79AD (mauvaises), 5 octets {u16 bulle, u16 texte, u8 catégorie},
  textes = groupe 19 de LANG (pointeurs 0xD7B88, chargeur 0x2E20C : u16 nb de groupes, tailles, chaînes),
  catégories = textes 0..5 de ce groupe. Écran 0x36BFC/0x398DF, titres LANG 308-311, parts 305-307.

## Rivière et circuit auto — faits (8 novembre 2026)
- Station = attraction d'une case (plateforme 171, côté 15), **entrée seulement** : 0x19A9E n'a pas de cas
  pour le côté 15 ; 0x31F95 rend le passager devant l'entrée (+0x49) quand +0x73 = 0.
- Pose : action « glisser » (0x2D33B, même boucle en L que les allées), une case à la fois :
  - rivière 0x29340 : herbe → type 0x8B + 0xB8C01[raccords] ; allée / file droite (sorties 5 ou 10) → pont
    (allée : type + 0xB8BC6[17 si N-S, 16 sinon] − forme ; file : type + 0xB8BEF[16 si N-S, 17 sinon] − forme).
    Au plus 2 voisins raccordés ; un voisin se raccorde si sa forme a un bout libre (0xB8BD8) ou vaut 0 ;
    il devient type + 0xB8C01[bout | bit vers nous] − forme (sans vérifier que le bout nous regarde).
  - circuit auto 0x29686 : herbe seulement, types 0xCD + forme.
  - son DIG (0x80FE0(0, 6)) ; aucun prélèvement.
  - démolition 0x205D7 → 0x2C2EC : raccords de la forme (0xB8BB0, 2 par forme), voisins :
    0xB8C01[sorties & ~opposé (0xB8C35)], la case redevient 0.
- Station : 0x3006A (rivière, état 4) / 0x30480 (auto, état 0x1C), à chaque tick, si une tête de file :
  1re case voisine rail dont 0xB493A[forme] ≠ −1 (rivière : case vide exigée) → passager état 0x12 / 0x36,
  sens = 0xB493A[forme], vitesse 0xB49E5[+0x13], +0x58 = vitesse à pied, usure +1 (rivière jusqu'à 2 × fiab.),
  +0x30 ≥ +0x26 → +0x32 = 0 (la station cesse de s'animer). Animations : bateau 0xB49F6 (emplacement 1,
  sans sens ; emplacement 14 au hasard quand usure ≥ fiab.), voiture 0xB4A0C + sens.
  Remarque : 0xB493A donne E pour la forme 7 (bout ouest) et S pour la forme 8 (bout est) : un départ par
  ces formes ressort aussitôt. Reproduit tel quel.
- Trajet 0x254D2 / 0x258D9 : à chaque case, station voisine du bon type (hors arrière) → descente ;
  plus de rail → retour à sa station ; sinon sorties 0xB49C1 − arrière, tirage (hasard & masque), sens 0xB4970.
  Bonheur : bateau + vitesse/16 + 4 ; voiture + vitesse/10 + 0xB4965[forme]. Bateau plus lent sur la
  case : on prend sa vitesse.
- (Porté depuis, ride.c) accidents 0x65E3D (usure > 0x47 : éjection 0x66189, bateau qui coule, voiture qui sort
  de la piste et percute 0x664F1).

## Montagnes russes, train de l'ouest, monorail (mode 6) — relevé (8 novembre 2026, à implémenter)
Modèles : +0xB4 (0xCCF84) = type de voie : 1 train de l'ouest / méga splash, 2 montagnes russes / looping /
tire-bouchon, 3 monorail (texte 0xDB : variantes 0x448BA / 0x44439 / 0x447E3 / 0x44208). Station = 1 case
(plateforme 171, côté 15), entrée seulement. +0xB5 (0xCCF85) = outil de pose proposé (0x31xxx : si aucune voie autour).

### Pièces de voie = objets classe 0x12 (pas des types de case)
- Pose 0x29835(case, mode, modèle) : refus si case déjà une pièce, interdite (+3 & 8), propriétés 0x40, 4 ou 0x100.
  mode 2 → démolition 0x205D7. Voisins : pièce du même type de voie (+0x16 = 0xCCF84[modèle]) dont la forme
  (+0x0C) a un bout libre 0xB8BD8 ou vaut 0 → raccord (≤ 2). Sinon, si mode & 4 : une station (objet classe 4,
  état 6) voisine suffit. Nouvelle pièce : objet libre classe 0x12, +0x0C = 0xB8C11[raccords] (255 = invalide),
  +0x44 = forme dessinée, +0x0A = MSTA[0xB4397[type × 5] + +0x44], +0x79 = hauteur (reprise du voisin),
  +0x85 = attraction, +0x05 |= mode & 0xFC ; voisins raccordés : +0x0C = 0xB8C11[bit vers nous | bout libre].
  Puis 0x2A2F1(case, 0). Si la case n'a pas de type, elle devient 0x68.
- 0xB4397 (10 octets / type) : u16 1re animation, u32 pointeur vers les fiches de forme (train 0xB3E34,
  montagnes russes 0xB4041, monorail 0xB4280), u16, u16.
- Fiches de forme (25 octets) : +5..+0xC 4 u16 (animations des voitures par sens ?), +0xD..+0x10 accélération
  signée par sens (pentes), +0x11 sorties, +0x12.. décalages de hauteur. Formes 0-10 comme la rivière,
  11-18 pentes, 19-21 station.
- Hauteur +0x79 (0..14) : 0x2A2F1(case, ±1) monte/descend une pièce et propage le long de la voie (écarts ≤ 2,
  sinon pente) ; +0x44 = 0xB8C25[écart] ; son 0x80FE0(0, 9). Clic droit/gauche en mode voie (à confirmer).
- Ouverture (fiche, bouton 0x10) : 0x43689(attraction, 0) parcourt la boucle depuis la case devant la
  station (+0x12) ; coût = Σ (0xB5302[hauteur] + 0xCCF8A[modèle]) des pièces changées (+0xBE/+0xBD = dernière
  hauteur/forme payées) ; −(coût+1) si la boucle n'est pas fermée → on reste en pose. Sinon prélèvement 0x17
  et 0x41936 crée les voitures : +0x26 = nombre de voitures, chaque voiture = objet classe 0xE, état 8,
  posée sur la voie à la suite, +0x45 voiture de devant, +0x61 de derrière, +0x12 sens 0xB8FCC.
- Station état 6 (0x41F3D) : +0x32 = 0 embarquement 0x30B19 (un visiteur par voiture, +0x47) ; +0x32 = 4 : toutes
  les 8 ticks 0x31F95 fait descendre les passagers ; +0x32 = 1 → 2 au départ.
- Voitures : état 8 (0x420C7) attente en gare, passe à 10 quand la station a +0x32 = 2 (vitesse +0x0E = +0x13
  de la station) ; état 10 (0x42392) roule : vitesse de tête + 0xFiche[+0x0D + sens] (bornée 8..0xE0), virages
  à mi-case, bonheur du passager + 0xB531E[hauteur] + vitesse/16 + 4 ; forme > 0x12 → état 12 (looping, 0x42E06) ;
  sortie de voie → état 0x20 (déraillement, éjection 0x66189) ; retour à la station → état 8, +0x32 = 4.
  Monorail : état 0x22 (0x43BAA).

## Montagnes russes / train de l'ouest — étapes 1 et 2 faites (voie à plat)
- Pièces = objets CL_TRACK (classe 0x12) posés au centre de la case (PROVISOIRE : 0x185C1 garde la
  sous-position de la fiche libre ; au centre, les voitures tombent pile sur les rails), dessinées en
  premier dans leur rangée (couche basse, PROVISOIRE). Animation = 0xB4397[type] + forme.
- Pointeurs de 0xB4397 : stockés NON relogés dans MAIN.EXE (0x3E34…) → + base de l'objet (0xB0000).
- Ouverture : coaster_open = 0x43689 (boucle à deux marcheurs depuis la case devant la station,
  +0x12 de la station = 0xB48EC[orientation], posé par 0x2EBB7 ; le côté de la 1re pièce voisine ne sert plus que de secours) + 0x41936 (voitures).
  La 1re voiture se met sur la 1re pièce voisine NON terminale, sens 0xB8FCC[côté] : la voie doit
  LONGER la station (pas partir d'elle). Coût de la voie payé une seule fois (+0xBF).
- Station 0x41F3D et voitures 0x420C7 / 0x42392 reprises (vitesse de tête, virages à mi-case, arrêt
  quand la tête arrive à côté de la station, descente toutes les 8 ticks). Animation de la voiture
  = fiche[+5 + 2 × sens] (le passager est dans le dessin de la voiture).
- Pas encore : hauteurs et pentes (0x2A2F1), loopings (état 12), déraillement (0x20), monorail (0x43BAA),
  sons de voie (+0x15), mode « fermer → reprendre la pose » partiel.

## Montagnes russes — hauteurs faites (0x2A2F1, 0x1F205, 0x1DD27)
- Clic gauche sur une pièce (outil voie) = monter (0x29835 mode 1, pas le monorail) ; clic droit =
  descendre, et à 0 la pièce est retirée (mode 2 : 0x2A2F1(−1) = −1 → 0x2C6B8).
- 0x2A2F1 : hauteurs sauvées le long de la voie (deux marcheurs), pièce ±1 (0..14 sinon −1), puis pour
  chaque pièce visitée, selon sa forme +0x0C : voisins N et O « même hauteur », voisins E et S « écart ≤ 2
  s'ils sont droits (5/6), sinon même hauteur » ; pièce droite N-S : voisin N ramené à ±2, forme dessinée
  +0x44 = 0xB8C25[h(N) − h] ; E-O : voisin O, 0xB8C2F[h(O) − h] (écart −2..2 → 15,12,5,14,17 / 16,11,6,13,18).
  0x2A2B1 refuse de changer une pièce +5 & 4 → tout est remis et les pentes recalculées (−2).
  (Tranché : +5 & 4 est posé par 0x29835(…, 5) sur les 5 pièces de la station, voir « Stations à circuit ».)
- Dessin 0x1F205 : centre de case (+12, +8) ; pied fiche[+0] sur l'herbe / 0x400, sinon poteau fiche[+2]
  12 px plus bas ; un poteau par niveau (un de moins pour 12 et 15) ; voie à −(h + 1) × 12.
- Voiture 0x1DD27 : y − sx·fiche[+0x12]/256 − sy·fiche[+0x13]/256 + fiche[+0x14] − h·24 (SVGA, ÷ 2 ici).
  Accélération = fiche de la forme DESSINÉE (+0x44) [+0x0D + sens].

## Stations à circuit (rivière, circuit auto, montagnes russes, train, monorail) — 0x2EBB7 relu
- PAS d'entrée à poser à la main : à la pose, deux objets classe 6 sont créés d'office.
  - Entrée = objet 6 SUR la case de station (+0x30 du modèle = 0), sous-position (0x80, 0xFF), sens =
    orientation (+0x680 de la fiche joueur, 0..3, 2 au départ, +1 & 3 par 0x15FBD) ; animation : si +0x2E du
    modèle = 0x26A → 0xB7AE2[orientation] (618-621 : le bâtiment de la station), sinon 0xB7ADA[sens].
    La station elle-même n'a pas d'image (+0x24 = 0). L'état de l'entrée = mode (4/6/0x1C) : la file
    (0x28E5A) ne s'y raccorde que si l'entrée la regarde, et l'entrée ne se retourne pas.
  - Sortie = case station + 0xB7A45[orientation] (−1, +64, +1, +64), devient 0xAB ; +0x73 = cette case.
- Rivière / circuit auto (mode 4 / 0x1C) : la boucle doit être creusée AVANT ; la station se pose contre
  elle (depuis une case voisine au départ 0xB493A valide, on suit la boucle jusqu'à y revenir ; sinon
  message 0x354/4) ; chaque case de la boucle coûte +0xBA en plus du prix du modèle.
- Montagnes russes / train / monorail (mode 6) : les 5 cases 0xB7A47/0xB7A49[orientation] doivent être de
  l'herbe libre ; 5 pièces posées par 0x29835(…, 5) → drapeau +5 & 4 (hauteur bloquée), +0x12 de la
  station = 0xB48EC[orientation], fermée (+0x4B = 0), outil voie (10). (Remplace le PROVISOIRE précédent.)
- Remake : clic droit pendant la pose d'une station de montagnes russes = tourner (le jeu le fait par 0x15FBD,
  commande exacte non relue).

## Loopings, déraillement, bruits de voie — faits (0x29E03, 0x42E06, 0x1FEB5, 0x43A33, 0x1DD27)
- Objets « pièce spéciale » = modèles mode 6 sans emprise (+0x24 ≠ 0) : looping (texte 0xAF), plongeon du
  train (0x108) = 3 pièces droites E-O vers l'est ; tire-bouchon = 4 pièces droites N-S vers le nord. Même type
  de voie, même hauteur, pas bloquées (+5 & 4). Tête 0x13 / 0x15 (animation +0x24, +0x90 = +0x26,
  +0x80 = +0xB2 images : 20 / 10 / 7), les autres 0x14 / 0x16 sans image. Prix du modèle (prélèvement 0).
- Voiture qui entre sur une pièce > 0x12 : état 12, chaînée sur la tête (+0x7A), +0x7C image (0 en avant,
  +0x80 − 1 en arrière), +0x14 = 0x40 / 0. 0x42E06 : +0x14 −= vitesse de tête ; à chaque 0x40, image ± 1 ;
  la tête (voie type 2) perd 0xB4E90[image × 256 / n] × 13 / 256 de vitesse : trop lente, elle redescend
  en arrière. Sortie : 3 cases plus loin (E-O) ou 4 (N-S), état 10, puis les voitures suivantes se recollent.
- Dessin 0x1FEB5 : la tête dessine le looping puis, pour chaque voiture dedans, l'image n° +0x7C de +0x90
  (si la 1re voiture a un sens > 1, sinon de +0x0A). Train (type 1) : + animation 0x2DC/2.
  Remplacement du passager selon son type (0xB9A78) dans le looping : porté depuis (game.c).
- Déraillement (0x42392 sans pièce sur la nouvelle position, typiquement un virage pris trop vite) : état 0x20,
  +0x98 = hauteur × 0x18 + 0x11 si une pièce est derrière ; 0x43A33 : la voiture file tout droit, tombe
  (+0x14 += 3 tous les 4 ticks) et laisse un cratère (type de case 0x28). Passager éjecté par 0x66189(2…) (porté
  depuis : peep_eject, vol puis retombée, voir « Éjection »). Places de la station −1.
- Sons : fiche[+0x15 + sens] joué « une fois à la fois » tant que la voiture roule (à l'écran) ; 0x13 à l'arrêt en gare.
- Retrait (0x2C6B8 / 0x2C913, relus le 26 novembre 2026) : case interdite (+3 & 8) → rien. Pièce de looping (forme > 10)
  → 0x2C913 seul : pièces redevenues droites (6 E-O / 5 N-S, forme dessinée idem), compteur du modèle −1, J+0x37 −= prix,
  pas de remboursement ; la pièce reste. Pièce ordinaire : pour chacun de ses deux raccords, un voisin en looping est
  d'abord défait, puis le voisin perd le raccord ; 0x2A2F1(voisin, 0) recalcule les hauteurs depuis chaque voisin ;
  puis la pièce est effacée. La pose 0x29E03 fait J+0x37 += prix (repris) et J+99[modèle] + 1 (fiche du joueur, non
  reprise). Test OTP_UNLOOP=1 / 2 (headless) : voisin retiré → looping défait, boucle ouverte ; pièce du looping
  retirée → 3 pièces droites, la boucle rouvre ; compteur 1 → 0, J+0x37 −40 000.

## Interface « Platinum » (Mac OS 9) et nouveautés de la recherche (12 novembre 2026)
- ui.c : relief (ui_bevel / ui_frame), boutons Platinum (contour noir arrondi, relief, enfoncé gris ;
  style 1 = bouton par défaut avec anneau), onglets (ui_tab), fenêtres (ui_window_chrome : ombre, barre de
  titre rayée, case de fermeture à gauche). Palette COL_* claire (texte noir).
- game.c : fenêtres déplaçables par la barre de titre (positions mémorisées par fenêtre, id 1-7).
- Bug « bruit de recherche sans nouveauté » : la recherche débloquait aussi des équipements absents du menu
  du remake (haies, murs, barrières, lac, fontaine : outils 1 / 12 / genre 4, à relire), et rien n'annonçait
  la nouveauté. Ajout d'une fenêtre « Nouvelle attraction / boutique / équipement » (file World.news).

## Équipements — faits (0x287D8, 0x2B955, 0x412E0, 0x40E92)
- Haies / murs / barrières (outil 1) = TYPES DE CASE : herbe libre ; voisins de la même famille (propriétés
  du type de base communes, bit 1) ; type = base (+0x26 du décor) + 0xB8BA0[raccords] ; les voisins prennent
  le bit tourné vers la nouvelle case (0xB4980 forme → raccords). Retrait 0x2B955 : les voisins perdent le bit.
  Tranché (26 novembre 2026) : gratuits. Ni 0x287D8, ni la commande 2 (posée en 0x1767C, jouée en 0x2CE0F : une case,
  ou une ligne entre deux coins, son 6), ni 0x47268 ne prélèvent ou ne regardent l'argent. Le remake refusait la pose
  quand l'argent manquait : retiré. Payés en catégorie 2 : arbres et petit décor (0x40DA6), lac (0x412E0).
- Lac (outil 12) : 0x412E0(case, 0xB8, …) : 9 cases sans objet, herbe ou lac ; centre = 0xB8 ; les 8 voisines
  = 0xB8 + table[(forme A & masque A) | (forme B & masque B)] (0xB8F44 : case, voisins A/B, masques, table
  0xB8F9E ou 0xB8FAE ; forme 15 = herbe). +0x7E de la fiche = cases de lac ; prix du lac (décor) si ce
  nombre augmente. Démolition : 0x412E0(case, 0, 1).
- Fontaine (outil 15, genre 4) : objet 0x18 comme les toilettes, état = genre, 6 cases (0xB8FBE) libres
  devenues 0x67 ; animation du décor, avancée toutes les 16 ticks (0x1C22A).

## Monorail — fait (0x44439, 0x447E3, 0x41936 texte 0xDB, 0x44208, 0x420C7 type 3, 0x43BAA, 0x449FF, 0x30C65)
- Voie type 3 sans hauteur ; plusieurs stations sur la même boucle. Ouverture : 0x44439 parcourt la boucle
  depuis la pièce devant la station, chaîne les stations voisines (+0xC0 1re, +0xC2 suivante, +0xC4 virages
  comptés par 0xB8FD0 : forme 1 → −1, forme 3 → +1) ; +0x26 de la 1re = pièces / 20. 0x447E3 : voie payée
  une fois (+0xBF), pour chaque station (+0x26 / nombre de stations) + 2 voitures ; sens de départ inversé
  si +0xC4 ≠ 0 ; la 1re voiture attend (état 8), les autres roulent (0x22, vitesse 8).
- Voiture 0x43BAA : chacune roule seule à sa vitesse ; une voiture sur la case suivante → on attend, et si
  elle est arrêtée (8) elle repart ; virages à mi-case ; à côté d'une station : arrêt (8), station +0x32 = 4.
- Station 0x44208 : +0x32 = 4 → toutes les 8 ticks un passager de la voiture voisine descend (0x449FF) ;
  vide → 0. +0x32 = 0 → la tête de file monte dans la voiture voisine arrêtée (0x30C65) ; 2 passagers →
  départ (0x31ED3, usure). 0x420C7 : voiture en gare + station à 2 → elle repart, et la station se libère
  si +0x30 < +0x26. Les passagers descendent à la station suivante.
- Dessin : animation de la fiche type 3 [+5 + 2 × sens], à −0x18 (÷ 2) au lieu de la hauteur.

## Éjection et accidents (0x66189, 0x65A20, 0x253BD, 0x28752, 0x65E3D, 0x664F1)
- 0x66189(type, visiteur, source, vitesse) : rnd(3) → 0 = état 50 (anim 17, 0–4 rebonds), sinon 68/70 (anim 15). vitesse = v*2+16.
  Hauteur de départ : type 0/5 → 0x48 (y += 0x200) ; 1/2 → hauteur pièce*0x18+0x30 ; 3 (bateau) → 0x48. vz = rnd(10)+10, g = −1.
- Vol (0x253BD) : déplacement + intégration z ; à l'atterrissage rebond (anim 16, vz inversé, g doublé) ou disparition si pas d'herbe / état 70 ; sinon état « au sol » (anim 3) → départ du parc, bonheur −1000 (0x28752).
- Park +0xA1 = compteur d'éjectés.
- 0x65E3D (rivière/karts) : usure > 0x47 et rnd((6 − vitesse)·−20 + 256) == 0 → rivière : 50 % éjection type 3, sinon le bateau coule (variante 2) ; kart : tête-à-queue (variante 2, sens figé en +0xC5, rotation 0xB48F4).
- Kart hors piste en tête-à-queue : s'il percute (props / objet) → débris 0x664F1 (anim 0x496/2) + éjection type 5 du pilote et des visiteurs des cases voisines.
- Destruction d'attraction (0x6662D) : éjection type 0, vitesse 5 ; déraillement montagnes russes : type 2, vitesse de la voiture.
- PROVISOIRE : dessin du vol à y − z/2 ; table de rotation du tête-à-queue réduite à {1,2,3,0}.

## Corrections après vérification (agent de vérification)
- 0x65E3D : le même tirage sert au modulo (toujours pair) puis au « & 1 » → la branche « bateau qui coule » n'est jamais prise ; le bateau éjecte toujours. (Remplace les « 50 % » ci-dessus.)
- 0x258D9 : la rotation du tête-à-queue {1,2,3,0} est confirmée (n'est plus PROVISOIRE).
- 0x42392 : au déraillement, le train est recousu (la voiture suivante devient tête).
- Atterrissage : anim emplacement 9 + 2 images (et non 3).
- (Portés depuis : 0x65F71, accidents des manèges classiques usés ; états 0x24/0x26 de 0x6662D.) Détail : re/VERIF.md.

## Corrections issues de l'audit du code original (re/AUDIT_ORIGINAL.md)
- 0x65D25 : éjection dans un virage (forme dessinée 1..4, usure station > 17, hasard & 63 = 63, |vitesse de tête| > 0x23) → type 1. Implémentée.
- 0x42392 : bonheur = 0xB531E[hauteur] + (octet +0x13 NON signé >> 4) + 4.
- 0x2789A : la pause a lieu même sans nouvelle animation ; « fatigué » sans condition sur le réglage ; variantes +0x5A via 0xB4B3C (lue dans MAIN.EXE) ; situation 17 strictement entre les seuils.
  (Repris depuis : 0x243DD remet +0x5A à 0 au retour sur une allée, queue_walk.)
- 0x2B955 : haies, murs, barrières gratuits.
- 0x2C913 : retrait d'un looping → compteur du modèle −1, aucun remboursement (total dépensé non suivi dans le remake).
- 0x2C2EC : 0xB49C1 lue pour les formes 0..17 (ponts).
- 0x1F205 : formes 12/15 : un poteau de moins mais voie à −(h+1)×12. 0x1DD27 : tremblement des voitures si usure > fiabilité.
- Vol : état 50 → z/2, états 68/70 → z/4 (PROVISOIRE : agrandissement 0x67182 non repris).
- 0x613CA : arrêt de bus cherché sur les 4 voisines seulement.
- 0x18B92 : générateur d'origine (× 0xBB40E62D, (graine >> 8) & 0x7FFF). PROVISOIRE : graine initiale.
- 0xB48F4 (tête-à-queue) lue dans MAIN.EXE.

## Nouveautés de la recherche (0xD7768, 0x4E359, 0x15FBD)
- À chaque nouveauté : son RESRCH + drapeau 0xD7768 → le bouton Recherche clignote (horloge & 15 > 7) jusqu à l ouverture de l écran de recherche.
- La fenêtre d annonce est un ajout du remake, désactivable dans le menu Pause (« Annonces »), réglage enregistré.

## File d attente (0x243DD)
- Un visiteur qui rejoint la file se met à la place de celui qui attend (état 12 sans suiveur, sur la case où il entre), sens inverse, puis recule de 0x60 en suivant la forme de la file (sorties 0xB49C1 sans le côté d arrivée, choix 0xB4970) : la file suit les virages. Il se retourne ensuite vers l avant.

## Bus : correction
- Retour de la recherche de l arrêt à distance 2 : sur DEMO.GY l arrêt est en (32,59), le bus en rangée 61 (l audit supposait (x,60)). Avec la distance 1 le bus ne s arrêtait plus et repassait sans fin.
- BUSCOME / BUSAWAY : une seule fois par passage (drapeaux 2 et 4 du bus) ; franchissement de x = 36,0x80 testé (images sautées en 2x/4x).

## Mixeur des bruitages
- Bug corrigé : position 16.16 sur 32 bits → retour à 0 après 65 536 échantillons (≈ 3 s à 22 050 Hz) ; tout son plus long (BUSCOME, BUSAWAY, ~4 s) bouclait sans fin. Position sur 64 bits.

## Objets portés et bruits de vente (0x1D087, 0x1CE56, 0x1CE36, 0x2641F)
- Dessin du visiteur : pour chaque bit de +0x52 (objets possédés), animation 0xB53A2[bit] (bits 0..8) avancée de (+0x8C % 4) images, au même point que le visiteur ; +0x8C +1 tous les 8 tops.
- Vente (0x68616) : +5 |= 1. Dessin, table d états 0x1C9EE / sauts 0x1CA0F : état 24 et +5 & 1 → CASH (0x10, 0x80FE0) ; 0x2641F efface le bit au premier pas.
- État 78 (toilettes) : +0x14 = 1 → FLUSH (0x14).

## Sens uniques (0x2B576, 0x1BB7A)
- Pose (outil 0xD) : allée simple (propriété 2, sans drapeau 8) ; 1er clic → drapeau 0x20 (sens = bits 6-7 déjà présents), clics suivants → sens + 1 & 3. Gratuit.
- Dessin au sol : bit 5 des drapeaux de case → anim 0x4AE/2 + sens, à (+16, +8) de l origine de la case.
- Retrait : clic droit dans la vue → ordre 0x24 (0x2DAF7) : case à sens unique → drapeau 0x20 effacé seul (& 0xDF, le sens
  reste en bits 6-7 et ressert à la pose suivante), sinon démolition 0x205D7. Le remake effaçait aussi le sens : corrigé.
  Remake : vignette « Sens unique » dans Allées ; avec cet outil, le clic droit retire aussi la flèche en thème OTP.
- Toilettes / fontaine (0x40E92, ordre 0x1C posé en 0x17441, joué en 0x2D8BB) : ni prélèvement ni vérification de
  l'argent (le remake refusait la pose sans argent : retiré). K+0x83 (toilettes) + 1 seulement si une allée touche
  les toilettes (c'est aussi là que le sens et +0xDC sont posés) ; le remake comptait toujours : corrigé.

## Dessin des déchets (0x1BB8A)
- Drapeaux de case bits 0-2 : déchet k = anim 0x252/2 + k, dessiné à (x + (case + type + 16k) % 24, y + (case + 16k) % 16) de l origine de la case (case = y·64 + x). Remplace les points provisoires.

## Fin d animation (0x638EF et autres)
- Le jeu avance d une image puis teste +5 & 1 de la NOUVELLE image (marque la 1re image du cycle). anim_step testait l image quittée : toute animation à jouer une fois (ramassage 300 du nettoyeur, réparation, vomi…) finissait dès le premier pas. Corrigé.
- Ramassage (0x6386F) : état 28, image = suivante de la 1re de l anim 300 (28 images, une par top).
- File : sorties d une case de file = 0xB49D3[forme] (et non 0xB49C1) ; au bout de la file le suiveur recule tout droit ; jamais rangé derrière un de ses propres suiveurs.

## Conseiller (0x5CBDB)
- Textes : groupe LANG 7 (n° = message). Règles : table 0xBA144, 12 octets (n° u16, ?, A u16 en +3, B u16 en +5, compteur +7, date +8), lues dans l ordre.
- Une règle déjà dite se tait tant que A × compteur × 1024 / (maintenant − date) > 20 ; le message courant reste au moins 200 tops, puis jusqu à B tops s il est toujours vrai.
- Prix d entrée : P+0x2C0 = accueil du prix en % (0x67CD4) ; tranches : 9 (< −99), 8 (−101..0), 10 (1..25), 11 (26..50), 28 (51..75), 26 (76..100), 27 (101..125), 18 (126..150), 17 (151..200), 16 (201..300), 15 (> 300) ; 14 = entrée gratuite.
- Branchés : 6 stocks (< capacité/10), 7 et 24 visiteurs perdus, 19 saleté > 64, 20 boutiques < attractions/8, 21/22 argent et prêts, 25 attraction conseillée (excitation max, abordable), 31 artistes < visiteurs/128, 34 file longue (PROVISOIRE : ≥ 12).
- (Mise à jour) Toutes les règles de la table sont branchées : 3, 13, 23, 29, 30, 35 (« règles restantes » plus bas),
  2 (achat d'actions par un rival) et 12 (aide de la souris, section du 21 novembre) ; 33 ne se déclenche jamais dans le
  jeu d'origine. Le conseiller est appelé à chaque image de jeu (0x11E93 / 0x14225).

## IA des visiteurs — transcription fidèle (0x22E22, 0x2293A, 0x22BA6, 0x2276C, 0x22834, 0x349EB, 0x243DD, 0x2641F, 0x25339, 0x68149, 0x672A5, 0x277E1)
- 0x349EB (chemin) transcrit pas à pas : ligne droite gloutonne (axe le plus long), case libre = hors masque ou allée ; sinon on prolonge la droite (≤ 0x96) jusqu'à une case libre, puis deux palpeurs main gauche / main droite (≤ limite pas) ; le premier qui l'atteint fixe le côté (+5 0x10 / 0x20) et la case de sortie (+0x71). En contournement : sens + ∓1 puis rotation jusqu'à une case libre ; si la diagonale est hors masque, on lâche le mur. Retours 0-3, 4 (arrivé), −1, −2.
- 0x22E22 (marche, état 8) dans l'ordre : déchet (+0xC7 → 0 : drapeaux |= +0x63 si aucun déjà posé et allée, saleté +1 ; vomi → état 0x3E, son 0x0D) ; 0x2789A ; humeur ; pas = 256/vitesse ; temps de partir (séjour ≥ réglage·2000, > 11999, inactif > 4000, parc fermé) → état 0x40 vers l'arrêt ; hors allée → égaré ; case à sens unique → on suit son sens et rien d'autre ; voisines : 0xED (sortie, seuil 8000), puis (sauf l'arrière) portail (dehors seulement), boutique (+ bulles 0x21E/0x227 si déjà servi, +5&2 les saute une fois), entrée d'attraction sans file → état 0x4A, bout de file (0x280E4) → état 10, toilettes (pleines/sales → choix terminé), fontaine/décor (0x277E1), sens unique opposé → sortie interdite ; sorties 0xB4990, table 0xB533A ou tirage ; panneaux.
- 0x277E1 : décor outil 7 → bonheur + prix/16, +0x96 = horloge >> 7 ; fontaine (outil 0xF, n° 0x143) → +200, +0x75 >>= 1, séjour −1000, une fois (+5 & 8).
- 0x2293A (égaré), 0x22BA6 (vers l'arrêt, puis voisine 0xED au hasard, état 0x1E ; enfermé → 0x20 ; devant le portail le contournement est lâché une fois), 0x2276C (coincé : toutes les 50, bonheur = seuil, masque 0x29C1), 0x22834 (cible ±3 cases ou départ), 0x2641F (retour de boutique, pas = (0x180 − sous-y)/vitesse, tel quel).
- Compteurs remis à 0 à chaque top (0x21681) : +0x634 coincés, +0x632 égarés, +0x630 partants (servent au conseiller : 7, 24, 32).
- 0x25339 (vomi) : image suivante 3 tops sur 4, fini sur l'image marquée. 0x68149 pose toujours la bulle du refus. 0x672A5 : deux tirages au hasard inutilisés à la descente d'attraction ; toilettes comptées seulement en état 2.
- 0x243DD (file) : décision au centre exact ; 0xB49D3[forme] moins l'arrière (0xB491C) ; 0xB4B14[masque] = sens vers l'entrée ; tête de file si libre et ouverte, sinon demi-tour ; bout de file → retour à la marche (+0x4C) ; hors file → égaré.
- PROVISOIRE : décors de la carte d'origine (arbres sans modèle) non admirés ; direction de contournement d'un visiteur qui traverse des suiveurs dans la file ; recul d'un suiveur en bout de file (continue tout droit) ; mur du portail du remake.

## Points PROVISOIRE tranchés
- Portail : le mur d'enceinte propre au remake (side_mask) est retiré ; le chemin des partants suit seulement 0x349EB (plus de carte de distances).
- File (0x243DD) : un suiveur qui recule jusqu'au bout de la file s'y arrête, tourné vers l'arrière, en état 10 ; un visiteur qui croise des visiteurs rangés ayant déjà un suiveur prend le sens du plus avancé et les longe ; le recul se fait par pas de +0x13 (vitesse).
- Éjection (0x2540F) : cible = arrêt, trois rangées plus haut, colonne ∓ 1 ; le visiteur éjecté est retiré de la liste des passagers.
- Kart : il percute si propriétés ≠ 0 ou autre objet sur sa case, rien d'autre.
- Monorail : fermeture de toute la ligne (0x448BA, bouton fermer ; la démolition ne retire qu'une station, voir 0x31748) ; sortie de voie (0x43BAA) : vitesse + (0xBECAC & 3) + (horloge & 3), chute = hauteur × 0x18 + 0x11 et premier passager éjecté seulement s'il y a une pièce derrière.
- Hasard : graine 0xD3AF4 = 0x7FBE5 au lancement (0x12452), jamais réinitialisée ensuite.
- Conseiller : appelé à chaque image de jeu (0x11E93 / 0x14225).
- Fiche du parc (0x6E7E6) : +4 = (2 − d)·40 + 100, +6 = (2 − d)·15 + 25, +8 = (2 − d2)·20 + 104, +0xA = 16, +0xB = 128, +0xD = 10 ; d = 0xD66F5, d2 = 0xD66F2 (deux réglages du formulaire de nouvelle partie ; le remake n'en a qu'un).
- Recherche, domaine 5 (0x53F13) : au plus 8 fois par passage, points −40 ; niveau +0x4A (max 19) +1 → bus +1 (capacité 0xB78CC, prix 0xB787C, cat. 20) car 0xD7763 vaut toujours 1 ; entrepôt +0x4E (max 19) +1. Tables bus / entrepôt : 20 niveaux.
- Découvert (+0x1AD) : jamais écrit dans le jeu → 0.
- Arbres : la carte du remake n'en contient aucun au départ ; seuls les décors posés existent, et ils sont admirés (0x277E1).
- Restent PROVISOIRE : calages de dessin (bus, voitures, voies, plateformes, agrandissement des éjectés), minuteur de la musique, choix du pays, libellés des deux réglages de difficulté.

## Tournée du nettoyeur (0x62FEA, 0x63A85, 0x64641, 0x645AD, 0x64387, 0x648D3, 0x64940, 0x64AC7, 0x64CF5, 0x63E5D)
- Fiche : +0x9C = 8 cases u16 (−1 = fin), +0xAC indice suivi, +0xAD indice d'aperçu, +0xAE/+0xAF case de retour, +0xB0 dernier point atteint en aperçu.
- État 24 : tournée non vide → état 48, point 0. État 48 (0x63A85) : toilettes sales voisines → état 38 puis reprise ; chemin 0x63E5D (portée 0x32) vers le point ; arrivé ou impossible → point suivant (retour à 0 après le dernier ; tournée vidée → état 24) ; ramassage sur chaque case sale (0x6386F).
- 0x63E5D : variante de 0x349EB qui ne marche que sur les cases de propriétés & 0x1A (allée, file, entrée) et longe le bord jusqu'à la case de sortie.
- Désigné par le joueur (bouton 0x10 → +5 |= 2 en état 24, 28 ou 48) : 0x645AD → état 44, état / sens / case mémorisés. États 44/46/50 (0x64641) : il parcourt la tournée à la vitesse 0x80 pour la montrer ; plus sélectionné → état 50, retour à sa case, puis état mémorisé, vitesse 0x10.
- Bouton 0x15 : état 44 ↔ 46 (outil 0x14, tracé) ; bouton 0x11 : tournée effacée. Clic en tracé (0x64CF5) : case de propriétés & 0x1A → premier emplacement libre ; au 8ᵉ point le tracé s'arrête.
- Dessin (0x64940) : cases reliant les points, obtenues en faisant marcher le chercheur de chemin de l'employé ; point visé clignotant ; case sous le curseur en tracé.
- Remake : le clic droit ou Échap termine le tracé ; marqueurs dessinés en contours de case (le sprite d'origine n'est pas repris).

## Conseiller : portrait d'origine et règles restantes
- Portrait : MREQ-0 n° 20 (31 × 37), dessiné en bas à gauche de la vue (0x5E2C5) ; bulle : HPANEL-0 n° 81 (gauche), 82 (milieu répété), 83 (droite) ; visages du bonheur : HPANEL-0 n° 26-28. Fichiers facultatifs : sans eux, bouton et bandeau dans la barre d'outils.
- 0x68E34 (statistiques du parc) : +0xAE bonheur moyen, +0xB2 / +0xB4 faim / soif moyennes, +0xB6 argent moyen, +0xBA inactivité moyenne, +0xBE séjour moyen (visiteurs dans le parc) ; +0xA5 = attraction dont +0x3A (tours) > 64 ; +0xE0 = nombre de boutiques ; B+0x61C[modèle] = exemplaires.
- Règles ajoutées : 3 (attraction dangereuse = fiche +0xA5), 13 (commande : délai − écoulé < 200), 23 (tel quel), 29 / 30 (prix d'une boutique : jeux I = (attrait + 32·chance − 227 + V/8) / 2 ; autres I = V × (100 + T + ((qN + qB)·8 + S/16) / 2) / 100, S = +0xB6 ; écart I − prix ; 30 relit les valeurs calculées par 29 au même passage), 34 (file moyenne ≥ 26), 35 (séjour moyen > 7500).
- Branchées depuis : 2 (un rival achète des actions, 0x5CE80) et 12 (aide de la souris) ; 33 ne se déclenche jamais dans le jeu (case vide). PROVISOIRE : champ +0x28 de la règle 34 pris pour la file.

## Nouvelle partie : formulaire et carte du monde (0x576FE, 0x56xxx, 0x575A7, 0x32186, 0x6E7E6)
- Formulaire : table 0xB9FA4 (19 o. par rangée : libellé, x, y, nombre de choix +0xF, premier choix +0x11), libellés LANG groupe 22 (0x16) : nom, surnom, âge, sexe, nom du parc, Simulation (Simple / Sim. / Globale → 0xD66F1 = mode), Visiteurs (Heureux / Normaux / Râleurs → 0xD66F2), Niveau de départ (Facile / Moyen / Diff. → 0xD66F5 = argent 0xB7F7C), Concurrents (Aucun / 4 / 10 / Tous → 0xD66F6), Force (Faibles / Moyens / Forts → 0xD66F7), Déjà joué (Oui / Non).
- Valeurs au lancement (0x19EEE) : mode 2, niveau 1, le reste 0. 0x19EEE appelle 0x1A2CA puis 0x6E7E6 : c'est 0x6E7E6 qui pose les seuils du parc du joueur : content = d2·50 + 200, mécontent = d2·50 − 200, +8 = (2 − d2)·20 + 104 ; bonheur initial d'un visiteur = (2 − d2)·50 (0x11062).
- LANG : le fichier a 26 groupes (~1 200 chaînes) ; le chargeur du remake en coupait la fin (groupes 22 à 25).
- Pays (0xB7B38) : +0x11 climat (bits → LANG 21 n° 24 + k, aucun → 23), +0x12 terrain (bits → 29 + k, aucun → 28), +0x1B difficulté (LANG 6 n° 103 + v), +0x14/+0x16 position sur la carte d'origine. Fiche (0xB9EE0) : prix (0 → « gratuit »), difficulté, populations × 100 000, inflation et intérêt « %d.%02d% », économie (LANG 21 n° 18 + v), années sans impôts, impôts « %d.%02d », climat, terrain, propriétaire.
- Achat (0x32186) : prix × 100 000 retiré de l'argent de départ ; repère 0x575A7 : libre et abordable / trop cher / possédé. Au départ (100 000 à 200 000), seul le Royaume-Uni (gratuit) est abordable.
- Remake : carte du monde redessinée (worldmap.c : continents en polygones, projection équirectangulaire, pays placés à leur position géographique), formulaire en fenêtre Platinum. Concurrents : réglages gardés, parcs concurrents non simulés. Âge, sexe et « déjà joué » non repris.
- Correctif : la file faisait avancer un visiteur déjà monté dans une attraction (maillon périmé), qui remontait une deuxième fois : liste des passagers en boucle et jeu figé. La file n'avance plus que les visiteurs qui attendent.

## Ce que change le mode de jeu 0xD66F1 (0 Simple, 1 Sim., 2 Globale/Business) — relevé des 44 accès [E]
- **Simple seulement** : pas d'intrus ni d'événements aléatoires (0x12B1F, test ≠ 0 avant 0x4C592) ;
  budgets de recherche non réglables (0x51780 : clics ignorés si mode 0) ; un panneau grisé en plus (0x51780, 0x7C16C).
- **Sim. et Globale** (mode ≠ 0) : **négociations** déclenchées par 0x12B1F → écran 0x44EA5 (sprites MNEG / MHAND) :
  - 2 = salaires du personnel : tirage hasard(0x800) ≤ 8×P+0xC4 + P+0xC2 + 8×P+0x21 + 2×0xD668C + P+0x48/8 ;
  - 4 = prix des marchandises : après 36 000 ticks, 24 000 depuis P+0xE1 et 12 000 depuis P+0xC6, s'il y a des boutiques
    (P+0xEC + P+0xF8) ; tirage hasard(0x800) ≤ 8×(P+0xEC + P+0xF8) + 8×P+0x21 + 2×0xD668C + P+0x4B/32 ;
  - désaccord en cours : B+0x682 (grève) ou B+0x683 (commandes bloquées) → l'écran revient toutes les 1 000 ticks.
- **Simple et Sim.** (mode ≠ 2), fin d'année 0x7401C : pas de recherche pour les nouveautés ; une attraction
  (table 0xCCEF2, coût +0x88, drapeau +0xA3) ou une boutique (0xD3C84, coût +0x42, drapeau +0x44) devient disponible
  dès que coût / k ≤ années écoulées, k = 6 en Simple, 3 en Sim. (le bit 2 force l'arrivée). Écran 0x35F21(0x12) à chaque nouveauté.
  Dans les modèles lus par le remake (enregistrements qui commencent 0x22 plus tôt) : +0xAA et +0x64.
- **Globale seulement** : un concurrent IA joue à chaque tick après 2 000 (0x49B5B, fiche (horloge % 1000) % 25) ;
  prêt de départ = argent/2 (0x1A2CA) ; stock consommé à chaque vente (0x68616) ; cours annuel des actions (0x4ADE6) ;
  classement des concurrents dans les récompenses (0x76FA3) ; une zone cliquable en plus dans l'écran 0x4B56C (x 0x1B7..0x226) ;
  intrus voleurs de boutique (0x4C9DD, cases à bit 0x100).
- Remake : auto-arrivée hors Business et budgets bloqués en Simple faits ; négociations, concurrents et bourse restent à faire.

## Négociations et grève (0x12B1F, 0x44EA5, 0x46F27, 0x3502B / 0x35208 / 0x3542D) [E]
- **Déclenchement** (0x12B1F, toutes les 64 ticks après 24 000, mode ≠ 0) :
  - désaccord salarial en cours (B+0x682 ≠ 0) → nouvel écran 2 dès que horloge − 0xD3BB0 > 999 ;
  - sinon désaccord commercial (B+0x683 ≠ 0) → écran 4 dès que horloge − 0xD3BAC > 999 ;
  - sinon, si horloge ≥ 36 001, horloge − P+0xC6 ≥ 24 001, horloge − P+0xE1 ≥ 12 001 et P+0xC2 (employés) ≠ 0 :
    écran 2 si hasard(0x800) ≤ 8×P+0xC4 (licenciés) + P+0xC2 + 8×P+0x21 + 2×0xD668C + (P+0x48 octet)/8 ;
  - sinon écran 4 si horloge > 36 000, horloge − P+0xE1 > 24 000, horloge − P+0xC6 > 12 000,
    P+0xEC + P+0xF8 ≠ 0 (boutiques de catégorie 1 et 2, comptées à la pose 0x169xx) et
    hasard(0x800) ≤ 8×(P+0xEC + P+0xF8) + 8×P+0x21 + 2×0xD668C + P+0x4B/32 (taille de l'entrepôt).
  - Écran ouvert depuis 0x12B1F (sauf écrans 0x32 et 0x4C).
- **Écran 0x44EA5** (sprites MNEG, palette MNGPAL, main MHAND) ; valeurs en dixièmes de % :
  - plancher 0xD77F8 = −150, ou 25 × désaccords − 75 (au plus 0) ; plafond 0xD7800 = plancher + 500 ;
    0xD77EC = plancher + 400 ; demande 0xD7804 = plafond ; offre 0xD77FC = plancher ;
  - minuterie 620 images (−1 par image) ; chaque fois que minuterie/62 change, tour de l'adversaire 0x46F27(minuterie/62) ;
  - souris maintenue à gauche / à droite de la barre : offre −2 / +2 par image (bornée) ; offre ≤ demande ;
  - **accord** quand demande ≤ offre (et l'aiguille de l'adversaire arrivée) ; **échec** quand la minuterie atteint 0.
  - Visages : 6 paliers de 100 − (demande − offre) × 100 / (plafond − plancher) : 21, 41, 56, 71, 86.
- **Tour de l'adversaire 0x46F27(t, écran)** : k = (6 − t)/2 si t < 5, sinon 0 ;
  d = offre − offre du tour précédent ; humeur 0xD7808 (0..8, jamais remise à 0) : +1 si d ≤ 0, −1 si d > 0 ;
  a = |d| × 128 / 500 borné à [−2, 5] ;
  k += hasard(8) + 10 + 2a − 14 − humeur/2 + ((demande − offre) × 128 / 500) / 32 ;
  indice I = P+0xCA (salaires) ou P+0xE5 (marchandises), 100 au départ : I < 100 → k −= (100 − I)/16 + 1 ; I > 100 → k += min(4, (I − 100)/64) ;
  k −= 2 − désaccords/2 ; offre > plancher + 400 → k += 4 ;
  demande −= k × 500 / 128, bornée à [offre, plafond].
- **Accord salaires** : salaire de chaque type (+0x24 de 0xD35C0) × (1000 + offre)/1000 ; P+0xCA idem ;
  P+0xC6 = horloge ; grève levée (B+0x681 = 0) ; grévistes (58, 60) → 62 ; B+0x682 = 0.
  Messages : 542 (baisse), 545 (gel), 543 + 544 (hausse), puis 546 mécaniciens (B+0x617), 547 nettoyeurs (B+0x615),
  548 artistes (B+0x613 = plus petit salaire des types d'état initial 2).
- **Accord marchandises** : P+0xE5 et P+0xE1 ; pour chaque modèle de boutique : sans stock (+0x45 = −1) et
  +3 ≠ 8 → +0x2B et +0x2D × facteur ; avec stock → prix unitaire du stock (0xD3C02) × facteur,
  +0x2B = ce prix, +0x2D × facteur. Messages 550 / 552 / 551 ; B+0x683 = 0.
- **Échec salaires** : P+0xC6 = horloge, B+0x681 = 1 ; chaque employé (sauf état 60 ou bit 8 de +5) : +0x4D = case
  actuelle, état 58 ; B+0x682 + 1 ; 0xD3BB0 = horloge. Messages 553 + 554.
- **Échec marchandises** : P+0xE1 = horloge, B+0x683 + 1 (commandes de stock refusées, 0x79A04) ; 0xD3BAC. Messages 555 + 556.
- **Grève** : 58 marche vers l'arrêt (B+0x2CA) avec 0x349EB(0x32, 0x39C5), arrivé → 60 ; 60 : arrivé à l'arrêt → cible x ± 8
  (hasard(16) − 8), sinon retour à l'arrêt ; 62 : retour à +0x4D puis état initial du type (+0x2C), minuteries 400.
  Embauche pendant une grève → état 58 d'emblée.
- **Conjoncture 0xD668C** (7 au départ, 0x1A2CA) : fin d'année = Σ prêts des parcs / 400 000 + 3 − hasard(6), min 1 ;
  puis P+0xCA −= indice × 100 / 128 pour chaque parc. P+0xC4 = licenciements cumulés.
- Remake : écran refait en fenêtre Platinum (mêmes règles, boutons maintenus et flèches du clavier) ; humeur affichée
  en mots au lieu des visages.

## Concurrents — premier relevé (0x6E7E6, 0x6EE22, 0x7085C, 0x49B5B, 0x7401C) [E sauf mention]
- **Formulaire** : cas 8 = Concurrents → 0xD66F0 = table 0xB7F88 {0, 4, 10, 25} ; cas 9 = Force → 0xD66F6 ;
  cas 10 = « Déjà joué ? » → 0xD66F7 (NON → didacticiel 0xBA0F8 = 0). Corrige la note précédente (F6/F7).
- **Fiches joueurs** 0xD3B00 (25 × 0x222) copiées au lancement depuis le modèle 0xBA840 de MAIN.EXE :
  +2 n° de parc, +6 capital de base (100 000), +0x1A..+0x1F traits de l'IA (petits entiers 0..4 sauf +0x1D 5..60),
  servent d'indices dans ~30 tables 0xBDxxx / 0xBExxx [type×5 + niveau] ; +0x9D = +0x1B d'origine.
- **Arrivée des concurrents** (0x7401C, fin d'année) : si le nombre de fiches actives (1..24) < 0xD66F0, on en marque
  au plus 4 de plus en type 7 (à créer), puis 0x6E7E6 les crée : pays libre tiré (1 chance sur 8 par pays, sinon
  le premier libre), type 3 (IA), argent = +6 + 0xD66F6 × 50 000, réglages du parc fixes (300, −150, 160, 25, 104…),
  attractions de genre 0x12, 4 et 0x10 interdites (+99 + modèle = −1), actions 10 à 10 000.
- **Simulation abstraite** (0x6EE22, une fois par « mois » de chaque parc : +0x33 compteur jusqu'à +0x2E) :
  le parc IA n'a pas de carte ; il tient des compteurs d'employés (fiche du parc +0xCC/+0xD0/+0xD4 nombres,
  +0xCE/+0xD2/+0xD6 salaires), paie salaires et intérêts (0xD668E), embauche/licencie selon ses tables, achète
  boutiques (0x73B82, table 0xB301A) et attractions (0x7376C, table 0xB171A, déblocage par année), prête 50 000.
  0x7085C (714 lignes) = son modèle de visiteurs et de recettes.
- **Bourse IA** : 0x49B5B (un concurrent par tick après 2 000) note chaque parc (réputation, visiteurs, argent,
  valeur, part détenue) avec des poids par trait, puis achète (0x4A571) ou vend (0x4AAF1) une action.
- Volume total à porter : ~2 800 lignes décompilées (0x6EE22 753, 0x7085C 714, 0x76FA3 341, 0x49B5B 280,
  0x729D8 246, 0x6E7E6 178, achats/ventes 280).

## Concurrents — portage (rivals.c) [E sauf mention]
- Fiches gardées telles quelles (World.riv : J[25][0x222], K[25][0x250]) ; le parc humain est recopié dans J[0]/K[0]
  (argent, prêt, réputation, visiteurs, valeur, actions, nombres d'attractions / boutiques / employés…) avant chaque passage.
  Tables de l'IA lues dans MAIN.EXE (copie 0xB0000..0xBFFFF faite au chargement, Rules.tab).
- **0x6E7E6** création ; **0x6EE22** mois de chaque parc (compteur J+0x33 jusqu'à J+0x2E = 1000, décalé de n × 40) :
  0x7085C (visiteurs : départs selon K+0xBA/+0xBE, arrivées selon réputation, capacité du bus K+0x48 et prix d'entrée K+0x1D ;
  nourriture/boissons +0xEC/+0xF8, toilettes +0x83, souvenirs +0xE7, jeux +0x104, attractions +0x82, pannes et casse
  K+0x97/+0x93), salaires, intérêts (0xD668E), embauche/licenciement (mécaniciens +0xCC, nettoyeurs +0xD0, artistes +0xD4),
  achats de boutiques 0x73B82 (modèles 0xB301A, 0x6B o.) et d'attractions 0x7376C / montagnes russes 0x73969 (0xB171A,
  tailles 0xBDD92), attraction en attente K+0x0F (date +0x10, budget +0x14), prix d'entrée et des boutiques, prêts.
- **0x49B5B** bourse de l'IA, **0x4A571 / 0x4AAF1** achat / vente. Bug d'origine conservé : lors d'une division, ce sont
  les parts du parc de l'acheteur (et non du parc divisé) qui sont doublées chez tout le monde.
- **0x729D8** fin d'année : valeur des parcs IA, dividendes (catégories 21/22 pour l'humain), faillite d'une IA (ses parts
  reviennent au marché, toutes les parts de son parc sont perdues, fiche remise au modèle 0xBA840), Σ prêts → 0xD668C ;
  0xD668E = (0xD668C + 2 + hasard(2)) × 128 / 12.
- **0x7401C** : arrivées (min(4, 0xD66F0) fiches de type 7 tant que le nombre actif < 0xD66F0) puis **six classements**
  (score 27 bits, tri décroissant 0x811AA avec 0x3F296) :
  argent − prêt + Σ parts × cours → J+0x97 ; K+0x48 + 8×K+0xE0 + 16×K+0x82 + 2×K+0x33 + K+0x1F → J+0x9A ;
  4×K+0xD4 + K+0x92×K+0x82 + K+0x8A → J+0x98 ; 8×K+0x83 + 8×K+0xE0 + K+0xC2 → J+0x9B ;
  K+0x7C − 2×K+0x80 − K+0x97 + 8×K+0xCC + 64×K+0x7E + K+0x37/64 (+ 4×(20 − K+0x84/K+0x83)) → J+0x99 ; K+0x43 → J+0x9C ;
  J+0x95 = somme des rangs.
- **0x73347** : K+0x22 = K+0x21 ; réputation K+0x21 = 0xB52EC[J+0x95 + 1] si J+0x95×100/n < 26, = 0xB52F8[n − J+0x95]
  si > 74 (n = 0xD77A2) ; traits J+0x27..+0x2C = (rang − n × J+0x20..0x25 / 100) / 2 (jamais 0) ; les rangs baissent de
  (J+0x1C + 1)/2. **C'est aussi là que se fixe la réputation du joueur humain** (elle restait à 0 dans le remake).
- Message 641 quand une IA achète des actions du joueur ; OPA quand le joueur possède toutes les actions d'un parc.
- Remake : fenêtre « Bourse » (menu du haut) refaite ; le rachat par OPA est signalé et animé (TAKOVER, 0x5C7D1(2), voir plus bas) ; tri des
  ex æquo des classements : tri d'origine 0x811AA reproduit (qsort_orig, voir plus bas) ; récompenses de fin d'année (0x76FA3) portées depuis (voir plus bas).

## Concurrents — vérifications (désassemblage) et corrections
- **Tri des classements** : 0x811AA est un tri rapide (pivot au milieu échangé en tête, partition « ≥ pivot à gauche »,
  pile de 32, sous-tableau le plus petit traité d'abord, cas n = 2 direct, sortie si tout est égal au pivot) ;
  reproduit tel quel dans rivals.c (qsort_orig) : l'ordre des ex æquo est celui de l'original.
- **Division d'actions dans 0x4A571** : bug d'origine (les parts du parc de l'acheteur étaient doublées) — CORRIGÉ :
  on double les parts du parc divisé, comme le fait 0x4ADE6 (cours annuel), qui le fait correctement. Les divisions
  annuelles doublent aussi les parts détenues (J+0xA3) chez tous les joueurs (rivals_split), joueur humain compris.
- **Embauche d'un artiste IA (0x6EE22)** : test « reste − 4 × (artistes + 1) × salaire » fait avec `jbe` (non signé) :
  seul 0 empêchait l'embauche — bug d'origine CORRIGÉ en « < 1 » comme pour mécaniciens et nettoyeurs.
- **Bonheur moyen très négatif d'un parc IA** : vérifié dans le code d'origine (70D83.., 720EA) : K+0xBA (temps passé
  sans attraction) grandit de 1 000 par mois pour les visiteurs qui ne montent pas, et l'humeur perd K+0xBA/64
  (`shl 5 ; shr 11`) chaque mois. Comportement d'origine, conservé.
- **Bloc météo de 0x7085C** (retouches de 0xD3818 selon 0xB14CC) : inerte dans l'original (exécuté seulement si
  K+0x76 ≠ 0, champ jamais écrit). **Bloc intrus K+0x52** : `u = (N < K+0x52×8×K+0xE7) ? N : 0` confirmé par le
  désassemblage ; K+0x52 n'est jamais non nul pour un parc IA : sans effet.
- **Récompenses 0x76FA3** (portées depuis, voir « Audit des récompenses ») : réservées au joueur humain ; prime renvoyée (catégorie 15) :
  parc le plus cher en bourse (Business, +10 000, 0xB7A36) ; records de montagnes russes comparés à tous les joueurs
  (B+0x641 / +0x642 / +0x644 → bits 0xB7A2E, +10 000 chacun ; B+0x648 / +0x64A → 0xB7A3E / 0xB7A26, +5 000) ;
  puis cinq notes de 1 à 5 (+10 000 pour 1, +5 000 pour 2) : P+0x96 / (années + 1) (seuils 200/150/100/50, 0xB7A0E) ;
  sécurité des attractions (P+0x66, P+0x41, P+0x93, P+0x97, P+0xA1, P+0x9F ; 0xB79FE) ; P+0x33 × 100 / (P+0x51 × 12)
  (90/75/55/35, 0xB7A06) ; variété des attractions (types distincts, 0xB7A16) ; P+0x57 comparé à P+0 / P+2 (0xB7A1E).
  Il manque l'identification de plusieurs compteurs du parc humain (P+0x96, +0x41, +0x57, B+0x641..0x64A).

## Récompenses de fin d'année (0x76FA3, écran 0x77A55) — portées [E]
Correction de la note précédente : Ghidra avait doublé les décalages (pointeur short*). Valeurs réelles (désassemblage) :
- Entrées 0xB79FE + 8k (9 × 8 o. : note, type, x, y, n° de texte, …) ; texte = LANG 694 + n° :
  0xB79FE sécurité (694), 0xB7A06 popularité (695), 0xB7A0E technologie (707), 0xB7A16 mise en place autour des
  attractions (696), 0xB7A1E ambiance (697), 0xB7A26 circuit auto (716), 0xB7A2E montagnes russes (698 + 700/701/703,
  « et » 702, 699), 0xB7A36 parc le mieux coté (711), 0xB7A3E rivière (715). Notes : LANG 721..725
  (1 = « excellente, bonus 10 000 », 2 = « bonne, bonus 5 000 »). Prime totale renvoyée, payée en catégorie 15.
- Technologie : P+0x12C / (années + 1) ≥ 200 / 150 / 100 / 50. P+0x12C = points de recherche convertis en résultats
  (0x53F13 : coût d'une attraction ou boutique trouvée, coût d'une amélioration, +8 par formation du personnel).
- Sécurité (si P+0x82 attractions) : (mécaniciens P+0xCC − attractions/4) × 16 + fiabilité moyenne P+0x93
  − 3 × usure moyenne P+0x97 − éjectés P+0xA1 / (années + 1) − 128 × détruites P+0x9F / (années + 1) ; seuils 30 / 15 / 0 / −30.
- Popularité (parc ouvert P+0x18) : visiteurs de l'année P+0x33 × 100 / (capacité moyenne du bus P+0x51 × 12) ;
  P+0x51 = moyenne mensuelle de P+0x48 (0x68E34) ; seuils 90 / 75 / 55 / 35.
- Variété (si attractions) : +1 pour chacun des 2 premiers exemplaires d'un modèle, −1 au-delà ;
  ≥ 2a+6 ou ≥ 20 → 1 ; ≥ 3a/2+5 → 2 ; ≥ a+4 → 3 ; ≥ a/2+3 → 4 ; sinon 5 (a = années).
- Ambiance (si visiteurs) : bonheur moyen P+0xAE comparé à P+0 (content) et P+2 (mécontent) :
  ≥ P+0 → 1 ; ≥ P+0 − 100 → 2 ; ≥ P+2 → 3 ; ≥ P+2 − 200 → 4 ; sinon 5.
- Records de montagnes russes : 0x43689(attraction, 1) pour chaque station de mode 6 dont le genre (+0xB4) ≠ 3 :
  B+0x641 hauteur max des pièces, B+0x642 nombre de pièces, B+0x644 valeur. Comparés aux 25 fiches : autres joueurs
  humains, sinon tables 0xBDDA0 / 0xBDD96 / 0xBDD92 selon la taille de montagnes russes K+0xA7 (même fiche inactive,
  même K+0xA7 = 0 : comme l'original). Prime si record mondial et > 4 / > 30 / > 30 000.
  **Bug d'origine corrigé** : 0x43689 comparait la valeur totale mais enregistrait le coût des pièces non payées (0 une
  fois la boucle payée) ; on enregistre le total.
- Rivière B+0x648 / circuit auto B+0x64A : longueurs relevées à la pose (0x2EBB7) ; prime si > 30 (aucune IA n'en a).
  Remake : relevées à la pose comme l'original (voir l'audit ci-dessous).
- Parc le mieux coté (Business) : plus grande capitalisation (actions × cours) parmi les 25 → +10 000.
- Avant le calcul, 0x76FA3 appelle aussi 0x43689(·,1) pour les montagnes russes ; rien d'autre n'est modifié.

## Vente du parc aux enchères (0x7C36D, 0x7B65C, 0x7B73E, 0x73EE8, 0x7C128) [E]
- Proposée sur l'écran de fin d'année (0x7C36D, LANG 620 / confirmation 627) si mise à prix
  = (2 × valeur du parc / 1000) × 1000 > 50 000, horloge > 60 000 et s'il existe un acheteur.
- **0x73EE8(prix, enchérisseur actuel)** : premier joueur actif (ni l'humain, ni l'enchérisseur actuel) dont
  Σ parts × cours + argent − prêt > prix / 2.
- **0x7B73E** : 0x744 = 1 860 images. Sans enchérisseur : on en cherche un à chaque image. Offre (0x7C128) :
  prix payé 0xDE1C4 = prix courant, prix courant 0xDE1C8 += 10 %, date de l'offre 0xDE1DA. Ensuite
  phase = (date de l'offre − reste) / 186 : 1 → « une fois » (LANG 584/585) et un autre joueur peut surenchérir
  (s'il reste > 8 images) ; 2 → adjugé (586). Un clic du joueur arrête l'enchère (l'enchérisseur du moment gagne).
- **Règlement** : l'acheteur paie le prix et retranche aussi son propre prêt (sic), puis vend des actions tant qu'il est
  sous 0 ; le joueur vend toutes ses actions ; argent du parc suivant 0xD6718 = prix − prêt + argent ;
  0xD66F8[pays]++ (0xD671C = nombre de pays différents) ; puis 0x19EEE réinitialise le monde (horloge, 25 fiches),
  0x1A2CA garde 0xD6718 (pas de prêt de départ puisque 0xD671C ≠ 0) ; choix d'un nouveau pays (0x560D2).
  Tous les pays possédés → 0x5C04F(1) (fin de partie gagnée).
- Remake : bouton dans la fenêtre de fin d'année, fenêtre « Enchère » Platinum, carte du monde avec les pays déjà
  possédés (bleus, non rachetables), bouton « Menu » au lieu de « Retour » entre deux parcs. L'alternance
  « une fois » / « deux fois » pendant la phase 1 est un choix d'affichage (moitié de phase chacune).

## Spectacles : décor et numéro (0x2EBB7, 0x30803, 0x1D87A) [E]
- À la pose : R+0x59 = n° de spectacle = modèle +0x9C (fichier : +0xBE) ; R+0x87 = 1re image de l'animation
  modèle +0x9A (fichier : +0xBC) = **décor de l'arène** (scène, bâtiments, sol), dessiné en permanence.
- 0x1D87A (mode 0x1E) : image principale R+10 (gradins et places des spectateurs, 0x69840), puis R+0x87, puis,
  en phase 2 seulement, R+0x89 (le numéro en cours).
- 0x30803 : pendant le spectacle, R+0x89 avance seul ; à la dernière image (+5 & 1), R+0x36 passe à l'entrée
  suivante de 0xB8C60[R+0x59 × 8 + R+0x36] (négatif sauté, 0 → phase 4). Les gradins ne changent pas.
- Remake corrigé : avant, le numéro remplaçait les gradins et le décor n'était jamais dessiné (arène « vide »).

## Stations à circuit : entrée intégrée
- Rappel (0x2EBB7) : l'entrée (objet 6) et la sortie (case 0xB7A45[orientation]) font partie de la station ;
  il n'y a rien à poser, il faut relier la case devant l'entrée par une file. Remake : la case est marquée
  (vert clignotant, sortie en jaune) à l'aperçu de pose et quand la station est choisie.
  Table de sortie : −1, +64, +1, +64 (deux orientations sortent au sud), conforme aux données.

## Boutons de la fiche d'un objet (0x15FBD, objet choisi 0xD6678) [E]
- Panneau de l'objet choisi : boutons 0x0C à 0x11 (clic gauche ; le clic droit, 0x175B5, fait l'inverse) :
  0x0C places par tour R+0x26 (+1, ou + max/10 si la capacité 0xCCF76 ≥ 10 ; nettoyeur : tournée 0x64387) ;
  0x0D durée R+0x34/+0x36 (+ max/8, 0xCCF7C) ; 0x0E écran de statistiques selon la classe (attraction : 0x35F21(6),
  boutique : 0x0D, personnel : 7/8/9/10, visiteur : 0x0C ou 0x11) ; 0x0F attraction : 0x3302A appelle le mécanicien
  inactif (état 8) le plus proche (distance de Manhattan) → état 0x12, animation MSTA +0x17C, R+0x4D = mécanicien ;
  0x10 ouvrir / fermer (montagnes russes : 0x31668 + 0x41EB4 ; monorail : 0x448BA) ; 0x11 vitesse R+0x13 (+1, ≤ 6).
- Remake : barre d'icônes redessinées (cadenas, places, horloge, compteur, infos, clé, panneau, bulldozer).

## File d'attente : animation (0x24DFE, état 12)
Tous les 4 ticks : si l'image courante n'a pas le drapeau +5&1 → image suivante ; sinon (1re image du cycle)
le visiteur reste figé et ne rejoue l'anim n°2 (0xB49F8) que quand (horloge - arrivée +0x20) % 500 == 0.
Le remake bouclait l'anim en continu (anim_step) → corrigé dans queue_wait.

## Fins de partie (0x5C7D1) et faillite (0x729D8 / 0x7401C / état 100)
- Faillite du joueur (0x729D8, avant les concurrents) : argent J+10 + actions détenues × cours (+ stocks 0xD3C00)
  < 0, ou cours K+0x66 < 100. Drapeau B+0x636 : 0 → 1 (alerte) ; 1 → 2 : 0x5C7D1(1), horloge à 0, carte des
  pays vidée, état 0x50 (menu principal) ; le reste de la fin d'année est sauté. Parc solvable → 0.
- Alerte (0x7401C après l'écran de fin d'année → état 100, 0x11E4E) : texte LANG groupe 6, 0x5E si cours > 100
  (« ...si vous ne sortez pas du rouge »), sinon 0x5F (« ...si vous n'êtes pas mieux classé(e) »).
- Rachat : 0x5C7D1(2) appelé par l'achat d'actions (0x4A571) quand le joueur local (0xD665C) détient toutes les
  actions d'un parc ; la partie continue ensuite (retour à l'état précédent 0xD660E).
- 0x5C7D1 : 0x5B88D charge X.DAT (« MINA », taille, 0, nom du .anm, image 320×200) + X.ANM (nb images, 320, 200,
  puis trames FLC 0xF1FA) + palette 6 bits ; musique 0x16 (faillite) / 0x14 (rachat) ; une image par passage
  (0x81EC9 : blocs 7 = delta par mots, 0xF = RLE, 4 = palette ignorée, 0xAF12 = taille) ; une touche arrête ;
  sinon attente de la fin de la musique (0x82174). Fichiers : BUSTED.DAT/ANM + BUSPAL, TAKOVER.DAT/ANM + TAKPAL.
- PROVISOIRE : cadence (l'original n'attend rien entre deux images) → 15 images/s dans le remake.

## Météo (0x12B1F, 0x21B4A, 0x32E81 / 0x32BCF, 0x11F44, 0x47606 / 0x47A27 / 0x47E39)
- 0xB14CC = temps (0 beau, 1 pluie, 2 neige, 4 orage ; 8 « beau temps » jamais tiré), 0xB14CB vent (3 − hasard 7),
  0xB14D1 épisodes de l'année (≤ 4, remis à 0 par 0x7401C), 0xB14CD début.
- Tirage (bloc des 64 tops, horloge > 24 000), mois m = (horloge % 12000)/1000 + 1, r = hasard(512) :
  m 1-2 et 12 : r 0-2 neige, 3-4 orage, 5 pluie ; 3-5 : 0-1 orage, 2-3 pluie ; 6-8 : 0 orage, 1 pluie ;
  9-11 : 0 neige, 1 orage, 2-3 pluie. Fin : > 1000 tops, ou > 200 et 1 chance sur 16 par passage.
- Visiteurs (0x21B4A, tous les 16 tops) sauf +5 & 0x80 : +0x54 −= w/2+1, +0x82 += 2w+8, +0x75 += w+8.
- Artistes : 0x32E81 accepte tout visiteur par mauvais temps ; 0x32BCF pose +5 |= 0x80 aux visiteurs de la case
  (jamais effacé) ; dessin d'un parapluie (anim 0x46C/2) avant le visiteur (0x1D037).
- Dessin : pluie 0x47606(180 traits, 6 points, couleurs 0xC0..0xC5, x += 2×vent tous les 2 px) ; orage idem
  + éclairs (cible hasard%50 images, 2 éclairs blancs 0xF2 sur 3 images, son 0xF) + palette × 106/256 ;
  neige 0x47A27 (360 flocons, vitesse 1-3 → couleurs 0x9D/0x9C/0xF2, un pas toutes les 3 images, x + |y&15 − 8| + vent).
- PROVISOIRE : densités rapportées à l'écran 640×480 ; 3e argument (branches) de 0x47E39 non poussé → 3.

## Tonte — portée (0x617E0 état 22, 0x619BF état 30, 0x61BEC / 0x61DE9 / 0x61F81 / 0x62913 / 0x6284C)
- État initial du nettoyeur = 22 → 0x617E0 : allée (& 0x1A) → 24 ; autre que l'herbe → marche vers (32, 16)
  (état 34, reprise 30 ; remake : reprise 22, PROVISOIRE) ; herbe → carré 6×6 d'origine sa case, sens = voisine
  d'herbe la moins tondue (type < 3, de 3 à 0).
- 0x62913 : c = avance le long du sens de départ, d = décalage sur le côté (sens + 1). 0x61BEC : c = 0 →
  d pair : sens, impair : sens + 1 ; c = 5 → pair : sens + 1, impair : demi-tour ; sinon pair : sens, impair : demi-tour.
- Case suivante pas de l'herbe, ou déjà rase (3), ou sans le bit +3 & 8 → d pair : c ≥ 4 → 0x61F81 sinon 0x61DE9 ;
  d impair : c ≤ 1 → 0x61F81 sinon 0x61DE9. 0x61DE9 : plus loin dans la rangée (5 − c / c cases, bornes 0x61CF1),
  première herbe non rase → chemin (50, 0x39C5) → état 34 reprise 30 ; rien : d = 5 → 0x617E0, sinon 0x61F81.
  0x61F81 : rangées d+1..5 (paires dans le sens, impaires à rebours, bornées aux bords), première herbe non rase
  (0x627D3) ; aucune → 0x617E0. Puis 0x6284C sur la case : saleté effacée (total du parc inchangé), type + 1 si < 3.
  Fin du carré : d = 5 et c = 0 → 0x617E0. Animation 0x186/2 = 195 + sens ; une image tous les 4 tops.
- Échecs du chercheur en états 34 / 36 → 0x617E0. Pas de repousse de l'herbe dans le code.
- PROVISOIRE : le bit +3 & 8 (presque toujours absent) fait passer l'original par l'état 34 vers la case voisine ;
  le remake y avance directement (même trajet). Compteur « Pelouse tondue » = cases passées d'un cran (ajout remake).

## Panneau défilant du portail (0x1F8F8, 0x3F49E) — porté
- Portail état 6, +0x0A = 319 (arche gauche), jeu en cours (0xD6652 = 0) : 12 caractères à partir de
  0xD6656 % longueur (0xD6656 +1 tous les 16 tops, 0 en nouvelle partie), en bouclant. Parc ouvert (P+0x18) :
  nom du parc (B+0x20), couleur 0x80250(63, 48, 23) ; fermé : LANG 0 n° 103 « PARC FERME    », couleur (63, 23, 23).
- Position (mode 8) : origine du portail + (12 + 4 + 14, 8 − 50) ; mode haute déf. (+0x1C, −100).
- 0x3F49E : police MFONT-0 (0xD3B64, fiche de noms 0xB0ED1), table 0xB51C1 (% ' - 0-9 : A-Z . , ( ) / → 1..45,
  minuscules = majuscules), espace 4, avance = largeur + 1 ; ',' '.' calés sur la hauteur du glyphe 0x25
  (0xB5218), '-' à mi-hauteur, '+' ':' +2 ; 0xBECBC = 0x40 → 0x5ED21 peint chaque point opaque de la couleur.
- PROVISOIRE : 4 espaces ajoutées après le nom (comme le texte 103) ; accents ramenés à la lettre de base.

## Feux d'artifice (touche F, 0x14521 ; 0x6D4B7 / 0x6D508 / 0x6D6A8 / 0x6DEF3 / 0x6D9D8 / 0x6E4BA / 0x6E5FD / 0x6D55D / 0x6E673)
- Clavier 0x13BF3, code 0x21 (F) : P+0x77 bascule ; allumé → P+0x78 = horloge, 0x6D4B7 ; éteint → P+0x78 = −1.
- Simulation : 5 par top en catégorie 24 (0x12BA0) ; visiteurs tous les 16 tops (0x21B07) : bonheur += min(10, (horloge − P+0x78)/128 + 1).
- Affichage, à chaque image (0x6D508) : hasard propre 0xDE1AE (×0x24A1 + 0x24DF, graine 0x30F5) ;
  r = h(1000) > 970 → lancement 0x6D6A8 (1 fois sur 4 ou > 996 particules : bombe type 3 en (318+h4, 398+h4), sinon
  comète type 2 en (320, 400 − h100) ; vy = −(h10000 + 45000), vie h10 + 15, son 0x20) ; > 400 particules mortes → tassement.
  0x6DEF3 : x += vx×16, y += vy×16, vy += 0x80, z += vz×16 ; comète : traînée 0x21 (vie 10), à la mort tassement EN PLEINE
  BOUCLE puis 0x6E5FD (120 étincelles, rayon 0x2000, couleur h64×8 + 1, son 0x1B + h3) ; bombe : 6 étincelles 0x31
  (vie h8 + 10), à la mort 0x6D55D (8 comètes, vitesses (h4000 − 2000)×4, vie h10 + 30, son 0x1B).
  0x6E4BA : vitesse tirée dans le disque de rayon p (rejet), vz = h(2p) − p, vie h7 + 25 ; ≤ 999 particules.
  0x6D9D8 : échelle 0x400 − z>>15 autour de (320, 200) ; couleur = ((fl & 0x1E0) >> 5)×16 + niveau + 1, niveau =
  13 pour une comète, sinon (32 − vie)/2 + 3 borné 0..15 ; fl & 8 : 4 points à 2 px, un éteint selon vie & 3 ;
  fl & 0x10 et vie ≤ 6 : 0xF1 une image sur deux. Sons : lancement → 0x1B, éclat sans lancement → 0x20.
- PROVISOIRE : coordonnées rapportées à la vue (640 × 401) ; rien n'avance pendant la pause.

---
# Suite (fusion du 19/11/2026)
Le fichier ci-dessus est l'ancien NOTES.md retrouvé (arrêté le 13/11 en fin de matinée, après les feux d'artifice).
Ce qui suit a été écrit ensuite : d'abord les points du 13/11 qui n'y figuraient pas, puis les écrans d'origine et
le moteur Legacy, puis les ajouts de la conversation suivante, et en annexe l'index des adresses tiré du code.

## Points du 13/11 absents de l'ancien fichier
- Didacticiel (0xBA0F8, LANG groupe 25) : tut_update / tut_draw_world / tut_halo / ui_tutorial dans game.c ; « Déjà
  joué ? » du formulaire → new_played ; touche O = ouvrir / fermer le parc. Buffer de lang_nice porté à 320 (textes longs).
- Conseiller, règles : règle 2 branchée (un rival achète des actions : riv.buyer, dernier achat < 1000 → nom du rival,
  pourcentage) ; règle 34 : l'original lisait +0x28 (un numéro d'animation) — bug d'origine corrigé (economy.c).
- Cinématiques BUSTED / TAKOVER : la musique boucle, l'attente « fin de la musique » est un compteur de tours
  (music_laps) ; TAKOVER est la victoire (rachat d'un rival), pas une défaite. Alerte de faillite (LANG 6 0x5E / 0x5F).
- Manèges à circuit (actions du menu des attractions) : action 1 = outil 5 (entrée), action 2 = outil 10 / +0xB5
  (rivière 4, karts 16) ; bouton « Circuit » sur la fiche des modes 4 / 6 / 28 → outil de voie avec le modèle ;
  place_track_ex refuse une première pièce collée à la station sauf `fixed` ; rotation au clic droit pour toutes les
  stations ; toast LANG 213 sur le code −4. Tous les circuits vérifiés (OTP_ALLTRACK : montagnes russes, train de
  l'ouest, monorail, rivière, karts, looping, tire-bouchon, grand plongeon).
- Options et thèmes : fenêtre Options (modale, Échap ferme, simulation en pause) ; réglages musique / bruitages /
  annonces / interface / thème dans un fichier clé=valeur ; thèmes Platinum, Windows 3.1, « Original » et Legacy
  (ui_tc / TC_* dans ui.c).
- UI_MAX_IMAGES 256 → 1024 : les images d'origine (MREQ, HPANEL, MFONT par couleur) dépassaient la limite et des
  lettres / boutons disparaissaient sans erreur.
- Sauvegarde : version 35 → 38 au fil des écrans Legacy (ghist, led_open, new_item), puis 39 / 40 (noms, d_count).

## Écrans d'origine et moteur Legacy (13/11 après-midi)

## Écrans d'achat d'origine (0x35F21, 0x360C5, 0x370EC, 0x3B76E, gabarits 0xB67C4)
- 0x35F21(n) : fiche d'écran 0xB762D + n × 0x15 (liste d'ids de gabarits terminée par 0xFD, n° d'écran +0x0A, palette,
  init +0x11). 1 attractions (0x36), 2 boutiques (0x3A), 3 personnel (0x3C), 4 décor (0x3E) : gabarits 0x81, 0x80, 0x98,
  0x83, puis 0x84 / 0x85 / 0x86 / 0x87. 0x360C5 remplit 0xCE9D8 (13 o. : nom, image, prix, outil, modèle, trop cher).
- Gabarits 0xB67C4 (0x408D3) : en-tête (id, 10 zéros) puis éléments de 11 o. : type, x0, y0, x1, y1 (640 × 480), paramètre u16.
  Couleurs 0xB67BE = {64 fond, 67, 65, 34 ombre, 32, 37 texte, 128, 0}.
- Codes (0x3B76E) : 3 coche = choisir l'article → outil (5, ou +0xB5 pour looping / plongeon), 4 croix = annuler,
  15-18 premier / précédent / suivant / dernier, 23 case du carrousel, 2 rails = outil de circuit, 25 / 26 / 27 = listes.
- Attractions (0x370EC) : nom « %s %d.%d » (version +0xC6), amusement = LANG 23 [+0xA9 / 10], fiabilité = LANG 23
  [(+0xAC × +0xA8) >> 14, 0 → 8, ≥ 10 → 9], places +0xA6, prix +0xA2 ; description LANG 5 [+0xC4] dans le cadre 0x80.

## Autres écrans d'origine (0x35F21(n), fiche 0xB762D + n × 0x15)
- n → gabarits : 0 banque 0x82 (écran 0x38) ; 5 livre 0x88 ; 6 visiteur 0x9A 0xA1 0x89 ; 7..10 employé 0x8A + 0x8C nettoyeur /
  0x8E artiste / 0x8D mécanicien / 0x8F garde ; 0xB carte 0x8B ; 0xC boutique 0x90 ; 0xD attraction 0x91 ; 0xE / 0xF / 0x10
  listes 0x92 + 0x93 (écran 0x20) / 0x94 (0x22) / 0x95 (0x1E) ; 0x11 stand de jeu 0x96 ; 0x12 nouveauté 0x97 (0x48) ;
  0x13 état des visiteurs 0x99 (écran 8) ; 0x14 achat de boutiques variante ; 0x15 toilettes 0x9C ; 0x16.. messages.
- Panneau (0x15FBD, entrée e → cas e − 4) : 4 chemin, 5 file, 6..9 achats, 10 carte MMAP-0 (0x40641, état 0x12),
  11 outil 8 (désigner), 12 visiteurs (0x13), 13 banque (0).
- Codes 0x3B76E : 0 / 1 ligne suivante / précédente ; 10 congédier (0x325DA) ; 11 fiche de la ligne (0x1E → 7..10 selon
  le type, 0x20 → 0xD, 0x22 → 0xC ou 0x11) ; 12 tri 1 → 2 → 3 (0xD779B) ; 14 aller voir l'objet ; 19 / 20 : attraction
  +0x26 ± 1 (1..max), boutique 0xD3CB1 ± 1 (0..998), employé +0x9A ± 2 (base..6000), banque prix d'entrée ± 2 (0..2000) ;
  21 / 22 rembourser / emprunter 50 000 ; 28 / 29 chances 1..100 ; 30 / 31 lot ± 400 (..4000) ; 33 / 34 assaisonnement 0..4 ;
  32 outil 0x0B (file depuis l'entrée) ; 35 → entrepôt 0x798D7 ; 36 → recherche 0x515A0 ; 8 → bourse 0x4B11E ;
  9 → livre 0x77A55.

## Legacy 1 pour 1 : moteur d'affichage d'origine (src/legacy_fb.inc)
- Boucle 0x11E4E : la simulation ne tourne que si d6652 == 0 → tout écran d'origine met le jeu en pause.
- Mise à jour par écran (table 0x11D7F / 0x11D9F, clé = d6652) : 8 visiteurs 0x398DF ; 0x12 carte 0x3F975 ; 0x1E/0x20/0x22
  listes 0x37E6D ; 0x36..0x3E achat 0x370EC ; 0x38 banque 0x3A569 ; 0x40 livre 0x77B08 ; 0x14/0x16/0x1C/0x23/0x42/0x60
  fiches 0x3854C ; 0x44 bourse 0x4B56C ; 0x48 nouveauté 0x3A8EF ; 0x4E recherche 0x51780 ; 0x50 0x1A836+0x49704+0x51011 ;
  0x52 entrepôt 0x79A04 ; 0x62 0x7B73E ; 0x66 0x1B6A8 ; 0x32 / 0x4C négociations 0x44EA5.
- Modes 0x10D42 : 1 = VGA (0xDE5F6 = 1 : coordonnées dans un repère 640 × 400 divisées par 2 à l'écriture, tables de
  sprites × 2, 0xD778A = 2), 8 = SVGA (0xD778A = 1). (Corrigé le 21/11 : il n'y a pas de « SVGA agrandi ».) Le remake
  reprend les mesures VGA : MREQ / MFONT × 2, HPANEL × 1, petite police 3 × 6, traits et remplissages en points 2 × 2.
- Gabarits 0x3CC79 (sauts 0x3CCCA / 0x3CCE1) : 6 mosaïque (pas = taille − 2) ; 1 / 20 rectangle plein ; 4 / 7 sprite ;
  3 cadre de traits ; 5 trait ; 8 / 10 cadre 0x3E553 ; 9 champ 0x3E5E4 ; 11 relief 0x3E149 (pa bas/droite, pa>>8 haut/gauche) ;
  2 texte LANG (x1 ≠ 0 : centré ; y1 = 0 une couleur 0xB67C3, sinon couleurs du dessin) ; 15 cadre simple 0x3E0D4 ;
  16 icône (0x3EF1D) ; 18 0x3DE18 ; 19 cadre 0x3E705(…, 0, 0xA5) ; 21 vue du parc centrée sur l'objet (0x1B837) ;
  22 jauge ; 23 liste à rangées (pas 0x0E) ; 24 image plein écran (fichier LANG) ; 64 / 65 boutons (0x36001).
- Cadres 0x3E705 : traits 0xB67C1 / 0xB67C1+2, relief intérieur, coins MREQ base..base+3 ; 0x3E553 base 0xA5, 0x3E5E4 base 0xA1,
  0x3E673 en relief base 0xA9. Traits 0x8148C : 1 point, bout exclu. Petite police 0xBA2FC : rangée → points (v/2 + 1) & 7.
- MFONT 0x3F49E : glyphe 0xB51C1[c], espace 4, avance largeur + 1 ; « , . » calés sur la hauteur de 0xB5218, « - » à mi-hauteur,
  « + : » + 2. Valeurs 0x3F377 : centrées entre x0 et x1 du champ, y0 + 4.
- Banque 0x3A569 : « région - nom du parc » (MFONT, 28,12), « INFLATION: %d.%d%% » / « INTERET: » (petite police, 28,26 / 28,38),
  graphique 0x5877B(508, 196, 170, 30, boutons) ; valeurs J+10, K+0x19, J+0x12, K+0x1D centrées.
- Graphiques 0x5877B / 0x5969C : 9 séries (0xBA0C8 : sens, active, couleur 0xD7870, libellé LANG 20) relevées chaque mois
  (0x11C45 : J+0xDD argent, B+0x492 recettes, B+0x526 dépenses, B+0x5EF bus, J+0x16D actions, B+0x2D6 entrées, B+0x36A
  boutiques, B+0x3FE salaires, J+0x1FD classement) ; échelles 1 / 12 / 48 (boutons 0xBA0B0) ; points existants seulement
  (mul × (11 − j) × 1000 < horloge) ; étiquette « %s:%d » à droite ; mois LANG 17 / années en bas.
- Couleurs fixes 0x10F2C… (0x80250, plus proche dans la palette, composantes 6 bits) : voir KC() dans legacy_fb.inc.
- Vue du parc Legacy : rendue à 320 × 218 points puis × 2 dans l'image 640 × 480 (au-dessus du panneau, y < 436).
- Panneau 0x4E359 : date « %d %s » (jour = (horloge % 1000) / (0xB7E06[mois] + 1) + 1) dans un cadre (0,0)-(32,8) ;
  barre bus (B+0x5EE / K+0x48, couleurs 0xD9 / 0xDF) et visiteurs (couleur 0x18) sur l'icône visage, visage 0xB93BC..C2
  selon K+0xAE comparé à K+0 / K+2 (±300 / ±50) ; argent 0x4C0B2 (%d, %dK, %dM) sous l'icône $, bénéfice J+0xD5
  les 250 premiers ticks de chaque 1000 (rouge si négatif) ; jauges 16..21 de l'objet choisi (places, durée, usure,
  feu +0x4B, vitesse +0x13) ; nom défilant 0x4FB79 (16 caractères), « nom @ prix » en rouge avec l'outil 5.
- Clic sur un objet (outil 8, icône « ? ») : le choisit (0xD6678) ; double clic (0xDE5A0) : son écran (0x1E43A).
- Fiches 0x3854C : valeurs par écran (attraction : +0xA2, +0x3C, mot LANG 23 [+0xA9/10], fiabilité, « %d(%d) » +0x26 / +0xA6,
  titre « %s %d %d » ; boutique : LANG [+0x53], +0x14, +0x4D ou « %d AT %d » (stock, coût), +0x4F, assaisonnement ;
  stand : LANG 23 [+0x69/10], « %d/%d », « %d%% », +0x4D, +0x4F ; employé : mois (horloge − +0x3E) / 1000, +0x9A,
  artiste +0x5A et +0x42 (jamais écrit : 0), mécanicien +0x2A, jauge (+0x34 / âge, entier) × 178 ≤ 172 couleur 0xDE ;
  visiteur : LANG 24 (durée, humeur selon K+0 / K+2), +0x81, +0x6F ; toilettes +0x3C) ; titre en grande police 0x3F7BD
  (MFONT par 0xB50C1, avance (l − 2) × 2, espace 0x20) ; un clic sur le titre renomme (porté : 0x793B1, voir « renommer un modèle »).
- Bouton 0x20 (attraction) : outil 0x0B = file d'attente depuis l'entrée ; absent si l'objet est à l'état 4, 6 ou 0x1C.
- Genres de boutons 0x40858 : 3 = répété tant qu'on appuie (0, 1, 0x10, 0x11, 0x13, 0x14, 0x21, 0x22), 2 = case du carrousel.
- Listes 0x3671D / 0x37E6D : attractions (+0x3C, rang d'origine), boutiques (prix − coût du stock, +0x14, produit),
  personnel (« %d%% » = 100 − travail, +0x9A) ; 24 lignes de 0x0C, ligne choisie encadrée (0x20, fond 0x21) ;
  tri 0x3F2C5 : 1 = fiche du modèle (décroissant), 2 = deuxième valeur, 3 = troisième.
- Achat 0x370EC : carrousel (cadre rouge 0xD777C si trop cher, vignette 0x3EF1D = première image de l'animation),
  nom « %s %d.%d » pour les attractions, valeurs et libellés boutique / stand (LANG 120, 118, 119, 241, 278, 281, 282),
  descriptions LANG 5 / 13 / 14 / 15 coupées par 0x40BBC.
- Visiteurs 0x36BFC / 0x398DF / 0x4091A : défilé de 2 × 20 visiteurs (y 0x62 / 0xAA), humeurs depuis B+0x2B8 / B+0x2B6
  (heureux / indécis) et faim / soif (+0x50 / +0x51 < 4), bulles MREQ 244..246, objets portés (animations 536..538, 626) ;
  pensées par pages, en-têtes en couleur (0xD7769, 0xD776E, 0xD776A, 0xD776D, 0xD777E, 0xD776C).
- Carte 0x40641 / 0x3F975 : fond MMAP-0.DAT, cases 8 × 4 à (0x40, 0x4C) couleur 0xB44DB[type × 4], objets réduits
  (largeur / 6, hauteur / 8), nom du parc en grande police, cadre de la vue en pointillé ; clic = centrer et fermer.
- Livre 0x77A55 / 0x77B08 : MSTATE-0.DAT + MSTAP-0.DAT, éléments 0xBE511 ; remis à zéro chaque année (0x78B53 dans 0x7401C,
  B+0x42 = argent). Bug d'origine corrigé : à 49 lignes, 0x78943 écrivait une ligne après le tableau.
- Écrans encore à porter : bourse (0x4B11E / 0x4B56C, MSHARE-0), recherche (0x515A0 / 0x51780, MRES-0, bouton 36),
  entrepôt (0x798D7 / 0x79A04, MSTOCK-0, bouton 35), écran 0x12 (0x3A8EF), petits boutons 0x1788D et voyants du panneau,
  renommage, conseiller d'origine.
- Panneau, clics (0x15FBD gauche, 0x1788D droit) : jauges 16 places (± max / 10), 17 durée (± max / 8), 18 fiche / vue sur
  l'objet, 19 appel du mécanicien (0x3302A), 20 ouvrir / fermer, 21 vitesse ; clic droit 10 carte, 11 outil 8, 12 visiteurs,
  13 livre de comptes ; 22 nouveautés (modèles |= 2 à la découverte, 0xD7768) → écran 0x12 (0x3A8EF : prix, amusement,
  fiabilité, capacité, nom, description, vignette ; la marque « nouveau » s'efface) ; 23..26 employé suivant
  (artiste 2, mécanicien 8, garde 0x34, nettoyeur 0x16 ; +0x63D) et vue sur lui. Voyants : 22 clignote s'il y a du nouveau,
  23 / 24 / 26 s'il y a des artistes / mécaniciens / nettoyeurs (K+0xD4 / +0xCC / +0xD0).
- Conseiller 0x5E2C5 : MREQ 20 en (0, 440 − 37 − 2), bulle HPANEL 81 / 82 / 83 en (0x20, 404), texte petite police noire
  en (0x2E, 408), 139 caractères par ligne, pas 6.

## 2. Écrans Legacy : ajouts du 13/11 (soir)
- Groupes LANG → tables de pointeurs (0x2E20C) : 0 0xD7BD0, 1 0xD7B98 (noms des parcs concurrents), 2 0xD7BCC, 3 0xD7B94,
  4 0xD7BC8, 5 0xD7BC4, 6 0xD7BC0, 7 0xD7BBC, 8 0xD7BB8, 9 0xD7BB4, 10 0xD7BB0, 11 0xD7BAC, 12 0xD7BA8, 13 0xD7BA4,
  14 0xD7BA0, 15 0xD7B9C, 16 0xD7BD4, 17 0xD7B90, 18 0xD7B8C, 19 0xD7B88, 20 0xD7B84, 21 0xD7B70, 22 0xD7B80, 23 0xD7B7C,
  24 0xD7B78, 25 0xD7B74.
- Fonds d'écran (vérifié sur GAME/DATA) : MMAP-0, MSTATE-0, MSHARE-0, MRES-0, MSTOCK-0, MGLOBE-0 = 64 000 octets bruts
  (320 × 200, pas de compression) ; palettes MSTAP-0 / MRSPAL-0 / MSTPAL-0 = 768 octets sur 6 bits. Chargement 0x7F0B0
  puis 0x55EFA(src, dst, 400) : en SVGA (0xDE5F6 & 1 = 0) chaque point est doublé dans les deux sens (640 × 400), lignes
  400..479 à zéro (lf_load_bg / lf_bg). Le livre exigeait 256 000 octets : son fond n'apparaissait jamais (corrigé).
- À vérifier, carte 0x40641 : les diviseurs 0xD6640 / 0xD6642 (6 et 8) sont divisés par 2 quand 0xDE5F6 & 8 (SVGA),
  soit 3 et 4 ; lf_map utilise encore largeur / 6 et hauteur / 8.
- Couleurs fixes (0x80250 sur la palette du jeu) : 0xD777E blanc (63,63,63), 0xD777C rouge (63,0,0), 0xD776F (25,25,30),
  0xD7769 (63,63,34), 0xD776E (21,21,21).
- Bourse PORTÉE (écran 0x44, bouton 8 de la banque) : 0x4B11E / 0x4B56C → lf_stock_open / lf_stock (détail en tête du
  bloc dans legacy_fb.inc). Achat / vente : ordres 0x2E / 0x30 → rivals_buy / rivals_sell. Son 0x0E en boucle, foule
  coupée. Bandeau 0x7C16C en (0, 472), texte en y = 474 : en SVGA il dépasse du bas de l'écran (comme le code d'origine).
  Non porté : fondu de sortie (0x815B8 / 0x55507) ; cas J+0 = 1 ou 6 d'un autre joueur humain (réseau) dans 0x4C50B.
- Recherche PORTÉE (écran 0x4E, bouton 36 « $ » de l'écran des visiteurs → 0xD3828 = 0x515A0) : lf_res_open / lf_research,
  description complète des fiches 0xB97F9 / 0xB9759 en tête du bloc dans legacy_fb.inc. Son 7 en boucle, foule coupée ;
  sortie (case 0xB9A3D..0xB9A43, Entrée, Espace) → écran d'avant (les visiteurs). Échap (remake) coupe aussi le son.
  Boutons + / − du budget total : cases 0xB9A45 et 0xB9A4D. Message 58 si 0xD66F1 = 0, couleurs prises sur MRSPAL.
  0xD3588 (coût de la prochaine découverte, maximum des jauges d'avancement) = Sim.res_next, calculé par research()
  (economy.c) comme l'original : 100 000 au début du mois, minimum des coûts vus, 0x28 pour le domaine 5, 0 si fini ;
  non sauvegardé (0 après un chargement jusqu'au mois suivant). research() passe maintenant les domaines sans budget
  (l'original le fait : tirages au hasard des domaines 0 et 3 compris).
  Bugs d'origine corrigés : boucles de répartition « reste ≠ 0 || 200 < tour » (blocage possible) ; index périmé /
  non initialisé dans le compte des domaines. Conservé : colonnes d'avancement dessinées seulement pleines en SVGA
  (0x11AF4 décale avec « shr » sur un négatif, puis 0x5ED21 rejette l'ordonnée).
- Souris d'origine : 0xDE5AC / 0xDE5AA = boutons gauche / droit TENUS (posés à chaque évènement souris, 0x1036D…),
  0xDE5A6 / 0xDE5A4 = appui. La bourse les remet à 0 après chaque ordre ; le portage utilise l'appui (lmpress),
  équivalent tant que la souris ne bouge pas pendant l'appui.
- Entrepôt PORTÉ (écran 0x52, bouton 35 « # » des visiteurs → 0xD3828 = 0x798D7) : lf_sto_open / lf_stock_room, tables
  décrites en tête du bloc (0xD3C00, 0xBE58B, 0xBEA1B, 0xBEAD2, 0xB7930 / 0xB78E0). Sprites MSTSPR à l'échelle 1.
  Sortie : coche (0x238..0x267, 0x168..0x185), Entrée ou Échap → visiteurs ; son 0x1A. Comme l'original : commander
  ne vérifie pas le désaccord B+0x683 (seule la barre de quantité est bloquée), agrandir ne vérifie pas l'argent ;
  la commande en préparation (mot +8) est dans Game.order_q, non sauvegardée.
- Panneau, employé choisi (0x15FBD cas 0x0C..0x11, clic gauche ; le clic droit 0x1788D n'y fait rien) :
  16 = 0x64387(0x10) désigner / renvoyer au travail (nettoyeur, staff_designate), 17 = 0x64387(0x11) effacer la tournée,
  21 = 0x64387(0x15) tracer / arrêter (outil 0x14), 19 = outil 0x15 si mécanicien en état 8, 20 = pince (outil 0x13)
  si l'état n'est pas 10..16 : B+0x5D2 = état, état 0x2A. Avant le 13/11 ces boutons ne faisaient rien en Legacy.
  En Legacy, un simple clic (0x20FF5) ne fait que choisir l'objet (plus d'appel à 0x64387) ; la tournée suit
  l'objet choisi 0xD6678 (lg_selobj) pour le tracé (ordre 0x2C → 0x64CF5), le clic droit et le dessin.
- Pince (outil 0x13) : état 0x2A sans traitement (table d'états de 0x21681, entrée 0x21F63) ; tant que l'outil est
  actif, 0x149A4 avance l'image tous les 4 tops et 0x20E37 la dessine à l'échelle 1 sous la souris (+ hauteur de
  l'image) ; l'employé reste aussi dessiné à sa place. Clic sur une case sans propriété 0x39C5 → ordre 0x22 →
  0x348ED (repart comme à l'embauche, sens 0, état initial) ; sinon refus (0xB14C2 = 4). L'original ne relit jamais
  B+0x5D2 : changer d'outil laissait l'employé figé ; le remake le rend à son état (clic droit, Échap, autre outil,
  chargement d'une partie). 0x348ED remet la vitesse à 0x10 : on garde celle de la recherche (bug corrigé).
- Outil 0x15 (0x20FF5) : clic sur une attraction (ou un objet qui en dépend, classe 0x1C) → mécanicien +0x16 = attraction,
  état 0x12, animation 0x17C / 2, sans réserver l'attraction ; l'outil reste actif.
- Thème moderne : bouton « Prendre » dans la fiche d'un employé (même pince : case visée en vert / rouge, employé
  sous la souris, clic pour poser, clic droit ou Échap pour annuler).
- Renommage PORTÉ (0x3854C → 0x793B1 / 0x3B496 / 0x3DA5E) : clic sur le titre d'une fiche (pas le visiteur),
  boîte modale « NOUVEAU NOM? » décrite en tête du bloc (legacy_fb.inc, lf_rename). Le nom va dans World.mname
  (attraction, boutique / stand, type de personnel, décor) et mdl_name() le rend partout où le remake affichait le
  texte LANG du modèle (fiches, panneau, listes, achats, fenêtres modernes). Sauvegarde v39 ; une v38 se charge
  encore (noms vides). Bug d'origine corrigé : « annuler » ne fermait pas la boîte. Début / Fin / Suppr non repris.
- Listes rapides PORTÉES (clic droit sur les icônes 4, 6, 7, 8, 9 du panneau) : fenêtres flottantes 0x6A658..0x6CD44,
  description complète en tête du bloc (legacy_fb.inc, qw_*). Fenêtre 0 = table 0xB3BDE (CHEMIN BETONNE outil 2,
  SENS UNIQUE outil 13, PANNEAU outil 14) ; titres LANG 210, 206..209 ; vide : « VOUS NE POUVEZ PAS ACHETER DE
  NOUVELLES %s » (LANG 245). Panneau (outil 0x0E, 0x20FF5) : un clic sur une attraction, une boutique ou le portail
  choisit sa cible (B+0x2C8), aussi dans le thème moderne. World.d_count (+0x37 de 0xCCA70, 0x40DA6 / 0x40E92) ajouté :
  sauvegarde v40 (v38 et v39 se chargent). Ajouts du remake : la fenêtre sous la souris garde le clic ; les codes
  négatifs de +0x24D ne sont plus lus comme des cases.
- Arbres sur la carte PORTÉS (0x3F975) : dans l'original, une case d'arbre a un occupant négatif (= +0x26 du décor,
  posé par 0x40DA6) et pas d'objet ; animation 0xB44C1[−occupant], dessinée par 0x209B5 avec 0xD667C = 8 (→ 0x67182)
  en (case + 5, case + 2), dans l'ordre des cases. Remake : Tile.dmodel d'un décor à +0x26 négatif, lf_map_anim
  (même réduction que les objets de la carte, 1 point sur 6 × 8 ; la question « / 6, / 8 ou / 3, / 4 » reste ouverte).
- Conseiller 0x5E2C5 vérifié : aucune position au choix ; SVGA = conseiller MREQ 20 en (0, 0xB93F5 − h − 2) avec
  0xB93F5 = 480 − 0x28 (0x4DFAC), bulle HPANEL 81 / 82… / 83 en (0x20, 480 − 0x4C) jusqu'à (longueur + 8) × 4 ou 580,
  texte en (0x2E, 480 − 0x48), 139 caractères par ligne coupés au dernier espace, pas 6 ; VGA : (0x34, 400 − 0x60) et
  (0x4A, …). Le portage était déjà conforme.
- Échelle des sprites MREQ : 0x20F4C les double en SVGA agrandi (boutons des écrans, fenêtres des listes rapides),
  les appels directs à 0x55BD4 non (conseiller, boîte « NOUVEAU NOM? », entrepôt MSTSPR). Corrigé le 13/11 pour la boîte.
- Essais sous Linux (machine de la session) : gcc -O1 -std=gnu99 src/*.c sauf main_sdl.c et music_mac.c, -lm ;
  otp_headless capture maintenant aussi les écrans 0x41 (livre) et 0x44 (bourse).

## 3. Corrections du 13/11 (retours de jeu)
- Pince : l'employé tenu n'est plus dessiné à sa place (rendu du monde : classe 8 en état 0x2A sautée) et suit la souris
  à la taille du monde (dessiné dans la vue du parc, ×2), comme dans le jeu de 1994 ; remplace le dessin à l'échelle 1
  tiré de 0x20E37, contredit par le jeu.
- Clic droit sur un écran ouvert depuis la barre (achats, fiches, listes, banque, visiteurs, carte, livre, bourse,
  entrepôt) : il se ferme, comme dans l'original. Sauf l'écran de recherche (molettes au bouton droit) et la boîte
  « NOUVEAU NOM? ».
- Zoom (thème OpenThemePark seulement) : molette sur le parc, ×1 à ×4 en entiers (world_zoom, ×2 par défaut), le point
  sous la souris reste fixe ; ×1 refusé si la vue dépasserait la carte. Legacy : vue toujours 320 × 218 × 2.
  game_world_scale() donne le facteur à main_sdl.c (affichage) et à headless.c (captures).
- Correspondance des thèmes vérifiée : les deux lisent et écrivent les mêmes champs de World (attractions, boutiques,
  stands, prix d'entrée, prêts, bourse, stocks et commandes préparées, entrepôt, noms, tournées, panneaux, pince).
  Corrigé : la recherche moderne tient maintenant budget total (K+0x112) et points libres (K+0x110) comme 0x51780 et
  les affiche ; la fiche moderne d'un employé montre et règle son salaire propre (+0x9A, ± 2, comme les écrans 7..10)
  et affiche à part la paie négociée du type (+0x24 de 0xD35C0, celle que verse economy.c).

## 4. Équivalences Legacy → OpenThemePark (13/11)
| Legacy (écran d'origine) | OpenThemePark |
|---|---|
| banque 0, livre 0x41, graphiques | Finances (Comptes, Graphiques, Dernières opérations) ; prix d'entrée : Parc |
| achats 1..4, listes rapides (clic droit) | panneau Construction (onglets) |
| fiches 6..0x15, renommage 0x793B1 | fiche de l'objet + « Renommer » (World.mname, même nom) |
| listes 0xE / 0xF / 0x10 | Listes (F7) : onglets, tri par colonne, clic = fiche, « Voir » |
| état des visiteurs 0x13 | Pensées |
| nouveautés 0x12 | fenêtre Nouveautés |
| carte 0x40 | Carte : cases 0xB44DB, objets, cadre de la vue, clic / glisser = centrer |
| bourse 0x44 | Bourse |
| recherche 0x4E | Recherche (budget total et non attribué tenus comme 0x51780) |
| entrepôt 0x52 | Stocks (commandes, agrandissement) |
| panneau : pince 0x13, tournée 0x14, envoyer 0x15, désigner | fiche d'employé : Prendre, Tracer / Effacer la tournée, Envoyer… (mécanicien libre) |
| conseiller, négociations, récompenses, enchères | fenêtres du même nom |
Sauvegardes : 9 emplacements (0 = rapide « partie.sav », 1..8 = « partie1.sav »… à côté), fenêtre commune aux
deux thèmes (menu de pause : Sauvegarder… / Charger… ; menu principal : Charger une partie…), avec nom du parc,
date, argent et visiteurs lus dans le fichier (save_read accepte v38..v40).
- Écran d'accueil (13/11) : bandeau translucide à gauche (chapiteau, titre ombré, boutons), carte « en direct » en bas
  à droite ; parc de démonstration construit par build_demo() avec les données du jeu (avenues reliées au portail,
  toutes les attractions sans voie avec entrée et sortie sur l'allée, une boutique de chaque, lac, fontaines,
  toilettes, arbres, personnel), 3000 tops de simulation avant l'affichage ; la caméra se promène (sinusoïdes lentes).
- Écran d'accueil, parc de démonstration (13/11, remplace le parc construit au hasard) : c'est SAVE/DEMO.GY, le parc
  de la démo d'origine. Le fichier est la suite des blocs de la table 0xB1515 (écrits par 0x2DF12) : 0x3552 octets
  (0xD3B00), carte 64 × 64 × 4 (lien i16 — < 0 = décor posé, 0x40DA6 —, type, drapeaux), 1200 objets de 200 octets,
  puis les variables (304 668 octets en tout). build_demo_orig() repose le parc avec les fonctions du remake :
  attraction +0x16 = modèle × 200 (0x2EBB7), ancrage = case de l'objet − 0xCCEFA ; entrée = objet 6 dont +0x16 =
  attraction ; sortie = case 0x9F + côté ; station à circuit : orientation dont la case 0xB7A45 vaut 0xAB ; boutique
  +0x16 = modèle × 107 ; classe 0x18 toilettes / fontaines ; pièces de voie (classe 0x12) +0x0C forme, +0x44 forme
  dessinée, +0x79 hauteur, +0x85 attraction ; personnel +0x59 type ; puis la carte est recopiée telle quelle. Les
  visiteurs ne sont pas repris : ils arrivent par le bus pendant les 3000 tops préalables. Sans DEMO.GY, l'ancien
  parc construit (build_demo_proc) sert de secours.
- Correction trouvée grâce à ce parc : la rivière passe sous les ponts (formes 16/17) ; 0xB49C1 est lue pour les
  18 formes dans la pose d'une station à circuit et le trajet des bateaux / voitures (le remake s'arrêtait à 11).

## Annexe : index des adresses tiré des commentaires du code (13/11)

### sim.h (champs commentés avec leur adresse ou décalage)
```
CL_SIGN = 42 /* panneau : objet 0x14 en état 8 dans MAIN.EXE */, CL_TRACK = 18 /* pièce de voie */,
CL_CAR = 46 /* voiture de montagnes russes : objet classe 0x0E dans MAIN.EXE (comme le bus) */ };
/* États des visiteurs (+0x0C) */
enum { BUS_DRIVE = 0x14, BUS_UNLOAD = 0x16, BUS_WAIT = 0x18, BUS_ABSENT = 0x1A };
/* Catégories d'employés (+0x32 du type) */
/* Propriétés des types de case (table 0xB44D9) */
enum { TP_FENCE = 0x1, TP_PATH = 0x2, TP_RIDE = 0x4, TP_QUEUE = 0x8, TP_QEND = 0x10, TP_RAIL = 0x40, TP_GATE = 0x80,
TP_SHOP = 0x100, TP_LAKE = 0x800, TP_ROAD = 0x1000, TP_DOOR = 0x4000, TP_BUILDING = 0x8000 };
enum { TF_DIRT = 0x07, TF_FORBID = 0x08, TF_SIGN = 0x10, TF_ONEWAY = 0x20 };
/* Masques d'obstacles de la recherche de chemin 0x349EB */
#define MASK_PEEP 0x29CD
#define MASK_STUCK 0x29C1
#define MASK_PATHS 0x1A     /* 0x63E5D : variante du chercheur de chemin qui ne marche que sur allées, files et entrées */
#define MASK_ARTIST 0x39C5
#define MASK_MECH 0x39C1
uint8_t cls, state, saved, sub;    /* +4, +0x0C, +0x0D, sous-étape */
int16_t dir, speed, steps;         /* +0x12, +0x13, +0x14 */
int16_t link, next, follower;      /* +0x16 cible, +0x47 liste, +0x1E suiveur */
int16_t gx, gy;                    /* +0x56/+0x57 cible de la recherche de chemin */
int16_t detour, dx, dy;            /* contournement : côté (+5 bits 4-5) et point de sortie (+0x71) */
int16_t type, happy, food, drink, nausea, rides, carry, drop, mood;  /* +0x59 +0x54 +0x50 +0x51 +0xC6 +0x81 +0x63 +0xC7 +0x84 */
int32_t money, stay;               /* +0x6F, +0x82 */
int32_t born, last, since;         /* +0x5B, +0x75, +0x20 */
uint32_t ridden;                   /* +0x18 : bits « attraction déjà faite » */
uint16_t owned;                    /* +0x52 : objets possédés */
int16_t in_park, variant, pause_cd, resume, calls; /* +0x4F, +0x5A, +0x8B, +0xBC, +0xB3 */
int16_t carry_anim;                /* +0x8C : objet porté */
int32_t wear, carried, served, prizes, cost, owed;  /* +0x2E +0x3C +0x14 +0x94 +0x5B +0x38 */
int32_t built, waiting;            /* +0x3E, +0x2A */
int16_t stage_frame, show_frame;   /* spectacle : R+0x87 (décor, toujours dessiné) et R+0x89 (numéro en cours) */
int16_t mow_x, mow_y, mow_d, count_c;   /* tonte : origine du carré 6×6 (+0x64/+0x65), sens (+0x61) ; cases tondues (remake) */
int16_t lp_anim, lp_frames, lp_list; /* pièce de tête d'un looping : +0x90 animation avec voiture, +0x80 images, +0x7A voitures dedans */
int16_t lp_next, lp_frame, lp_head;  /* voiture : +0x7A suivante dans la boucle, +0x7C image, +0x7E pièce de tête */
int16_t fly_z, fly_vz, fly_g, fly_b, fly_s1, fly_s2, fly_hold; /* vol d'un éjecté : +0x5F hauteur, +0x65 vitesse, +0x34 pesanteur, +0xC4 rebonds, +0xB1/+0xB2, +0x64 */
int16_t kdir;                        /* +0xC5 : sens d'une voiture qui tourne sur elle-même */                        /* voiture déraillée : +0x98 hauteur restante */            /* pièce de voie : +0x79 hauteur, +0x44 forme dessinée (+0x0C forme dans state) */
int16_t spd_saved;                 /* +0x58 : vitesse à pied, rendue en fin de tour (bateau, voiture) */
/* tournée d'un employé (0x64641) : +0x9C 8 cases (−1 = fin), +0xAC / +0xAD indices (suivi / aperçu), +0xAE/+0xAF
case de retour, +0xB0 dernier point atteint en aperçu ; rt_pick = +5 bit 2 (désigné par le joueur) */
int16_t nobub, fount, decor_t, qflag;   /* qflag = +0x4C */     /* +5 bit 2 (bulle « déjà ça » sautée), +5 bit 8 (fontaine vue), +0x96 (horloge >> 7 du dernier décor admiré) */
int16_t cash;                      /* +5 bit 1 : vient de payer (0x68616) → CASH au dessin en état 24, effacé au 1er pas */
int16_t umbrella;                  /* +5 bit 0x80 : diverti par un artiste sous la pluie (0x32BCF), jamais effacé ; protégé de la météo */
int16_t seen;                      /* +5 bit 0x40 : posé par l'affichage (0x1D270) quand le visiteur est à l'écran et +0x8B ≤ 0 */
int16_t qslot;                     /* +0x28 : pas de la file du bus (0xB8B9C) quand il y est rangé */  /* panneau : +0x66.. sens et +0x69.. cible (attraction, boutique, sortie) */
int16_t qty, ordered, delay, elapsed, cost;   /* 0xD3C00 : stock, commande en route, délai, compteur */
/* Fiche du parc et du joueur (0xCF1E0, 0xD3B00, 0xD443C réunies) */
int16_t fw; int32_t fw_start;   /* feux d'artifice : P+0x77 (touche F, 0x14521), P+0x78 heure de départ (−1 éteints) */
int16_t nrides, ntoilets, intruders, guards, ndecor, lakes, ejected;   /* lakes : +0x7E, cases de lac */
int32_t excite_sum, seats_sum, games_sum;          /* +0x8A, +0x8E, +0x105 */
int16_t last_bus, bus_level, bus_cap;               /* +0x47, +0x49, +0x48 */
int16_t size_s, factor, hunger, dirtiness, contagion, tolerance, rep, rep_prev; /* +0x04 +0x08 +0x0A +0x0B +0x0D +0x06 +0x21 +0x22 */
int32_t happy_out, leaver_rides, leavers;           /* +0x43, B+0x6B8, B+0x6BC */
int16_t penalty;                                    /* B+0x6C0 */
int32_t dirt, toilet_use;                           /* +0x80, +0x84 */
int32_t value, build_spend[10];                     /* +0x19, J+0x37 */
int16_t up_level;                                   /* +0x4A : niveau des améliorations (recherche 5), max 19 */
int32_t led_open;                  /* B+0x42 : solde au début du livre (0x78B53) */
int32_t ghist[9][3][12];  /* séries des graphiques d'origine (0x5877B / 0x11C45) : J+0xDD argent, B+0x492 recettes, B+0x526 dépenses,
B+0x5EF bus, J+0x16D valeur des actions, B+0x2D6 entrées, B+0x36A boutiques, B+0x3FE salaires, J+0x1FD classement */   /* recettes, dépenses, entrées, boutiques, salaires, argent, visiteurs ; échelles mois/an/4 ans */
int16_t price_pct;                                  /* +0x2C0 : accueil du prix d'entrée (%) */
int16_t visitors, rivals, rival_force;   /* formulaire de nouvelle partie : 0xD66F2 visiteurs, 0xD66F6 / 0xD66F7 concurrents */
/* négociations (0x44EA5 / 0x46F27) */
int16_t wage[MAX_STAFF_TYPES];                      /* +0x24 des types de personnel (0xD35C0), modifié par les accords */
int16_t wage_idx, supply_idx;                       /* P+0xCA, P+0xE5 (100 au départ) */
int32_t t_wage, t_supply;                           /* P+0xC6, P+0xE1 : dernière négociation */
int16_t fired;                                      /* P+0xC4 : employés licenciés (cumul) */
uint8_t strike, fail_w, fail_s;                     /* B+0x681 grève, B+0x682 / +0x683 désaccords en cours */
int32_t retry_w, retry_s;                           /* 0xD3BB0, 0xD3BAC */
int16_t neg_mood; int32_t neg_last;                 /* 0xD7808, 0xD77D4 (globaux jamais remis à 0) */
int16_t econ_idx;                                   /* 0xD668C : conjoncture (7 au départ) */
/* récompenses (0x76FA3) */
int32_t res_done_pts;                               /* P+0x12C : points de recherche convertis en résultats */
int16_t destroyed;                                  /* P+0x9F : attractions détruites */
int16_t bus_avg;                                    /* P+0x51 : capacité moyenne du bus sur l'année (0x68E34) */
uint8_t cst_h; uint16_t cst_n, riv_len, kart_len; int32_t cst_v;   /* B+0x641/0x642/0x644, B+0x648/0x64A : records */
uint8_t owned[32]; int16_t nparks;                  /* 0xD66F8 / 0xD671C : pays où le joueur a déjà eu un parc */   /* résultat de l'année (0xB79FE.. : notes 1-5 et drapeaux) */              /* B+0x613 / +0x615 / +0x617 : salaires annoncés */
uint8_t J[NPLAYERS][0x222];      /* fiches joueurs 0xD3B00 (index 0 = joueur humain) */
uint8_t K[NPLAYERS][0x250];      /* fiches de parc 0xCF1E0 */
int8_t  owner[32];               /* 0xB7B52 : joueur installé dans chaque pays (−1 libre) */
int16_t created, conj2;          /* 0xD77A2 parcs créés ; 0xD668E (intérêts des concurrents) */
int32_t last_buy;                /* B+0x67C : dernier achat d'une action du joueur humain */
int16_t buyer, buyer_pct;        /* B+0x637 / B+0x63C : dernier acheteur d'actions du joueur (message 641) */
/* Séance de négociation en cours (variables 0xD77E4..0xD780C et locales de 0x44EA5) */
int floor, max, mid, span;      /* 0xD77F8, 0xD7800, 0xD77EC, 0xD77E4 (dixièmes de %) */
int demand, offer, last_offer;  /* 0xD7804, 0xD77FC, 0xD77F0 */
int32_t clock, ticks;          /* horloge 0xD3AFC, compteur des mises à jour 0xD3AF8 */
int16_t stop_x, stop_y;        /* arrêt de bus (case 0x88) */
int16_t meet_x, meet_y;        /* case de rassemblement devant l'arrêt (joueur +0x2CA) */
int16_t pl_px, pl_py, pl_qx, pl_qy;   /* plateforme ouverte (0xD662E), file raccordée (0xD662C) */
uint8_t pl_ptype, pl_etype, pl_xtype; /* types à rendre : plateforme (0xD662A), case d'entrée (+0x2BA) */
/* état vivant des modèles (copies 0xCCED0 / 0xD3C62 / 0xCCA70 modifiées par le jeu) */
uint8_t new_item;                  /* 0xD7768 : nouveauté trouvée par la recherche (voyant du panneau) */
int16_t sel_obj, route_edit;   /* 0xD6678 : objet sélectionné ; outil 0x14 (tracé de tournée) actif — posés par l'interface */
int16_t news_kind[8], news_model[8], nnews, res_flash;   /* res_flash = 0xD7768 : icône Recherche qui clignote */   /* nouveautés de la recherche à annoncer (1 attraction, 2 boutique, 3 équipement) */          /* +0x680 de la fiche du joueur : orientation d'une station à circuit (0..3, 2 au départ) */                 /* 0xD6678 : visiteur suivi dans la fiche (bulles plus fréquentes) */
/* conseiller (0x5CBDB) : message courant (n° de LANG groupe 7, arguments), compteurs par règle */
int16_t adv_cur, adv_id, adv_new, adv_name; int32_t stuck_count, lost_count, leave_count; int16_t mouse_x;   /* mouse_x : 0xBECAC, posé par l'interface */   /* +0x634 / +0x632 / +0x630 : visiteurs coincés / égarés / partants, recomptés à chaque top */ int32_t adv_a[2]; int32_t adv_last[48]; uint8_t adv_cnt[48];
Negot neg; int16_t neg_req;    /* séance en cours ; écran demandé par 0x12B1F (2 ou 4) */
int16_t weather, wind, wcount; int32_t wstart;   /* 0xB14CC (1 pluie, 2 neige, 4 orage), 0xB14CB, 0xB14D1, 0xB14CD */
int music;                 /* +0xB7 : morceau joué quand elle tourne à l'écran (0x1D87A) */
int stage_anim, show_no;           /* spectacle : +0xBC (décor posé en R+0x87), +0xBE (n° de spectacle → R+0x59) */
int loop_frames;                   /* +0xB2 (0xCCF82) : images d'un looping / tire-bouchon */
int door_kind;                     /* +0x2E (0xCCEFE) : 0x26A = entrée dessinée par orientation (0xB7AE2), 0 = aucune */
int piece_cost;                    /* +0xBA (0xCCF8A) : prix d'une pièce de voie */
uint8_t exits[64];        /* 0xB4990 : forme -> sorties (bits N1 E2 S4 O8) */
int8_t forced[64];        /* 0xB533A */
uint8_t path_type[256];   /* 0xB4D5A */
uint8_t queue_shape[16];  /* 0xB8BEF */
uint8_t border[5];        /* 0xB7E12 : bordure posée le long des allées selon y % 5 */
uint8_t qexits[18];       /* 0xB49C1 (formes 0..17) */
uint8_t qdir[16];         /* 0xB4B14 : masque d'une seule sortie → sens */
uint8_t qx[32];           /* 0xB49D3 : sorties d'une case de file selon sa forme (0x243DD) */
int8_t  tr_launch[11];    /* 0xB493A : forme de la case voisine de la station -> sens de départ (−1 aucun) */
uint8_t tr_speed[8];      /* 0xB49E5 : vitesse de l'attraction (+0x13) -> vitesse du bateau / de la voiture */
uint8_t tr_pick[16];      /* 0xB4970 : masque de sorties -> sens */
uint8_t tr_turn[11];      /* 0xB4965 : bonus de bonheur des virages (voitures) */
uint8_t tr_open[24];      /* 0xB8BD8 : forme -> bout libre (bit) */
uint8_t tr_shape[16];     /* 0xB8C01 : masque de raccords -> forme */
uint8_t tr_conn[24];      /* 0xB8BB0 : forme -> ses deux raccords (bits) */
uint8_t path_bridge[18];  /* 0xB8BC6 : 16/17 = formes de pont sur allée */
uint8_t queue_bridge[18]; /* 0xB8BEF : 16/17 = formes de pont sur file */
int16_t trk_base[4];      /* 0xB4397 (10 octets / type de voie) : 1re animation des pièces */
uint8_t trk_shape[16];    /* 0xB8C11 : raccords -> forme de pièce (255 = impossible) */
uint8_t trk_exits[24];    /* 0xB7B21 : forme de pièce -> sorties */
uint8_t trk_in[48];       /* 0xB7AEA : deux bits d'arrivée par forme (parcours 0x43689) */
uint8_t trk_rec[4][24][25]; /* fiches de forme (pointeur 0xB4399) : +5 animations de voiture par sens,
+0xD accélération par sens, +0x11 sorties, +0x12.. hauteur, +0x15 son */
uint16_t own_anim[16];            /* 0xB53A2 : animation de l'objet porté, par bit de +0x52 */
int16_t loop_grav[256];   /* 0xB4E90 : freinage dans un looping selon l'avancement (× 13 / 256) */ /* 0xB5302 prix d'une pièce / 0xB531E bonheur, selon la hauteur */
int8_t  slope_ns[5], slope_ew[5]; /* 0xB8C25 / 0xB8C2F [écart −2..2] : forme dessinée d'une pente */
/* stations à circuit, par orientation (0x2EBB7, fiches de 0x1D octets à 0xB7A45) */
uint8_t fence_shape[16], fence_mask[16]; /* 0xB8BA0 raccords -> forme ; 0xB4980 forme -> raccords (haies, murs, barrières) */
struct { int8_t dx, dy, ax, ay, bx, by; uint8_t ma, mb, sel; } lake[9];  /* 0xB8F44 (10 octets) */
uint8_t lake_sh[2][16];   /* 0xB8F9E / 0xB8FAE */
int8_t  fount_dx[6], fount_dy[6]; /* 0xB8FBE : emprise d'une fontaine (genre 4) */
int16_t st_exit[4];          /* 0xB7A45 : case de sortie (décalage de case) */
int8_t  st_px[4][5], st_py[4][5]; /* 0xB7A47 / 0xB7A49 : les 5 pièces posées avec une station de montagnes russes */
int16_t st_door[4];          /* 0xB7AE2 : animation de l'entrée-station (+0x2E = 0x26A) */
int16_t door_dir_anim[4];    /* 0xB7ADA : animation d'entrée ordinaire selon le sens */       /* 0xB8FCC : sens de la 1re voiture selon le côté de la station */
uint8_t days[12];         /* 0xB7E06 */
uint8_t bus_cap[20]; int32_t bus_price[20];   /* 0xB78CC / 0xB787C : 20 niveaux */
int16_t ware_cap[20]; int32_t ware_price[20];   /* 0xB7930 / 0xB78E0 : 20 niveaux */
int16_t adv_rule[48], adv_wait[48], adv_hold[48]; int nadv;   /* 0xBA144 : règles du conseiller (n°, A, B) */
int nent; int16_t ent_off[32], ent_obj[32], ent_tile[32];   /* 0xB4CCA : abords de l'entrée du parc */
uint16_t rider_spr[8][47];                  /* 0xB9A78 : sprite d'un passager selon le type de visiteur */                     /* 0xB7870 : avant, milieu (répété), arrière */
/* légende des pensées 0xB7958 (bonnes) / 0xB79AD (mauvaises) : 5 octets = bulle, texte (groupe 19), catégorie */
int ngate; struct { int16_t x, y, subx, suby, frame, state; } gate[8];   /* objets classe 0x14 du portail */
uint8_t tab[0x10000];              /* copie de 0xB0000..0xBFFFF : tables de l'IA des concurrents (lues par rivals.c) */
void weather_tick(Sim *s);   /* 0x12B1F : début / fin d'un épisode de mauvais temps (tous les 64 tops) */
visitors = 0xD66F2 (heureux / normaux / râleurs), country = n° de pays (son prix est payé) */
int  place_oneway(Sim *s, int x, int y, int remove);   /* 0x2B576 : flèche de sens unique sur une allée */
int  place_water(Sim *s, int x, int y);   /* 0x29340 */
int  place_kart(Sim *s, int x, int y);    /* 0x29686 */
int  place_track(Sim *s, int ride, int x, int y);   /* 0x29835 */
int  remove_track(Sim *s, int x, int y);            /* 0x2C6B8 */
int  place_fence(Sim *s, int model, int x, int y);  /* 0x287D8 */
int  place_lake(Sim *s, int model, int x, int y, int remove);   /* 0x412E0 */   /* 0x29E03 : looping, tire-bouchon, plongeon */ /* 0x2A2F1 : 1 ok, −1 hors limites, −2 bloqué */
int  coaster_open(Sim *s, int ride);                /* bouton « ouvrir » : 0x43689 + 0x41936 */
void staff_select(Sim *s, int i);                /* 0x64387 bouton 0x10 : employé désigné */
void negot_check(Sim *s);                         /* 0x12B1F, toutes les 64 ticks après 24 000 */
int  ride_call_mechanic(Sim *s, int ri);         /* 0x3302A */             /* 0x43689(·, 1) */
int32_t rivals_settle_sale(Sim *s, int winner, int32_t paid);                    /* 0x76FA3 : récompenses de l'année (joueur humain) */
void rivals_init(Sim *s, int count, int force);   /* nouvelle partie : fiches 0xBA840, joueur humain créé */
void rivals_tick(Sim *s);                         /* 0x12B1F : 0x6EE22 chaque tick, 0x49B5B après 2 000 (Business) */
int32_t rivals_year_a(Sim *s);                    /* 0x729D8 : valeur, dividendes, faillites ; renvoie Σ prêts */
void rivals_year_b(Sim *s);                       /* cumuls, cours (0x4ADE6), arrivée de concurrents (0x7401C) */
int  rivals_buy(Sim *s, int player);              /* le joueur humain achète / vend une action (0x4A571 / 0x4AAF1) */
int32_t rivals_player_k32(Sim *s, int off);      /* K+off (32 bits) du joueur */                 /* J+0x95 du joueur (somme des rangs) */
void rivals_sync_out(Sim *s);                     /* fiches → parc humain (actions) */                  /* états 58, 60, 62 */            /* bouton 0x15 : tracer / arrêter de tracer */
void staff_route_clear(Sim *s, int i);           /* bouton 0x11 : effacer la tournée */
int  staff_route_add(Sim *s, int i, int x, int y);   /* 0x64CF5 : un point de plus (8 au plus) */
int  staff_route_path(Sim *s, int i, int16_t *tiles, int max);   /* 0x64940 : cases de la tournée, pour le dessin */
void peep_eject(Sim *s, int p, int type, int from, int speed);   /* 0x66189 */
void advisor_tick(Sim *s);                       /* 0x5CBDB, toutes les 64 tops */
```

### economy.c : fonctions d'origine portées
```
0x11C45 : les neuf séries d'origine, même décalage (le classement et le bus sur un octet) 
0x4ADE6) 
0x52F37 : |= 3, 0xD7768 = 1 
0x53F13, domaine 5 : au plus 8 fois par passage ; l'achat automatique du bus (0xD7763) vaut
0x5C7D1(1)) puis menu principal, le reste de la fin d'année est
0x5CBDB : calculés par la règle 29, relus par la 30 
0x5CBDB)
0x5CE80 : un concurrent a acheté des actions du joueur il y a < 1000 tops
0x67CD4 (et 0x6804A sans effet de bord) : passagers du prochain bus 
0x67CD4 : +0x2C0 
0x68E34 : +0x3A > 64 → fiche +0xA5 
0x68E34 : capacité moyenne du bus sur l'année (P+0x51), mois m = (horloge % 12 000) / 1 000 
0x729D8 : concurrents (valeur, dividendes, faillites) 
0x729D8, parc du joueur, avant les concurrents) : argent + actions détenues (+ stocks) < 0
0x7401C / 0x73347 : arrivées, classements, réputation ; concurrents 
0x7401C : 0xB14D1 = 0 (PROVISOIRE : l'original le fait plus loin) 
0x7401C : hors Business, les attractions (table 0xCCEF2, +0x88)
0x7401C) ; parc solvable = 0. 
0x76FA3 : récompenses (après 0x729D8) 
0x78B53 : livre de comptes remis à zéro (0x7401C) 
0x79A04 : commandes bloquées (B+0x683) 
0x79A04) : si niveau < niveau maximal atteint par la recherche
0xB7930[niveau], payé 0xB78E0[niveau] (catégorie 0x14) 
0xBA144 (n° de message = texte du groupe LANG 7, A, B).
0xD3C84, +0x42) arrivent seules :
0xD668C = Σ prêts / 400 000 + 3 − hasard(6), min 1 ; P+0xCA −= indice × 100 / 128 (0x729D8) 
0xD7768 : l'icône du panneau clignote jusqu'à l'ouverture de l'écran de recherche 
0xFFFFFFCEu && P->nrides && sumdelay / P->nrides > 3 && P->present > 0x14;
```

### peep.c : fonctions d'origine portées
```
0x10000) & (unsigned)nc);
0x10000) & 4)) d = (d + 2) & 3;
0x10000) & 4)) d = o->dir;
0x11062 : 0xD66F2 (visiteurs) 
0x12B1F 
0x18A44 : pas de +0x13 (vitesse) 
0x21681 
0x21B07 : feux d'artifice (P+0x77 = 1), tous les 16 tops : bonheur += min(10, (horloge − P+0x78) / 128 + 1) 
0x21B4A : tous les 16 tops pendant un épisode (w = 0xB14CC), sauf les visiteurs protégés (+5 & 0x80) ;
0x223C1) : +0x20 = 0 avancer jusqu'au bord ; contrôle d'affluence (0x6804A contre +0x47
0x2276C) : coincé. Toutes les 50 tops : bonheur = seuil « mécontent », chemin (masque 0x29C1) ;
0x22834 : nouvelle cible au hasard (±3 cases) ; s'il est temps de partir → état 0x40 vers l'arrêt du bus 
0x22834 : nouvelle cible au hasard, ou départ 
0x22834 puis état 6 dans tous les cas (la cible peut être l'arrêt) 
0x22834) ; sur une allée qui a des sorties → il se remet à marcher (état 8) ; puis il avance. 
0x22834), sens d'avant (+0x58) sauf s'il fait demi-tour, état 8 sur une allée (+5 |= 2) sinon 6. 
0x2293A) : égaré. Au bout du pas : humeur, chemin vers la cible ; arrivé ou impossible → nouvelle
0x22BA6) : une voisine 0xED (trottoir) au hasard, puis une case entière dans ce sens 
0x22BA6) : vers l'arrêt du bus (+0x56/+0x57). Arrivé : une voisine 0xED au hasard, état 0x1E.
0x22E22) 
0x22E22) : au centre d'une case. Transcription dans l'ordre du jeu. 
0x22E22) : chaque cas termine le choix du pas (le visiteur continue tout droit) 
0x243DD : il part de la place de celui qui attend, sens inverse, et recule de 0x60 en suivant
0x243DD s'arrête là (renvoie 0) ; il reste en état 10, tourné vers l'arrière 
0x243DD) : dans la file. Décision au centre exact d'une case (sous-position 0x80, 0x80) ;
0x243DD, fin 
0x24DFE : tous les 4 ticks ; sur une image marquée +5 & 1 (1re du cycle) le visiteur reste figé et ne
0x25339 : image suivante 3 tops sur 4 ; fini sur l'image marquée 
0x253BD : compteur 0xD3AF8 
0x2540F : état 0x40, cible = arrêt (+0x2CA) trois rangées plus haut, colonne − 1 s'il est dans la même
0x2641F) : retour vers la case d'où il est parti (+0x56/+0x57), un axe à la fois. Arrivé : nouvelle
0x266D7) : vers l'arrêt du bus par pas de 128 ; à chaque pas, 0x26BDE ; sans file,
0x2698E) : rangé (+0x28 = 128) et la case devant est l'arrêt -> monte dans un bus voisin
0x26BDE(visiteur, 0x22, 0x88, 128) : se ranger dans la file du bus.
0x277E1 : un visiteur passe près d'un décor. Arbres, buissons… (outil 7) : bonheur + prix / 16 (une fois par
0x2789A 
0x2789A : une bulle n'est choisie que pour un visiteur visible (+5 & 0x40) ou suivi dans la fiche 
0x2789A) 
0x2789A),
0x280E4 
0x280E4) 
0x2845A 
0x28752) 
0x65A20 : en vol ; 0x253BD : au sol, puis il s'en va très mécontent ; 0x28752 s'il retombe ailleurs que sur l'herbe 
0x65C64 : 0xB4A06 = emplacement 9, puis deux images plus loin 
0x66189 : un passager éjecté. type 0/5 attraction détruite ou carambolage, 1 depuis une pièce de voie,
0x672A5 
0x672A5 relue dans le décompilé. 
0x672A5 tire deux fois au hasard sans s'en servir 
0x80C80(0, 0x0D) 
0xB48EC), revenir au centre (|0x80 − sous-pos| / vitesse).
0xB4970 
0xB4990 indexée par l'octet de forme (+3 de 0xB44D9) 
0xB4990[forme]), moins les interdites si possible ; suite imposée 0xB533A ou tirage 
0xB49D3[forme] 
0xB49D3[forme] moins l'arrière (0xB491C) ; entrée de l'attraction devant (0xB4B14[masque]) :
0xB49F4 
0xB4B3C 
0xB8B9C = 128, soit deux places par case. 
```

### ride.c : fonctions d'origine portées
```
0x15FBD → 0x44439 + 0x447E3) 
0x15FBD, cas 0x10) : boucle fermée ? argent ? puis les voitures. 0 ok, −1 boucle, −2 argent, −3 place 
0x1DD27 joue 0x13 à l'arrêt 
0x254D2 (bateau, état 0x12) / 0x258D9 (voiture, état 0x36) ; accidents 0x65E3D / 0x664F1. 
0x258D9 : hors piste → tête-à-queue 
0x258D9 : tête-à-queue : on tourne (0xB48F4) en filant tout droit 
0x2EBB7 
0x3006A) et circuit auto (0x30480) 
0x30803, 0x1D87A) 
0x30B19 
0x30C65 
0x31668 : on vide l'attraction (mécanicien, fermeture) 
0x31ED3 
0x31ED3) 
0x31F95 : un passager descend 
0x31F95 pour les états 4 / 0x1C : le passager reparaît sur la case de sortie (+0x73), sinon devant
0x32142) 
0x32142), file et passagers remis à 0, attraction fermée. 
0x41936 (texte 0xDB) : les voitures d'une station ; la 1re attend (état 8), les autres roulent (0x22) 
0x41936 : la 1re voiture sur la 1re pièce (non terminale) voisine de la station, les suivantes derrière 
0x41F3D : station 
0x420C7 (type 3) et 0x43BAA : voiture de monorail 
0x420C7 (état 8, en gare) et 0x42392 (état 10, roule) 
0x42392 : entrée dans un looping -> état 12 
0x42392 : la voiture de derrière (+0x61) devient la tête 
0x42392 : plus de voie -> déraillement (état 0x20) 
0x42392) 
0x42E06 : voiture dans un looping (état 12) 
0x43689 : parcours de la boucle depuis la pièce devant la station (+0x12) ; coût ou −(coût + 1) 
0x43689(attraction, 1) : records de la boucle fermée (B+0x641 hauteur max, +0x642 nombre de pièces, +0x644 valeur).
0x43A33 : voiture déraillée ; elle file tout droit, tombe, et laisse un cratère (type de case 0x28) 
0x43BAA : plus de voie → état 0x20, vitesse + (0xBECAC & 3) + (horloge & 3) ; une pièce derrière : hauteur
0x44208 : station de monorail 
0x44439 : parcours de la boucle ; relie les stations rencontrées ; coût ou −(coût + 1) 
0x448BA) : toute la
0x449FF : un passager descend de la voiture à cette station 
0x449FF), voitures retirées,
0x65D25 : virage pris trop vite sur une attraction usée → le passager est éjecté (0x66189 type 1) 
0x65E3D : attraction usée (> 0x47), au hasard 1 / (256 − (6 − vitesse) × 20) 
0x65E3D : le même tirage sert au modulo (toujours pair) puis au « & 1 » : il vaut donc toujours 0 ;
0x66189(2, passager, voiture, vitesse), seulement s'il tombe d'une pièce 
0x664F1 
0x664F1 : débris (0x496/2), une rangée plus haut pour une attraction 
0x664F1 : débris (animation 0x496/2) 
0x6662D : 0x80FE0(0, 0x23) 
0x6662D : chaque passager est éjecté (0x66189(0, passager, attraction, 5)) 
0x6662D : sens = hasard % 3 + 1 
0x6662D : usure > 2 x fiabilité au départ -> l'attraction est détruite 
0x6662D) 
0x68149 : le visiteur veut-il acheter ? 
0x68149 pose toujours la bulle du refus, quel que soit l'appelant 
0x68616 : la vente ; renvoie 1 si le visiteur a gagné (jeux) 
0xB4928[1..4] : 1er visiteur de chaque case voisine (0x204B9) 
0xB7B18 
0xB8C60[R+0x59 × 8 + R+0x36] jouée en R+0x89 ;
0xB8FD0 
0xBECAC = abscisse de la souris 
```

### staff.c : fonctions d'origine portées
```
0x32BCF : +5 |= 0x80 
0x32E81 : par mauvais temps, n'importe qui 
0x32E81 : un visiteur à divertir sur sa case ou une voisine 
0x3302A (bouton « réparer » de la fiche, 0x0F) : le mécanicien inactif (état 8) le plus proche de l'attraction
0x4C9DD : 0x80FE0(0, 0x2F) 
0x617E0 (état 22) : sur une allée → balayer ; sur l'herbe → nouveau carré, vers la voisine la moins
0x617E0 / 0x619BF / 0x6284C) 
0x619BF (état 30) : une image tous les 4 tops ; au centre de chaque case : sens du serpentin (0x61BEC),
0x61CF1 : bord de la carte 
0x61DE9 : plus loin dans la rangée (5 − c cases sur une rangée paire, c sur une impaire) 
0x61F81 : les rangées suivantes du carré, chacune balayée dans son sens, bornées aux bords de la carte 
0x6284C : sur l'herbe, saleté effacée (sans toucher au total du parc) et herbe + 1 jusqu'à 3 (rase) 
0x62913 : position dans le carré, dans le repère du sens de départ : c le long du sens, d sur le côté 
0x629DB / 0x62B9C : chemin impossible → 0x617E0 
0x62FEA : une tournée est fixée → état 48, premier point 
0x6386F 
0x6386F : état 28, image = la suivante de la 1re de l'anim 300 
0x638EF : désigné pendant le ramassage 
0x638EF : une image par top ; fini quand on retombe sur l'image de début (+5 & 1) 
0x63A85 : il suit sa tournée, point après point, en ramassant au passage 
0x64387, bouton 0x10 : le joueur désigne l'employé. En marche (24), ramassage (28) ou tournée (48) : il passera en
0x645AD : il passe en aperçu (état 44) ; son état, son sens et sa case sont mémorisés pour le retour 
0x64641 : désigné, il parcourt sa tournée en courant (vitesse 0x80)
0x648D3 
0x64940 / 0x64AC7 : les cases de la tournée, de point en point, en faisant marcher le chercheur de chemin de
0x64CF5 : un clic en mode tracé. Case d'allée, de file ou d'entrée (propriétés & 0x1A) → premier emplacement
```

### build.c : fonctions d'origine portées
```
0x193FD : 0xA3 -> 0xA9/0xA8, 0xA4 -> 0xA9/0xAA,
0x193FD : ancrage = case de l'objet − (+0x2A) 
0x193FD) : les 4 voisines de chaque case d'accroche (+0x8C ≠ 0), libres (propriétés 0)
0x193FD) : on rend à l'ancienne case et à l'ancienne plateforme leur type,
0x19A9E) : la case d'accroche choisie prend l'escalier 0x9F + côté (+0x73),
0x19A9E) : la case d'accroche elle-même ; son côté sort de l'octet +0x8C :
0x1F205) 
0x205D7 
0x205D7 → 0x2B955 
0x205D7 → 0x2C2EC 
0x205D7 → 0x412E0(…, 0, 1) 
0x287D8 : case d'herbe libre ; raccords aux voisins de même famille (propriétés communes) ;
0x28943 : aucun prélèvement trouvé pour les allées (le coût de 50 n'est qu'affiché) 
0x28E5A 
0x28E5A : le guichet se tourne vers la case posée (MSTA +0xDA/+0xD4/+0x1AA/+0xD2) 
0x28E5A passe 0 : une entrée voisine (objet 6). Si son état (= mode du modèle, +0xB0) vaut
0x29340 : case de rivière (types 139-149 = 139 + forme) ; sur une allée ou une file droite, un pont 
0x29340) 
0x29686 : piste du circuit auto (types 205-215), sur l'herbe seulement 
0x29835 (pose) : raccord à ≤ 2 pièces du même type de voie ayant un bout libre, sinon à une station 
0x29835(case, 1, modèle) depuis l'outil voie (10) : seul compte le type de voie du modèle (+0xB4) ; la pièce
0x29E03 : looping / plongeon (texte 0xAF ou 0x108) = 3 pièces droites E-O à la suite vers l'est ;
0x2A2B1 : une pièce bloquée (+5 & 4) ne change pas de hauteur 
0x2A2B1 protège aussi) ni d'une voie ouverte
0x2A2F1 : 0x80FE0(0, 9) 
0x2A2F1) 
0x2B576 : sens unique. Seulement sur une allée simple (propriété 2, case non interdite). 1er clic : la case devient
0x2B62F) : sur une allée (propriété 2) ; un objet 0x14 en état 8 et le drapeau 0x10
0x2B955 : haies, murs et barrières sont gratuits (seuls arbres et lacs sont payés) 
0x2B955 : retrait ; les voisins de la famille perdent le raccord 
0x2BCEE puis 0x28E5A(0x79, case, 1)) : ses liaisons d'après ses voisines 
0x2C2EC : on retire une case de circuit ; ses deux voisins raccordés perdent ce raccord 
0x2C6B8 : retrait d'une pièce plate ; ses deux voisins perdent ce raccord 
0x2C913 : on défait le looping, pièces redevenues droites ; compteur du modèle −1, aucun remboursement 
0x2C913) 
0x2D351 : 0x80FE0(0, 6) 
0x2EBB7 : 0x80FE0(0, 0x28) 
0x2EBB7 : R+0x87 
0x2EBB7 : l'objet est sur la case ancrage + (+0x2A), à la sous-position (+0x2C, +0x2D) 
0x2EBB7, stations à circuit : rivière / circuit auto -> une boucle déjà creusée doit toucher la station
0x32232 
0x32232 : embauché pendant une grève → état 58 d'emblée 
0x40E92 : fontaine, 6 cases libres (0xB8FBE) 
0x40E92) et petit décor 
0x412E0 : lac 3 × 3 (centre = 0xB8, bords selon 0xB8F44) ; remove = 1 pour le combler (type 0) 
0x43689) 
0x78943(2, −prix du lac) 
0xB48EC[orientation] (côté des pièces) 
0xB49C1 lue pour toutes les formes, ponts 16/17 compris 
0xB4B14, coin (3, 6, 9, 12) -> l'axe où le curseur est le plus loin. 
0xB4D5A) 
0xB7A45 
0xB7ADA). 
0xB8BA0[raccords], les voisins prennent le bit tourné vers nous (0xB4980) 
0xD662A remis à 0) et passe à l'étape suivante 
```

### world.c : fonctions d'origine portées
```
0x12452 : graine 0xD3AF4 = 0x7FBE5 au lancement 
0x12B1F (bloc des 64 tops, horloge > 24 000) : au plus 4 épisodes par an (0xB14D1, remis à 0 en fin
0x12B1F (fin) : à chaque tick, une case au hasard (hasard % 0x1000). Si c'est une allée, une file
0x12B1F : 0x6EE22 puis 0x49B5B 
0x12BA0 : feux d'artifice, 5 par top (catégorie 24) 
0x18B92 : graine 32 bits multipliée par 0xBB40E62D, tirage = (graine >> 8) & 0x7FFF 
0x18BC0 : abords du parc pour une entrée en x (paramètre 0x1000 + x). Table 0xB4CCA : 0x55 = allée
0x18BC0(0x1020) 
0x18BC0, voir park_layout() plus bas (objets du portail compris) 
0x19EEE / 0x6E7E6 : fiches des 25 joueurs 
0x1A0E0 : la carte est mise à zéro = herbe haute (type 0) 
0x1A2CA 
0x1C22A : objets 0x18 animés toutes les 16 ticks (fontaine) 
0x22E22) ;
0x28943) ; 0x88 = arrêt de bus (+0x2CA) ; autre type non nul posé tel quel ; toutes ces
0x32186 : le terrain est payé sur l'argent de départ 
0x349EB 
0x349EB, transcrit pas à pas. +0x56/+0x57 = cible (gx, gy) ; +5 bits 0x10 / 0x20 = on longe un obstacle
0x5CBDB : appelé à chaque image de jeu (0x11E93 / 0x14225) 
0x6128F : le bus repart de (63, 61) vers l'ouest 
0x613CA : arrêt 0x88 sur l'une des 4 voisines (l'arrêt est en rangée 60, le bus roule en rangée 61) 
0x6160D : un passager toutes les 4 ticks 
0x638EF, 0x25339…) : on avance d'une image, l'animation est finie quand on retombe sur
0x63E5D 
0x63E5D longe le bord jusqu'à la case de sortie 
0x6E7E6 (création du parc du joueur) : +4 = (2 − d)·40 + 100, +6 = (2 − d)·15 + 25, +0xA = 16, +0xB = 128,
0x6E7E6 : seuils « content » / « mécontent » (+0 / +2) 
0x6E7E6) 
0x7401C). Mois m = (horloge % 12000) / 1000 + 1, r = hasard(512) :
0x78943 
0x78943 : plein (49 lignes), l'original décale puis écrit une ligne de trop après le tableau ; corrigé :
0x7FBE5;  /
0xB7E12[y % 5] (108) ; si aucune, la première voisine sans propriété ni objet de type 108
0xB7F7C[0xD66F5] 
0xBB40E62Du;
0xD668C (0x1A2CA) 
0xD66F5 (niveau de départ) ; ce qui dépend des visiteurs (d2 = 0xD66F2) est posé par
```

### rivals.c : fonctions d'origine portées
```
0x10000) % (B_(J, 0x1F) + 1)) 
0x10000) % (B_(J, 0x1F) + 1))       /
0x10000) % 2) 
0x10000) % 8 == 0) { RV->owner[c] = (int8_t)i; B_(J, 5) = (uint8_t)c; break; }
0x10000) % l68;
0x10000) % m : 0;
0x12B1F) 
0x18B92 % (trait aléatoire + 1) 
0x19EEE : le joueur humain est créé au lancement 
0x2EBB7, B+0x648 / +0x64A) ; ici, cases de circuit du même genre reliées à la station. 
0x43689), variété, rivière et circuit auto 
0x49B5B  bourse de l'IA ; 0x4A571 achat / 0x4AAF1 vente d'une action
0x49B5B : bourse d'un concurrent 
0x4A571 : J achète une action du parc de `target` 
0x4A571 doublait les parts du parc de l'acheteur (J+2) au lieu du parc divisé 
0x4AAF1 
0x4ADE6 
0x4ADE6 : parts détenues ×2 lors d'une division 
0x5C7D1(2) 
0x6E7E6  création des parcs (type 7 → 3)
0x6E7E6) 
0x6EE22 
0x6EE22  mois de chaque parc (salaires, personnel, boutiques, attractions, prêts)
0x6EE22 : mois d'un parc IA 
0x7085C  modèle de visiteurs et de recettes d'un parc IA (une fois par « mois » du parc)
0x7085C : visiteurs 
0x729D8 
0x73347 
0x73347 : réputation d'après le rang et dérive des traits de l'IA (J+0x27..+0x2C). 
0x7376C 
0x73969 : montagnes russes, taille 1..6 (0xBDD92) 
0x73B82 
0x73EE8 : premier joueur assez riche 
0x7401C : arrivée de concurrents, au plus 4 par an, jusqu'au nombre choisi (0xD66F0) 
0x7401C : six classements annuels (score sur 27 bits, tri décroissant 0x811AA / 0x3F296), J+0x97..+0x9C = rangs,
0x7401C) et la bourse de l'IA 
0x76FA3) 
0x7C36D, 0x7B73E) 
0x7FFFFFF) >> 6))
0x811AA : tri rapide de la bibliothèque du jeu (pivot au milieu, pile explicite), comparateur 0x3F296 = décroissant.
0xB0000 && a < 0xC0000 ? s->r->tab[a - 0xB0000] : 0; }
0xB14CC) sont de toute façon inertes : le bloc ne s'exécute que si K+0x76 ≠ 0, champ jamais écrit. 
0xB171A + m 
0xB171A / 0xB301A) sont lues dans MAIN.EXE. 
0xB179A + best 
0xB179E + best 
0xB179E + m 
0xB17A0 + best 
0xB17A1 + best 
0xB17A1 + m 
0xB17A4 + best 
0xB17AC + l24 
0xB17AD + m 
0xB301A + m 
0xB52DA + k 
0xB52EC + U_(J, 0x95) + 1);
0xB52F8 + np - U_(J, 0x95));
0xB78CC); B_(K, 0x9A) = 0; B_(K, 0x4E) = 0;
0xB7930);
0xB79FE) 
0xB7A06) 
0xB7A0E) 
0xB7A16) 
0xB7A1E) 
0xB7A36) 
0xB7F88 (lue aussi dans MAIN.EXE) 
0xB91AC + B_(J, 0x1C) + B_(J, 0x1A) 
0xB91C5 + B_(J, 0x1C) + B_(J, 0x1A) 
0xB91F7, J)
0xB91F7, J) 
0xB9210, J)
0xB9210, J);
0xB9229, J)
0xB9229, J) 
0xB9274, J) 
0xB9274, J); if (!(pct < 0x29 || 0x3B < pct)) w 
0xB928D, J) 
0xB928D, J);
0xB92A6, J)
0xB92BF + B_(J, 0x1B) 
```

### negot.c : fonctions d'origine portées
```
0x12B1F : déclenchement ; 0x44EA5 : écran de négociation ; 0x46F27 : tour de l'adversaire ;
0x12B1F, dans le bloc « toutes les 64 ticks après 24 000 » ; rien en Simple 
0x3502B / 0x35208 / 0x3542D : états 58, 60, 62 du personnel en grève.
0x3502B : arrivé au rassemblement 
0x35208 : piétine autour de l'arrêt 
0x3542D : de retour au poste 
0x46F27 : l'adversaire baisse sa demande ; t = minuterie / 62 (9 … 0) 
```


## Audit de comportement (19/11) — banc d'essai et corrections
- Banc d'essai : petit programme lié à src/ (sans main_sdl / music_mac / headless) qui lance game_init (parc de
  démonstration DEMO.GY) puis game_tick, et imprime chaque 1000 tops : visiteurs par état, bonheur moyen, passagers
  par attraction. Rappel : l'original fait par image 0x12B1F, 0x21681 (tous les objets), 0x283A6 (bus), sans
  attente fixe (synchro écran seulement dans 0x1A706) ; 0xD6634 (vitesse) : écrit par l'ordre 0x42 (F3 / F4, menu VITESSE : −2 / 0 / 1 / 20), voir « Touches d'origine ».
- Trouvé : un tiers des visiteurs finissaient « coincés » (état 0x20). Cause : build_demo_orig ne reposait pas la
  sortie des spectacles et de l'attraction 0 (case +0x73 de la fiche hors de l'emprise lue) → passagers rendus au
  guichet, sur une case d'attraction. Corrigé : sortie prise dans +0x73 (x = % 64, y = / 64).
- Trouvé : 9 attractions sur 22 sans aucun passager en un an. Cause : guichets posés avant la recopie de la
  carte, donc jamais tournés vers leur file (0x28E5A) ; queue_ride_at exige « sens du guichet + 2 = côté de la
  file ». Corrigé : sens +0x12 du guichet relu dans DEMO.GY (door_face). Restent sans passager dans la démo :
  stations à circuit (montagnes russes 11, rivière 39, karts 41 : guichet d'origine sur l'autre case de la
  station, 0x22 / 0x60 de DEMO.GY) et l'attraction 55 (file d'origine non reliée au guichet).
- 0x31F95 : sans sortie, le passager repart du centre du guichet avec +0x14 = 0 (le remake mettait 256 / vitesse).
- Écarts relevés, non corrigés : 0x2FB85 appelle 0x2DEF8 si la tête de file n'est pas en état 0x0C et lit +0x4B
  (−1 : attend que l'objet +0x61 perde +5 & 8) ; 0x65F71 (accidents, états 6 / 7 de l'attraction) absent ;
  0x24DFE remet la tête de file de l'attraction à 0 même si ce visiteur n'est pas la tête, et appelle 0x672A5 /
  0x2789A même après l'abandon ; 0x31F95 choisit le sens par la forme de la case (0xB44D9 & 0x20 → 0xB44DC) hors
  circuits.
- 0x67CD4 : pourcentage +0x2C0 = A × 100 / (0xD3818 + 0x48) ; le remake divisait par +0x48 + réputation (corrigé).

## Retours de jeu du 19/11 : bulles, bonheur, fumée, barrières — corrigés
- Aiguillage des employés 0x21681 (classe 8) : liste d'états à 0x21D61 (31 octets, repnz scasb, ecx = 0x20),
  table de saut 0x21D80 indexée par ecx restant (état liste[k] → table[31 − k]). Relevé : 2 0x326DA, 4 0x32A06,
  6 0x32BCF, 8 0x33133, 10 0x33482, 12 0x33742, 14 0x33AF3, 16 0x33BF1, 18 0x333CB, 20 0x33F14, 22 0x617E0,
  24 0x62FEA, 26 0x62CBB, 28 0x638EF, 30 0x619BF, 34 0x629DB, 36 0x62B9C, 38 0x6369E, 40 0x63803, 42 0x63A85,
  44 / 46 0x64641, 48 0x63A85, 50 0x64641, 52 0x34149, 54 0x3455A, 56 0x34728, 58 0x3502B, 60 0x35208, 62 0x3542D.
- Mécanicien transcrit (staff.c, mechanic) : 8 cherche toutes les 200 tops le guichet (classe 6 / 0x1C) d'une
  attraction usée (+0x2E > 39, +0x4D du guichet libre, attraction pas à −1), réserve (+0x4D), état 0x12 (anim
  0x17C / 2), +5 |= 2 ; 18 fin d'animation → vers le guichet (état 10, puis 12) ; 12 ferme (+0x4B = −1, +0x61 =
  mécanicien, 0x31668), puis fait le tour des cases de l'emprise dont +0x8C du modèle ≠ 0 et, sur chacune, POSE
  LES BARRIÈRES : objets 0x14 état 2, un par bit de +0x8B + point (sous-positions 0xB8CAE/0xB8CAF = (128,0)
  (255,128) (128,255) (0,128), animations MSTA 206 / 207 = 0xB8CB0) ; retour au guichet, 14 répare (−5 d'usure par
  fin d'animation) ; 16 refait le tour en RETIRANT les barrières (0x2053E(case, 0x14, 2)) ; rouverte (+0x4B = 1,
  sauf noms 0xDB / 0x16 / 0x17 : valeur gardée en +0x58) ; 0x33E3F : réparations + 1, flâne vers une case à ±8
  (état 20, 0x33F14) jusqu'à une case d'herbe sans autre employé → 8. Le remake allait devant le guichet, réparait
  sans tour ni barrières. Bug d'origine corrigé : 0x33F14 retire des cibles au hasard sans limite (64 essais ici).
  Barrières : CL_BARRIER (48), dessinées comme 0x1F8F8 état 2 (sous-position, image suivante à chaque image).
- Fumée (0x1D87A) : usure ≥ fiabilité → attraction dessinée avec y + (horloge & 3) − 1, puis l'animation R+0x8E
  (posée à la construction : MSTA 0x2CE / 2 = 359, 4 images) au même point ; image suivante sauf quand
  horloge % (2 × fiabilité − usure) = 0. Remake : champ lp_anim de l'attraction (inutilisé pour la classe 4).
- Bulles : +5 |= 0x40 (0x1D1BA..0x1D270) n'est posé QUE si l'outil courant 0xD6670 = 8 (désigner) et que la souris
  (0xBECAC / 0xBECAE) est SUR le visiteur : x − l/2 ≤ souris x < x + l/2, y − h ≤ souris y < y (l, h = octets +2 / +3
  de l'image MFRA), avec +0x8B ≤ 0. Le remake prenait « visiteur dans la vue » → bulles et pauses sur tout le monde.
  La bulle n’est pas animée dans l'original (MSTA[+0xB7] seulement) ; durée +0xB9 décrémentée à chaque top (0x21AA8).
- 0x2789A est appelé avec 0 par la marche, la file (0x24DFE) et la sortie (0x266D7) : la pause (état 0x1A) est
  permise dans les trois ; avec 1 par l'artiste (0x32BCF) : bulle sans condition de souris, état 0x3C.
- Artiste (0x32BCF) : toutes les 16 tops (+0x14), UN SEUL visiteur de la case visée (+0x4D) — le premier dont le
  bonheur ≤ seuil « content » — reçoit + salaire / 2 + 16 (puis pause forcée 0x2789A(…, 1)) ; s'il n'y en a pas,
  l'artiste redevient inactif (état 2, 400). Le remake donnait le bonus à TOUS les visiteurs de la case toutes les
  16 tops : bonheur qui s'envole par à-coups. Corrigé.
- Bonheur, sauts relevés au banc d'essai et conformes à l'original : jeu perdu (−(+0x69 + prix)), après un tour
  (+hasard(32) + excitation / 2), fontaine (+200), refoulé au portail (−250).
- Note : la tête de file mise en pause (0x1A) fait échouer 0x30B19 qui remet +0x1E de l'attraction à 0 (file bloquée
  jusqu'aux 6000 tops) ; le garde-fou du remake (queue_wait) la remet en tête : bug d'origine corrigé.
- Rachat d'un terrain (0x56532 cas 0x0E) : le bouton d'achat ne dépend que de « pas encore de terrain »
  (joueur +5 = −1) et du prix ≤ 0xD6718. 0xD66F8[pays] (parcs déjà eus, +1 à chaque vente, 0x7B73E) ne sert
  qu'au drapeau de la carte (0x575A7 : 0x2B4 / 0x2B5) et au test « tous les pays » (0x5C04F) ; les propriétaires
  +0x1A sont remis à 0xFF par 0x19EEE. Le remake interdisait de racheter un pays déjà eu : corrigé (game.c).
- Son de recherche (0x80FE0(0, 0x30), RESRCH) : dans 0x53F13, seulement aux cas 1 (attraction), 2 (boutique) et
  4 (équipement), avec 0xD7768 = 1. Ni l'amélioration d'une attraction (cas 0, silencieuse, sans message) ni la fin
  d'un domaine ne sonnent. Le remake sonnait aux deux : corrigé (economy.c).
- Sorties fixes (fin de 0x2EBB7) : +0x73 = ancrage + (+0x32) (−9999 = pas de sortie). Si le nom (+0x22) vaut 100
  (LABYRINTHE), la case +0x73 ELLE-MÊME devient 0xA1 (escalier vers le sud) et l'entrée reste à +0x30, sans outil ;
  sinon, si l'entrée a une image et +0x8C ≠ 0x0F : outil 0xB (placer l'entrée) et, pour un spectacle (mode 0x1E), la
  case +0x73 devient 0xA2 (escalier vers l'ouest) — la sortie n'est pas à placer. Vérifié sur DEMO.GY (labyrinthe
  (5,49) → 0xA1 en (5,51) ; spectacles : 0xA2 en ancrage − 197, entrée en ancrage − 132). Le remake transformait la
  case de plateforme VOISINE en escalier pour le labyrinthe et demandait de placer la sortie des spectacles :
  corrigé (build.c, fixed_exit ; place_door termine la pose d'un spectacle après l'entrée).
- Clic droit sur la vue (0x145FB → 0x1788D(0x1D)) : B14C2 = 4 ; outil 5 (station) : orientation + 1 (mode 6) puis
  ordre 0x24 ; outil 10 (voie) : ordre 0x14, mode 2 (descendre) ; sinon ORDRE 0x24 sur la case visée 0xD6676.
  Ordre 0x24 (exécuteur 0x2CCF8 : liste 0x2CD30, table 0x2CD53 → 0x2DAF7) : outil 0x11 en cours → sa pose est
  annulée ; case à sens unique (drapeau 0x20) → drapeau retiré ; sinon démolition 0x205D7. Le bouton droit TENU
  (0x18003) ne sert qu'aux boutons 0..3. Remake : option « Clic droit sur le parc » (reglages.cfg, clic_droit=0/1) :
  annuler / glisser la vue (remake) ou démolir (1994) ; en Legacy, démolir est imposé. Non repris, volontairement (effet de bord du clic droit) : la démolition
  qui suit la rotation d'une station. Bouton « ? » (outil 8, désigner) ajouté devant les onglets Construction du
  thème OpenThemePark. Fenêtre Options refaite : Affichage, Commandes, Son, Partie, une explication par réglage.
- Intrus (classe 0x1A) transcrits (staff.c) : aiguillage 0x21681 état 1 0x4C696, 2 0x4C864, 3 0x4C9DD, 4 0x4D1CA,
  5 0x4D644, 6 0x4D69C, 7 0x4DA0C, 8 0x4D88D, 9 0x4DAD1, 10 0x4DD81 ; création 0x4C592. Ils arrivent À PIED par la
  route (63, 61) vers l'ouest (bruit 0x2D à chaque case), escaladent l'arrêt de bus (case 0x88, +0x4D) et entrent par
  une allée voisine — le remake les téléportait devant le portail. Dans les allées : même choix de sortie que les
  visiteurs (0xB4990 / 0xB533A ; tel quel, la voisine est lue avec ses PROPRIÉTÉS dans 0xB4990) ; artiste sur la case
  → agressé (0x3F, 2000) et bagarre (état 10, 200) ; bout de file d'une attraction usée < 0x28 → il remonte la file
  (état 4, sorties 0xB49D3) jusqu'au guichet, use l'attraction de +1 par top jusqu'à 0x28 (état 5), redescend ; en
  mode Business, boutique voisine avec stock → va dessus (état 9), stock >>= 2, revient ; hors allée → perdu (état 6,
  chemin 0x32 / 0x39CD) ; vol à la tire sur le premier visiteur de la case : argent −1/4, et s'il a des objets :
  cri 0x2F, pause, objets perdus, bonheur −(100 + hasard 64). +5 & 2 (« repérable par un garde ») = flags & 4.
  Arrivée (0x12B1F) : R = réputation − gardes − intrus − décors/8 − lacs + K+0x97/8 + prix/32 (K+0x97 = usure moyenne
  des attractions, calculée au moment du tirage depuis le 26/11 ; avant : 0) ;
  hasard(512) ≤ R → 1 intrus, puis 16 tirages hasard(1024) ≤ R jusqu'à 4. Gardes : portés le 26/11 (voir plus bas). Bug d'origine corrigé : en bagarre, 0x4C9DD remettait l'image
  de marche.
- Bonheur 0x672A5 relu ligne à ligne contre peep_mood : conforme (entrée, tour, descente, contagion, case sale,
  toilettes, vomi, faim / soif, file, marche, égaré, séjour > 8000, bonus « toutes les attractions faites »).
- Visiteurs fantômes (partie de test, 19/11) : 451 visiteurs « coincés » (état 0x20) empilés sur une case du
  labyrinthe, comptés dans les présents et la barre de bonheur. Cause : la tête de file (+0x1E de l'attraction)
  n'était jamais libérée quand ce visiteur quittait la file ; chaque nouveau venu trouvait la place prise, faisait
  demi-tour (0x243DD : 0xB49D3 & ~m = 0 → 0xB4970[0] = nord pour une file d'une case) et entrait sur l'attraction,
  où 0x2293A ne trouve jamais de chemin. Dans l'original, 0x2FB85 appelle 0x30B19 toutes les 8 tops : une tête qui
  n'est plus en état 0x0C / 0x4A ou vise une autre attraction est refusée et +0x1E = 0. Repris (ride.c). Ajout du
  remake (peep.c, stuck) : un visiteur coincé sur une case d'attraction / boutique / bâtiment est reposé sur l'allée
  la plus proche (rayon 3) ; la partie de test se vide en ~8000 tops.
- Récompenses (0x76FA3) revérifiées contre le désassemblage (19/11) : seuils, primes et conditions identiques
  (technologie K+0x12C / (années + 1) ; sécurité si K+0x82 : (K+0xCC − K+0x82 / 4) × 16 + K+0x93 − 3 × K+0x97 −
  K+0xA1 / (a + 1) − 128 × K+0x9F / (a + 1) ; popularité si parc ouvert K+0x18 : K+0x33 × 100 / (K+0x51 × 12) ;
  variété ; ambiance si K+0x1F : K+0xAE contre K+0 / K+2). K+0x93 / K+0x97 / K+0xAE = fiabilité moyenne, usure
  moyenne et bonheur moyen relevés par 0x68E34 (somme sur les attractions / visiteurs entrés, divisée par K+0x82 /
  K+0x1F) : le remake les calcule au moment du bilan (mêmes sommes). Écart corrigé : K+0x12C n'augmentait pas pour
  les équipements découverts (cas 4 : + coût × 8) ni pour le domaine 5 (+ 0x28 par amélioration du bus / entrepôt) —
  la note « technologie » était donc trop basse.
- Accidents des attractions classiques (0x65F71) PORTÉS (ride.c, ride_accident) : appelé au départ (0x31ED3) et à
  chaque image tant que la durée court (0x2FB85). Conditions : usure > 0x11, hasard & 0x3F = 0x3F, vitesse +0x13 > 6,
  passagers. Nom 0x18 / 0x1E au départ : animation 0x4C8/2 / 0x4CE/2 et arrêt (phase 3) ; en marche : noms 0x62 /
  0x65 / 0xAE → animation 0x4C4/2 / 0x4CA/2 / 0x4C6/2 au bout du cycle (phase 6 → 2 ; 7 → 3, +0x5F = saved_anim),
  les autres → premier passager éjecté (sens hasard % 3 + 1, 0x66189(0, …, 5)). Avec la vitesse par défaut (4)
  il n'y a jamais d'accident : il faut pousser la vitesse au-delà de 6.
- Éjectés qui grossissent (0x1D5C5, états 0x44 / 0x46) : dessinés par 0x67182(image, x, y − z/4, l + 10 × +0xB1,
  h + 10 × +0xB1) — chaque élément placé et étiré dans le rapport (taille << 8) / taille voulue (0x66DFA). Porté :
  anim_draw_scaled (assets.c), plus proche voisin. L'état 0x32 (0x1D4C6) n'est pas agrandi.
- Son d'explosion (35 EXPLOD3) : un seul appel dans tout MAIN.EXE, 0x6662D (attraction détruite par l'usure > 2 ×
  fiabilité) ; ni les éjections ni les déraillements ne font de bruit d'explosion.
- Menu principal (remake) : logo « theme PARK » lu à l'exécution dans l'écran de titre d'origine MMENU-0.DAT
  (320 × 200, palette MPALETTE.DAT), cadre en (58, 17) − (263, 52), affiché à la largeur du bandeau, avec une
  étiquette jaune « Open » dessinée par le remake sur son coin. Sans ces fichiers : l'ancien titre en texte.

## Démolition, escaliers, ponts — 20 novembre 2026
- 0x205D7 → écran 0x4A (0x78B7E / 0x78F89) : confirmation avant de supprimer une attraction ou une boutique ;
  titre = nom du modèle, texte LANG 283 (« … VOUS A COUTE %d ») ou LANG 284 si posée depuis moins d'un mois
  (+0x38 dû, remboursé). Oui (MREQ 185) → 0x31748 / 0x35C4A, Non (MREQ 187). La simulation est figée pendant
  la boîte. Remake : même boîte en thème OTP (fenêtre modale), et aussi depuis le bouton « Démolir » des fiches.
- 0x31748 : la case +0x73 (sortie) redevient 0 si c'est un escalier (forme & 0x20) — toutes attractions, labyrinthe
  et spectacle compris (le port ne le faisait que pour les modes 4/6/28). Les barrières (objets 0x14) de l'emprise
  sont libérées. Remake : un escalier orphelin (parcs déjà abîmés) se détruit au bulldozer.
- 0x28943 : une allée posée sur une rivière droite (types 0x8B..0x95, 0xB49C1 = 5 ou 10) devient un pont 0x65 / 0x66.
  0x28D5A ne recalcule pas les cases 0x40 (ponts). 0x2BA40 : détruire le pont rend la rivière droite 0x90 / 0x91.
  Seule la rivière a des ponts : le circuit auto (0xCD+) refuse les allées (propriété 0x40 hors 0x8B..0x95).

## Boutiques : vendeur et panneau « épuisé » — 20 novembre 2026
- Pose (0x357xx) : par case k < 6 dont l'animation modèle +0x2B[k] ≠ 0, un objet 10 (+0x0A = MSTA[+0x2B[k]],
  en pratique seulement k = 0, égal à l'icône +0x26) ; **+0x5F = MSTA[+0x28]** (animation de service) si non nul.
- Dessin 0x1ECD6 (états 2 et 4) : éléments de l'image (0x80 = client en tête de liste +0x47, sprite remplacé par
  0xB9D68[+0x59]) ; puis **+0x5F toujours dessiné** (le vendeur, immobile hors service) ; puis, si le modèle a une
  marchandise (+0x67 ≠ −1) et que son stock (0xD3C04 + 14 × n) vaut 0, le panneau MSTA[0x49C / 2].
- Le port n'affichait +0x5F que pendant un service : corrigé au dessin (1re image de +0x28 au repos).

## Éjections dans les virages (0x65D25) — vérifié le 20 novembre 2026
- Appelée par 0x42392 à chaque pas de chaque voiture portant un passager (+0x47), sur la pièce de la case :
  forme dessinée +0x44 de 1 à 4 (virages), usure de la station +0x2E > 0x11, RND & 0x3F == 0x3F (1 sur 64),
  |vitesse de la tête| > 0x23. Éjection type 1, station +0x30 − 1 (à bord) seulement.
- Le port était conforme, sauf qu'il retirait aussi une place (+0x26) : corrigé. Le seuil d'usure (17) est très bas :
  une attraction à virages rapides éjecte souvent dès qu'elle n'est pas toute neuve, comme dans le jeu.

## Passagers dessinés (0x69840, 0x1DD27) — 20 novembre 2026
- 0x69840 (attractions, catégories 0, 1, 5, 7, 9 en marche) : tableau de 40 = liste +0x47 (36 au plus) ; plus de
  passagers que de places → les premiers de la liste mis à 0 ; moins → places −1 (vides). Indice de départ = nombre de
  passagers (catégories 0/1 : + (+0x20 % places), rotation). Chaque élément 0x80 recule jusqu'à la 1re case non nulle,
  la vide, et dessine le passager (−1 : rien). Les nouveaux entrant en tête de liste, chacun garde sa place.
  Le port prenait la liste dans l'ordre : les sièges changeaient quand un visiteur entrait. Corrigé (cat. 8 inchangée).
- 0x1DD27 (voiture sur la voie) : éléments ordinaires sauf le sprite 0xBA ; éléments 0x80 = passagers successifs de
  la voiture (+0x47), sprite 0xB9A78[type] ; voiture vide : rien ; monorail hors état 0x22 : place sautée.
  Le port dessinait l'image telle quelle (toujours le même visiteur, même voiture vide). Corrigé.

## Mécanicien au repos (0x33133) — 20 novembre 2026
- Image + 1 tous les 4 ticks ; quand l'image marquée « début de cycle » (+5 & 1) revient, si elle est la 1re image d'une
  animation de la liste 0xB8CA0 (0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0), on passe à l'animation suivante ; la dernière
  (0xCC) n'a pas de suivante et boucle. Le port bouclait sur 0xC7 (= 0x18E / 2, le mécanicien qui sort sa clé) :
  corrigé (table lue dans MAIN.EXE, rules.mec_idle). Seul le mécanicien utilise cette table.

## Dessin des voies et des wagons, relu (0x1F205, 0x1DD27, 0x1D87A) — 20 novembre 2026
- 0x1D87A (attraction) et 0x1DD27 (wagon) : origine de la case + (24 × sous-x / 256 + sous-y / 32, sous-y / 16) en
  320 × 200 (SVGA : × 2), comme obj_screen ; plus de « PROVISOIRE » sur ces calages.
- 0x1F205 (pièce de voie) : centre de la case (+12, +8) ; poteaux tous les 12 (formes 12 et 15 : un de moins) ; voie à
  −(hauteur + 1) × 12 ; monorail à −24 ; **looping (états 0x13 / 0x15) à −(poteaux dessinés + 1) × 12** (le port
  utilisait la hauteur : un cran trop haut pour les formes 12 et 15). Corrigé.
- 0x1DD27 état 0x20 (wagon déraillé) : image fixe MSTA[0x3C2 / 2] si l'attraction est le modèle de nom 0xDB, sinon
  MSTA[0x146 / 2], éléments ordinaires seulement, y − hauteur de chute (+0x98). Le port prenait une voie droite. Corrigé.

## Réparations abandonnées (partie du joueur, 20 novembre 2026) — corrigé dans le remake
- Sauvegarde du joueur : attraction fermée pour réparation (+0x4B = 0xFF) avec le mécanicien noté pointant un
  mécanicien parti ailleurs ou rentré (état 20), réservation (+0x4D) d'un mécanicien redevenu libre, et 18 barrières
  restées en place. Causes : chemin introuvable entre deux points du tour (retour au repos sans rouvrir), grève,
  employé déplacé. Le jeu d'origine semble avoir les mêmes trous (non vérifié sous DOSBox).
- mech_sanity (staff.c, toutes les 64 tops) : rouvre l'attraction si son mécanicien ne s'en occupe plus, efface la
  réservation orpheline, retire les barrières hors d'une attraction en réparation. Sur la sauvegarde : les trois
  attractions bloquées repartent, les mécaniciens les reprennent normalement.
- Le « sprite bizarre » à gauche de la station des montagnes russes : le petit personnage fait partie du sprite
  d'origine de la station (MSPR 994, orientation 2) ; le panneau rayé à côté est la pièce de bout de station
  (image 276). Rien à corriger. La fiche « Intrus » venait du clic sur cette pièce de voie (classe 18) : corrigé.

## Hors les murs (rangées 57-59)
Le setup 0x18F88..0x19302 ne pose le drapeau 8 que sur le mur (rangée 56), les rangées 60-63 et la case (32, 58)
(0x3A83, devant l'arrêt de bus). Le curseur (0x14B54..) et la caméra (0x184DF) bornent seulement à 0..63, et DEMO.GY
n'a aucun drapeau sur 57-59 : l'original laisse construire hors les murs. Le TF_FORBID global du remake est retiré.

## Pointeurs de la souris et outil 8 (« ? »)
- 0x116E4 / 0x7DDD7 : pointeur = MPOINTER[0xB52C1[outil 0xD6670]] dans le parc (0x11E64), MPOINTER[0xB52C1[0]] sur les
  écrans d'origine ; coin haut-gauche sur la souris (0x7D000), à la résolution 640 × 480. Images : 1 main, 3 truelle
  (outils 1-4 : haie, allée, file, rivière), 5 « ? » (outil 8), 6 pince (0x13), 7 clé (0x14 tracé, 0x15 envoyer), 8 / 9
  (0x17 / 0x18). Remake : curseur système SDL refait à chaque changement ; bulldozer (outil du remake) = image 4, inutilisée.
- Outil 0 (main) ≠ outil 8 (« ? ») : 0x20FF5 ne choisit visiteurs (2), employés (8) et intrus (0x18) qu'avec l'outil 8 ;
  attractions, entrées et boutiques avec 0 ou 8. Bulles au survol (0x1D1BA) : outil 8 seulement. Outil 8 posé par
  Échap (0x142F1, code 1), le bouton « ? » du panneau (0x1629D) et son clic droit (0x17BA7) ; après une pose, outil 0.
  Le remake confondait les deux (« ? » = aucun outil). Legacy : règle d'origine ; Échap avec l'outil 8 déjà pris ouvre
  le menu du remake. Thème OpenThemePark : sans outil on désigne tout (commodité), le « ? » montre le pointeur d'origine.
- Remake : curseur à la taille de celui du système (Mac : Accessibilité > Pointeur, relu toutes les 2 s ; Windows
  SM_CYCURSOR ; Linux XCURSOR_SIZE), image × arrondi(hauteur / 12 points) : × 2 pour le curseur standard.
- Remake : Options > Affichage > Taille (100 à 200 %, reglages.cfg taille_interface) agrandit l'interface du thème
  OpenThemePark (plancher 960 × 600 points) ; fenêtre Options en onglets pour tenir dans cette hauteur.

## Langues (remake)
- LANGn-0.DAT : 0 anglais, 1 allemand, 2 italien, 3 espagnol, 4 français (vérifié sur les noms de boutiques). Le jeu
  d'origine n'en charge qu'un ; le remake le recharge à chaud (game_set_lang) et renomme les articles du menu.
- Textes du remake : écrits en français dans le code, traduits par T() (i18n.c, table i18n_table.inc : fr, en, de,
  it, es). Traduction au dessin (ui_text : format, ou texte d'un « %s » seul ; ui_text_width ; text_wrap ; toast ;
  message de la simulation). Défaut : anglais (reglages.cfg langue=0) ; les tests restent en français (tr_lang = 4).
- Pluriels : « %.0s » consomme l'argument « s » quand la langue ne fait pas son pluriel ainsi.

## Textes dans la vue : arche d'entrée et guichets
- Nom du parc (0x19xxx) : sprintf(B+0x20, « %s   », nom saisi) : l'arche (0x1F8F8) fait défiler le nom suivi de 3 espaces.
- Guichets (classes 6 et 0x1C, 0x1C5E9) : « %s %d.%d  » (0xB00F0 : nom du modèle, version / 10, % 10), 6 caractères
  défilant d'un cran tous les 8 tops (R+0xBB), petite police 0xBA2FC, couleur 0xD7773 ; décalage selon le côté (+0x12) :
  0xB16C8, ou 0xB16D0 si le guichet du modèle (+0x2E) vaut 0x26A ; écran 640 (÷ 2 en VGA). Remake : le cran suit
  l'horloge (horloge / 8) au lieu d'un compteur avancé au dessin.
- Labyrinthe (0x69840, catégorie 8) : les décalages 0xB4E5A sont de l'écran 640 (en SVGA agrandi, seules les tables de
  sprites sont doublées au chargement) ; le remake dessine à l'échelle des sprites d'origine : ÷ 2. Avant, l'animation
  (visiteur perdu) s'affichait jusqu'à 85 points à droite du labyrinthe.
- Ouverture du parc (0x20FF5, K+0x18 = 1) : 0x80568(0, 0x15 ATMOS2, 3, 0xB14B4). 0x805A4 : si la boucle ne joue pas,
  voie neuve au volume 0x4100 (moitié) ; le fondu 0x803E0 (20 Hz, +0x200) ne fait que MONTER vers cible × 256, donc
  avec 0 visiteur (cible 0) la foule reste à mi-volume jusqu'au prochain changement de 0x12B1F. Remake :
  music_sfx_loop_open, déclenché au passage fermé → ouvert ; la foule se tait en quittant la partie.
- Sons des visiteurs (dessin 0x1C9E2, manqués par Ghidra, lus dans le désassemblage) : état 26 (pause, bulle) et
  visiteur choisi (0xD6678), un par image (0xD6630, remis à 0 par 0x1B837) → 0x80FE0 : bonheur < 0 → 0xB4C9A[type]
  (11 GRPBOO1), < K+0 → 0xB4CAA (10 GRPBOO), sinon 0xB4CBA (2 GIGGLE / 5 LAUGH en alternance de type) ; états 8 et
  26, +0x14 = 1, case avec déchets ≥ 4 (+3 & 4) → 0x26 (HURRAY). Banque : n° = rang dans SNDS0-0.TAB + 1.
- Fanfare d'ouverture : touche O (0x1403B, code 0x18 de la table 0x13CDA) → K+0x18 basculé ; ouverture : 0x80990
  (arrêt de la musique) puis 0x80A20(0x13) (morceau 0x13) et la foule 0x80568 ; fermeture : 0x19334. Le clic sur
  l'entrée (0x20FF5) ne lance que la foule. Remake : les boutons « Ouvrir le parc » suivent la touche O.
- Boucle des morceaux (boucle principale 0x11C77) : seul un morceau 1..0x11 (attractions) est relancé à sa fin
  (0x801A0 si 0x82174 le dit fini) ; 0x12 et au-delà (fanfare 0x13, négociation, fins de partie) se jouent une fois.

## Relevé des sons (tous les appels 0x80C80 / 0x80FE0 / 0x80568 / 0x80A20 du désassemblage)
- Ajoutés : DIG à la pose réussie d'une haie, allée, file, lac (exécuteur 0x2CCF8, ordres du joueur seulement) ;
  ROLBLD pour le circuit auto (0x29686, et non DIG) et après chaque pose de looping (0x29E03) ; HAMMER (0x16) du
  mécanicien aux états 12 / 14 / 16 quand +0x20 % 5 = 0 (0x1E9A7) ; négociation (0x44EA5) : bruitages coupés et
  morceau 0x12 à l'ouverture, échec GRPBOO2 (0x0C), accord HURRAY1 (0x27) ; variantes de clic : BUTTON3 (0x1A)
  démolition 0x78F89, renommer 0x793B1, livre 0x77B08, fin d'année 0x7401C, formulaire / carte du monde 0x576FE,
  BUTTON2 (0x19) achat du terrain 0x56532, BUTTON6 (0x25) enchères 0x7B73E.
- Déjà en place : BUTTON, BUSCOME / BUSAWAY, CSTSTOP et sons de pièces (0x1DD27), DIG démolition, ROLBLD voie,
  SICK, FLUSH, CASH, humeurs, HURRAY, HURRAY2, THUNDER, EXPLOD3, THUGBKE, CRY, RESRCH, ATMOS2, bourse (0x4B56C),
  entrepôt (0x79A04), recherche (CHEMIST), feux d'artifice (0x1B.., ROCKET), morceaux d'attractions, 0x13, 0x14 / 0x16.

## Films FLC (0x5C04F → 0x60C44, script 0x5FC16) — src/movie.c
- 0x5C04F(1) : DATA/WINGAME.DAT, tous les pays possédés (0x7C36D) ; 0x5C04F(2, n) : DATA/RIDEANI.nnn, code 14 dans la
  fiche d'une attraction (écran 0x14, 0x3C1CD), n = n° du modèle (16 → 9), puis la vue se centre dessus. Fichier absent
  (0x115DB) : rien.
- Fichier : morceau 0xAF12 (images, largeur, hauteur) puis images 0xF1FA lues à la suite (taille ignorée) ; morceaux
  4 palette 6 bits, 7 SS2, 0x0C LC, 0x0F BRUN, 0x10 copie. On joue exactement « images » images (la dernière, de bouclage,
  ne l'est pas).
- Scripts (code 0x5BF14…, 7 octets : image, ordre, argument) : 'M' morceau 0x80A20, 'S' bruitage 0x80C80 (0 = tout couper).
  0x5BF14 partie gagnée ; 0x5BF45 n° 6 ; 0x5BF99 n° 8 ; 0x5BFDF n° 9 et 16 ; sinon 0x5BF37. Morceau = 0xBA0FF[2n]
  (remplace l'argument de la 1re entrée de 0x5BF37, et de 0x5BF45 hors boucle) ; 0xBA100[2n] ≠ 0 : rejoué jusqu'à un
  clic ou une touche. Avant et après : musique et bruitages coupés ; après, la foule (0x80568) si le parc est ouvert.
- Cadence 0x6123D : 0xBA7E8 = 2 centièmes de l'horloge DOS, qui n'avance que de 5,5 centièmes → ~18 images/s.
- Remake : bouton « FILM » dans la fiche d'attraction du thème OpenThemePark quand le fichier existe.
- Intro (F4 du menu, 0x1A836 : l'original quittait pour INTRO.EXE). INTRO.EXE (LE, 3 objets : code 0x10000, données
  0x40000) a le même lecteur que MAIN.EXE (0x1064C, ordres 0x10310). DATA/INTRO.DAT : 1 727 images 320×200 (morceaux
  4, 7, 0x0F, 0x10). Script en 0x40710, 111 ordres jusqu'à −1 en 0x40A19, lu au lancement. 'B' n → data/music<n>-<v>
  (0x13A60), 'E' n → data/snds<n>-<qualité> (0x13B80) : l'intro a son propre jeu MUSIC1-* / SNDS1-* (5 morceaux,
  bruitages CLOCK, KNOCK…). 'A' délai (0x40A4C, 21 au départ), 'M' morceau (0x14100), 'S' bruitage (0x14480 ; 0 : tous),
  'R' en boucle (0x142D0), 'T' arrêt d'un bruitage (0x14620), 'F' / 'L' / 'X' absents de ce script. Minuteur 120 Hz
  (0x10078 : diviseur 0x26AF) ; l'image reste délai + 1 tops (0x10C2B) ; à la dernière, 'A' 600 = 5 s. Durée ~2 min 49.
  Touche ou clic : fin. Remake : movie_start(kind 3), music_set_bank (retour à MUSIC0 / SNDS0 à la fin), F4 du menu
  Legacy, bouton « Introduction » du menu OpenThemePark si INTRO.DAT et INTRO.EXE sont là.
- Négociation, la scène (0x44EA5) : portée dans legacy_fb.inc (ng_scene / lf_negot). Legacy : écran plein cadre,
  palette MNGPAL, souris tenue à gauche / droite du bord de notre barre, pointeurs 20 / 19, textes MFONT (LANG 540…556),
  clic (ou 1 000 images immobiles) pour sortir. Thème OpenThemePark : la même scène dans la fenêtre, au-dessus des
  boutons Baisser / Monter. Tempo de la musique (620 − minuterie) / 8 + 60, remis à 100 à la sortie.
- Barre de menus d'origine (Legacy) : 0x50651 / 0x4FD85 / 0x503DA / 0x508A3 / 0x4FCC5 / 0x4FD2D. Souris en haut
  (y < 0xB9531 = 16) : bandeau bleu MREQ n° 181 en mosaïque (0x4E2DB) ; clic dans la zone 30 → barre (0xB14D2 = 0).
  Titres 0xB53B6 (PARC / OPTIONS / AFFICHAGE), menus 0xB53C6 + n × 0x354 (12 octets d'en-tête, éléments de 0x15 octets :
  sous-menu, texte du groupe LANG 2, drapeaux 1 coche / 2 trait, +5 coche, +9 condition, +0xD fonction, +0x11 paramètre,
  +0x13 Maj / Ctrl / Alt, +0x14 touche simulée, noms des touches 0xB9544). Lus dans MAIN.EXE au lancement.
  Fonctions : 0x50CCD (1 bruitages, 2 musique, 6 recommencer, 7-9 niveau 0xD66F1, 10-13 vitesse), 0x35F21 (écrans),
  0x77A55 (relevé), 0x2E035 / 0x2DF12 (charger / sauver JEU 00-09). Remake : CHARGER / SAUVER listent les 10
  emplacements du remake ; RECOMMENCER et QUITTER ouvrent le menu du remake ; JEU, ACHAT BUS AUTO, CARTE DU MONDE et
  RENDRE TOUT PETIT sont grisés (sans équivalent).
- Touche R (0x140AF, code 0x13) : bascule 0xDE5F6 entre 8 (SVGA 640 × 480, cases 0x18 × 0x10) et 1 (VGA 320 × 200,
  cases 0x30 × 0x20 dans le repère 640). Remake : la vue du parc passe de 320 × 218 × 2 à 640 × 436 points
  (Game.lg_svga, réglage « svga ») ; panneau et écrans restent ceux du remake. Cadre de la carte suivant la taille des cases.
- Fin d'année, l'écran d'origine (0x7401C / 0x76F03) : page 0 MAWAR0 (gabarits 0xBE440 : titre groupe 3, intitulés
  groupe 0, six classements « %d.%s » autour du joueur), page 0xE MAWAR1 + MCUP (classement général « %d) %s »,
  coupes 0xB79FD, diplôme / parchemin au clic) ; palette MAWPAL ; boutons du fond (0x238..0x268 : 0x148..0x166 page,
  0x168..0x186 continuer), 1 000 images immobiles = continuer. Listes : rivals_rank_lists (mêmes scores et même tri
  que 0x7401C, sans rien écrire). Legacy : plein cadre, puis petite fenêtre de vente si le parc est vendable (0x7C36D
  pas porté). Thème OpenThemePark : la scène interactive en tête de la fenêtre des récompenses.
- Enchère, l'écran d'origine (0x7B65C / 0x7B73E) : MAUCT + MAUSPR, commissaire 0xBEB86, pancartes 0xBEB26, textes
  LANG 629 / 630 / 584-586, petite police ; Legacy plein cadre (clic BUTTON6, zone d'arrêt, 186 images d'attente),
  thème OpenThemePark : la scène dans la fenêtre « Enchère ». Règlement commun : auction_finish.
- Pancarte BID (0x7B73E → 0x20F4C, sprite 1 de MAUSPR) : place = 0xBEB26 + 4 × fiche de l'enchérisseur (0xDE1D8 =
  n° de joueur 1..24, posé par 0x7C128). La table n'a que 24 places (0..23 : rangées y 218 / 224 / 232 / 248) : tout
  est décalé d'un cran, la place 0 ne sert jamais et la fiche 24 lit (2, −29 182) → pancarte invisible. Le reste
  suit l'original ; bug corrigé : la fiche 24 prend la place 0. Question « décalage des panneaux BID » close.
- Remake : avec l'outil « ? » (outil 8), le clic droit quitte l'outil au lieu de démolir (les deux thèmes).
  Legacy : dans un écran ouvert depuis le panneau (achats, banque, carte, visiteurs, listes, fiches), un clic sur une
  autre icône 4..13 du panneau passe à son écran ; l'icône de l'écran ouvert le ferme (lg_bar_switch).
- Fin d'année / enchère, retouches : 0x7401C est appelée avec 0xE (on arrive sur les récompenses, le bouton mène
  aux classements) ; 0x40D3E coupe musique et bruitages pendant ces écrans, la foule reprend ensuite si le parc est
  ouvert (Game.ye_mute) ; clics : 0x80C80(0, BUTTON3) (page, coupe) et 0x80C80(0, BUTTON6) (enchère, aussi dans la
  fenêtre du thème OpenThemePark) ; le pointeur prend la palette de l'écran plein cadre (MAWPAL, MNGPAL : Game.ptr_pal).
- Détails de fin d'année et vente (0x7C36D) : écran 0x19 + bouton OK (0x3D72B, BUTTON2), cadre 0x3E149, lignes
  0xBEC0B (titre LANG 606, en-têtes 607 / 608, libellés 609..618 ; valeurs 0x56E7E). Cette année : valeur, cours,
  solde, prêt, prêt maximum ((cours × actions + 50 000) / 50 000 + 1) × 50 000, Σ recettes / dépenses des 12 mois,
  dividendes reçus / payés (livre de comptes, catégories 21 / 22), impôts locaux (0, pas portés). L'an dernier :
  World.ye_last (sauvegarde v41), relevé à l'affichage suivant. Vente : LANG 620 + prix dans un cadre, boîte oui / non
  0x78F89 (LANG 627, 626) → enchère. Legacy : écran plein cadre après 0x7401C ; thème OpenThemePark : tableau sous la
  scène de la fenêtre des récompenses.
## Inflation et impôts locaux (0x51111, fin d'année) — portés [E]
- Appelée par 0x7401C après 0x729D8 (remake : rivals_inflation, avant les récompenses). Table des pays 0xB7B38
  modifiée en cours de partie (+9 inflation, +0xB intérêt, +0xF impôt local) : copies World.c_infl / c_int / c_tax
  (sauvegarde v42), lues pour les intérêts du prêt et le cours des actions. Détail dans le commentaire de rivals.c.
- Le joueur (fiche de type 1) : prix des attractions (World.r_cost) et des boutiques (World.s_cost, nouveau) gonflés
  puis arrondis à 250 près en dessous (une boutique à 2 000 reste donc à 2 000, comme l'original) ; B+0x3E, l'argent
  des visiteurs, gonflé aussi (World.peep_base). L'intérêt du pays ne fait que monter (reste d'une division signée
  par 2d, toujours ≥ 0) : comportement d'origine gardé.
- Impôts locaux : cases dont 0xB44D9[type] ≠ 0 × impôt / 100, après les années d'exemption (+0xE), catégorie 0x19,
  B+0x68C → World.tax_paid (colonne « Impôts locaux » des détails). L'original parcourt 0x4100 octets de carte
  (65 rangées) ; le remake compte les 64 × 64 cases.
- Rachat du terrain (début de 0x7401C) : après 12 ans, si J+0x221 = 0, LANG 601 (prix = impôt × 4 096 / 50), oui →
  J+0x221 = 1, paiement 0x19, LANG 602 ; plus d'impôts ensuite. Remake : la boîte arrive juste avant le tic de fin
  d'année, simulation arrêtée (Legacy : 0x78F89 sur le parc ; thème OpenThemePark : fenêtre « Terrain »).
- Détails de fin d'année : « solde, l'an dernier » = J+0x16, le solde du mois précédent (sic) ; B+0x6B4 n'est relevé
  que sans rachat. Référence de non-régression mise à jour (le hasard tiré par 0x51111 décale la suite).
- Remake, fenêtre « Bourse » refaite d'après 0x4B56C : noms des parcs = 0x4C50B (groupe LANG 1, J+1 ; avant : nom
  du pays, faux), colonnes d'origine (rang J+0x95, solde J+10 − J+0xE, cours K+0x66 et tendance contre K+0x6A, actions
  disponibles K+0x60 / K+0x62, les vôtres, valeur globale LANG 6:71), achat / vente seulement en simulation globale avec
  les refus (LANG 6:74..76) et les sons (0x1E, 0x1A, 0x1F) d'origine ; une ligne choisie montre les actionnaires
  (LANG 6:69 / 70). rival_name (conseiller, listes) donne aussi les noms d'origine.
- Bourse 0x4B56C revue 1 pour 1 : l'écran indexe les fiches directement (K[fiche] pour le cours, les actions
  disponibles et la liste ; J0+0xA3 + 2 × fiche pour les vôtres), seule la valeur globale passe par J+2. Achat et vente
  ne s'appliquent pas tout de suite : l'écran pose l'ordre 0x2E / 0x30 (0xD441F) que l'exécuteur 0x2CCF8 envoie à
  0x4A571 / 0x4AAF1 (fiche, fiche du joueur) sans autre condition ; remake : rivals_share_cmd (avant : rivals_buy /
  rivals_sell, qui ajoutaient leurs propres conditions). Sons par 0x80FE0 (pas rejoués s'ils jouent déjà). Le choix
  0xB93B9 est gardé d'une ouverture à l'autre, Legacy et thème OpenThemePark partagent STK_sel / STK_msg. Fenêtre du
  thème OpenThemePark refaite sur cette base (ligne du joueur, actionnaires / possessions de la fiche choisie,
  liste avec les icônes 675..682 d'origine, bandeau des messages 200 images, LANG 6:58 hors simulation globale).

## Touches d'origine (0x13BF3, table 0x13CDA → 0x13CF9) — portées [E]
- Contrôles dans l'octet +0x14 (1 Maj, 2 Ctrl, 4 Alt). Flèches : vue d'une case (0xD667A / 0xD6666) ; Début /
  Page préc. / Fin / Page suiv. : idem, bornées. Remake : pas repris, on garde le défilement continu (choix du joueur). F3 / F4 : ordre 0x42, 0xD6634 ∓ 1 ; boucle 0x11CB5 :
  0xD6634 < 0 → un tic quand le compteur 0xD7766 + 0xD6634 = 0, sinon 0xD6634 + 1 tics par image ; menu VITESSE
  −2 / 0 / 1 / 20 (Lent / Normal / Rapide / Ultra), ses coches 0xD775A..D ne suivent pas F3 / F4.
- F5 / F6 / F7 : listes 0xF / 0xE / 0x10 ; « / » : conseiller 0xD778D ; M : carte du monde 0x560D2 (faite, 21/11) ;
  N : recherche ; S : bruitages et musique basculés, Maj+S entrepôt, Ctrl+S bourse, Alt+S ordre 0x26 (sauvegarde 0),
  Alt+L ordre 0x28 (chargement 0) ; [ / ] : 0xB1513 ∓ 4 → 0x800AB (CC7 de chaque voie × volume >> 7) ; Maj+B :
  0xD7763 (achat automatique du bus à chaque amélioration de la recherche, 0x54A61) ; Maj+T : « rendre tout petit »
  (0xD7762 : 0xD6640 = 3, 0xD6642 = 4, 0xD667C = 8, objets dessinés réduits) et Ctrl+T (réseau, ordre 0x36) pas
  portés ; O, P, R, F, Échap déjà là ; Alt+Échap : LANG 593 → menu principal.
- Triche 0xD6682 : 0x2EA62 compare le nom du joueur à 0xB8C58 (caractère i << i) = « HORZA ». C : ordre 0x38
  (+50 000, Maj +15 536 sur J+10, LANG 531 dans la boîte 0x56) ; Alt/Ctrl/Maj+Z : attractions / boutiques / décors
  disponibles (0xCCF95, 0xD3CC8, 0xCCAA5 = 1) ; F8 / 8 : 0x44EA5(2 / 4).
- Double-clic (0x1803C, drapeau de zone 0x20) : prend l'outil de ce qui est sur la case (haie, lac, allée, sens
  unique, arbre…) ; sur l'arrêt de bus (case 0x88) écran 0x54 → 0x78CEF (amélioration du bus, LANG 0:301). Pas porté.

## Double-clic sur la vue et bus amélioré (0x1803C, 0x78CEF) — 21 novembre 2026
- Double-clic (0xDE5A0) sur une case : prend l'outil de ce qui y est (haie de même base, lac, allée, file, petit
  décor posé, sens unique). L'arrêt de bus (type 0x88) ouvre l'écran 0x54 : « UN NOUVEAU BUS PEUT … » (LANG 301,
  places 0xB78CC / prix 0xB787C du niveau K+0x49 + 1, si < K+0x4A) ; oui → K+0x48/0x49, catégorie 0x14.
  Utile depuis que Maj+B coupe l'achat automatique.
- Boîte 0x78F89 : texte en t0 + 0x20 (et non + 0x40 : la 3e ligne était coupée), titre éventuel en t0 + 0x10.
- Triche C : le bonus 15 536 est sur Maj (bit 1 du modificateur), pas Ctrl.
- Le bus s'agrandit tout seul dans l'original (0x54A61, 0xD7763 = 1 au lancement) : la boîte 0x78CEF ne sert qu'après
  Maj+B. OTP : Recherche → « Améliorations » (places du bus, Automatique / Manuel, bouton Améliorer → même boîte) ;
  le réglage est gardé dans reglages.cfg (bus_manuel), Maj+B le bascule aussi.
- 0x10D42(1) : 0xDE5F6 = 1 (VGA), 0xD778A = 2, tables × 2 ; (8) : SVGA, 0xD778A = 1. Il n'y a pas de SVGA « agrandi » :
  avec les mesures VGA, les routines VGA divisent les coordonnées par 2 (0x7F5BC remplissage, 0x81374 traits). Le
  Legacy dessinait des traits de 1 point avec des décalages de 2 → des jours entre cadre et fond (on voyait le parc à
  travers les boîtes). lf_fill / lf_hv écrivent maintenant par blocs 2 × 2 comme en VGA.

## Carte du monde en cours de partie (M → 0x560D2, 0x56532, 0x57193) — 21 novembre 2026
- Fond MGLOBE-0 + palette MGLPAL (0x5606C). Titre « %s %s: %d » : nom 0x4C50B, groupe 6 n° 40 « SOLDE », 0xD6718
  (argent de départ moins le terrain ; le remake le recalcule), centré 0x12..0x23C, y 0x17E.
- Drapeaux 0x575A7 (MSTA au centre de +0x14/+0x16, zone +0x18 × +0x19) : libre 0x2B4 (déjà eu) / 0x2B3 (trop cher)
  / 0x29E ; occupé (0xB7B52) 0x2A9 joueur / 0x29D / 0x2B5 (déjà eu).
- Clic : fiche 0x56532 (écran 0x16 sur le globe, 16 lignes 0xB9EE0 de 7 octets : libellé groupe 21, x, rang, x2 ;
  y = rang × (h + 6) + 0x40 ; cas 14 ACHETER seulement avant la partie (J+5 = −1), 15 = OK (544, 300, 0x30 × 0x1E)).
  Pays occupé : puis 0x57193 (0xB9F57, rang × (h + 4)), fermée au clic. Bouton du fond (0x237..0x272, 0x16D..0x182).
- Valeurs : inflation / intérêt / impôt = valeurs courantes (0x51111). Joueur humain : argent du parc, attractions /
  boutiques / employés comptés sur les objets, visiteurs présents (ses fiches K ne sont pas tenues).
- Bugs d'origine corrigés : pays gratuit affiché « 0 » (GRATUIT écrasé par 0x56E7E) ; PROPRIETAIRE « VIDE » quand le
  solde est sous le prix ; RÉPUTATION (cas 5) répétait la ligne VENDETTA : vide.
- OTP : la même scène dans une fenêtre « Carte du monde » (fermeture par le bouton ou la case).

## « Rendre tout petit » (Maj + T, 0x13F56) — 21 novembre 2026
- Bascule 0xD7762 ; actif : 0xD6640 = 3, 0xD6642 = 4, 0xD667C = 8 (sinon 0). Avec 0xD667C & 8, 0x209B5 passe par
  0x67182(image, x, y, largeur / 3, hauteur / 4) : chaque objet est réduit vers son origine, le sol ne change pas.
  0x69840 (attraction avec passagers) et les voitures : l'image seule réduite, sans passagers. Même mécanique que
  la carte du parc (0x3F975 : 6 × 8). Remake : anim_tiny_dx / dy (assets.c) pendant la passe des objets.

## Audit de l'exécuteur 0x2CCF8 et des écrans 0xD6652 — 21 novembre 2026
- 36 ordres (liste 0x2CD30, sauts 0x2CD53 + 0x10000) : 0x02..0x08 haies / allées / files / sol (0x287D8, 0x28943,
  0x28E5A, 0x29340), 0x0A attraction 0x2EBB7, 0x0C boutique 0x3568E (outil 6), 0x0E décor 0x40DA6, 0x10 personnel
  0x32232, 0x12 / 0x14 voie (0x4395B annule l'aperçu de hauteur, puis 0x29835), 0x16 lac 0x412E0, 0x18 / 0x1A sens
  unique / panneau, 0x1C 0x40E92, 0x1E karts 0x29686, 0x20 looping 0x29E03, 0x22 0x348ED, 0x24 outil 0x11, 0x26 / 0x28
  sauver / charger 0, 0x2A quitter (0xD6688 = 1, fin de la boucle 0x11C45), 0x2C tournée 0x64CF5, 0x2E / 0x30
  actions, 0x32 / 0x34 / 0x36 / 0x40 réseau (0xD7792 > 1), 0x38 triche argent, 0x3A recommencer (0x19EEE, même
  graine, le pays reste au joueur), 0x3C / 0x3E enchère 0x7B65C / offre 0x7C128, 0x42 vitesse, 0x5A 0xD6688 = 0.
  Tous repris sauf le réseau ; RECOMMENCER (menu 0x50CCD cas 6 : 0x78E36(LANG 631), oui → 0x3A) ajouté :
  nouvelle partie aux réglages du parc en cours (pays, niveau, mode, visiteurs, concurrents, noms).
- Écrans (clés 0x11D7F, sauts 0x11D9F + 0x10000) : 0 / 0x4A / 0x54 / 0x56 / 0x64 jeu ; 8 0x398DF ; 0x0A rien ; 0x12
  0x3F975 ; 0x14 / 0x16 / 0x1C / 0x23 / 0x42 / 0x60 0x3854C ; 0x1E / 0x20 / 0x22 0x37E6D ; 0x32 / 0x4C 0x44EA5 ; 0x36..
  0x3E 0x370EC ; 0x38 0x3A569 ; 0x40 0x77B08 ; 0x44 0x4B56C ; 0x48 0x3A8EF ; 0x4E 0x51780 ; 0x50 0x1A836 + 0x49704 +
  0x51011 (menu « nouvelle partie / charger », SAVE\*.GY) ; 0x52 0x79A04 ; 0x62 0x7B73E ; 0x66 0x1B6A8 (menu MMENU).
  (Portés depuis en Legacy, legacy_fb.inc : MMENU-0 / MMENU-1, 0x1A836, le formulaire 0x576FE et la carte 0x560D2.) Ancien texte : 0x66 (menu titre MMENU-0/1), 0x50 (0x1A836), et en amont le formulaire 0x576FE et la carte
  0x560D2 avant la partie : le remake garde ses propres écrans de démarrage.

## Écrans de démarrage d'origine en Legacy (0x1B6A8, 0x1A836, 0x1AF83, 0x1B513, 0x576FE, 0x560D2) — 21 novembre 2026
- 0x1B6A8 (écran 0x66) : MMENU-0, palette MPALETTE, jusqu'à un clic ou une touche. Puis, sans surnom (0xD66B0),
  0x793B1(groupe 6 n° 99) : 8 caractères gardés sans espace (l'original le redemande à chaque lancement, le remake
  aussi : le surnom ne sert pas de dossier de sauvegarde ici).
- 0x1A836 (écran 0x50) : MMENU-1, groupe 16 n° 1..6 en (0xB4, 0xAA + k (h + 6)), couleurs 0xE6 / 0xF2 (survol) / 0xDC
  (CONTINUER sans sauvegarde) ; F1..F6 ou clic. F2 → 0x1AF83(0) (groupe 2 n° 68, dix lignes groupe 2 n° 4..13 « JEU 00 ».. « JEU 09 », 0xDE /
  0xE6 / 0xF2 ; remake : 10 emplacements, JEU 00 = partie.sav = sauvegarde rapide Alt + S → 0x2DF12(0)). F3 : la sauvegarde rapide du remake. F4 (INTRO.EXE) : rien. F5 →
  0x1B513(groupe 16 + 7) : pages jusqu'à « + », fin « * », 300 images ou clic droit, blanc 0xD777E. F6 : quitter.
  Remake : Échap ouvre ses options (langue, thème).
- 0x576FE : MMENU-1 + écran 0x16 + cadre, 13 lignes 0xB9FA4 (voir legacy_fb.inc) ; sprites MPLAY (tables × 2) ;
  libellés 0xB14DA[5], noir pour la ligne active ; fin dans (0x220..0x250, 300..0x14A). Champs : NOM, SURNOM (8
  lettres / chiffres), ÂGE (chiffres, 1..127 : 0 donne 1 comme l'original), SEXE, NOM DU PARC ; choix : simulation,
  visiteurs, niveau, concurrents (0xB7F88 : 0 / 4 / 10 / 25), force, déjà joué. Argent : 0xB7F7C[niveau].
- 0x560D2 avant la partie (J+5 = −1) : au survol « %s %s%s » (pays, groupe 0 n° 17 « PRIX », 0x56E7E mode 2) en rouge
  y 0x16A, sinon groupe 6 n° 59 ; fiche 0x56532 cas 14 ACHETER (groupe 6 n° 93, cadre 0xD7781 / 0xD7770) si prix ≤
  0xD6718 → J+5, puis 0x57193 ; le bouton du fond rend J+5 : pays acheté → partie (game_new), sinon retour au menu.
  Sert aussi au choix du pays suivant après une vente.
- (Remake) Les écrans d'origine de 400 lignes (rien sous la ligne 400, pas de vue du parc : démarrage, carte du monde,
  récompenses, enchère, détails…) sont centrés verticalement dans l'image 640 × 480 (40 lignes noires en haut et en
  bas) ; la souris est décalée d'autant (lf_begin, d'après l'image précédente).

## Conseiller, règle 12 : aide de la souris (0x149A4 → 0xD661E → 0x5CBDB cas 0xC) — 21 novembre 2026
- 0x149A4 (zones 0xB93C3, 12 octets : x0, y0, x1, y1, …, drapeaux ; appel si drapeau & 1 et pas de menu ouvert
  0xB14C6) : icônes du panneau (zones 4..13) → 7..16 ; vue (zone 0x1D) selon l'outil : allée 1 / 2 (0x28943), file
  3 / 4 (0x28E5A), haie 5 / 6 (0x287D8), rivière 0x20 / 0x21, voie 0x1C / 0x1D ; petites icônes de la fiche
  (zones 16..21) → 0x11..0x1B. La règle 12 montre le texte LANG groupe 4 n° 0xD661E (16 : « %d » = argent) puis
  remet 0xD661E à 0.
- Remake (Legacy) : complet. 0x14685 parcourt toutes les zones, la dernière touchée gagne (zone 14 / 15, drapeau 0,
  recouvre 16..21 sans appel). Zones 16..21 (petites icônes à droite du panneau, x 482..638) → 0x13, 0x12, 0x11,
  0x17, 0x19, 0x1B. Vue : essai de pose réel (lg_try : pose sur le monde puis restauration, ≈ 0,5 Mo × 2 par image)
  pour haie 1 (5 / 6, si pas déjà propriété 1), allée 2 (1 / 2, &2), file 3 (3 / 4, &8), rivière 4 (0x20 / 0x21,
  &0x40) ; voie 9 : 0x439DC (pièce classe 0x12 sur la case) → 0x1D (élever / abaisser), sinon 0x1C (placez les rails),
  l'essai 0x29835 ne sert qu'à l'aperçu. Textes groupe 4 : 3 / 4 « barrière » = file, 5 / 6 « mur » = haie.
- 0x5CBDB cas 0xC selon l'objet de la fiche 0xD6678 (Sim.adv_sel) : 0x11 / 0x12 / 0x1B seulement pour une attraction ;
  0x13 → visiteur 0x14 (nom groupe 0 n° 0x5A + type), attraction 0x13, employé 0x16, boutique 0x15 (« %s ») ;
  0x17 → attraction 0x17, mécanicien (0xD35EC = +0x2C init = 8) 0x18, sinon rien ; 0x19 → attraction 0x19, employé
  0x1A (« ce %s »), sinon rien ; 0x10 : « %d » = J+10.
- Règles 2 (actions achetées par un rival) et 12 désormais branchées ; 33 n'existe pas dans le jeu.

## Attractions détruites : avions et château mou (0x6662D, 0x66AFD, 0x66976, 0x1D87A) — 21 novembre 2026
- 0x6662D lit l'octet +0xC4 du modèle (0xCCF94, = n° du modèle) : 3 (AVIONS) la première fois → état 0x26 sans
  éjecter ; 0x66AFD : +0xB1 de 2 à 200, image suivante toutes les 2 × +0x13 tops, puis +0xB1 = 0 → 0x6662D de
  nouveau : éjection, débris, démolition. 0xE (CHÂTEAU MOU) : passagers éjectés, état 0x24, +0x0E/+0x10 = position,
  +0x65 = 10..19, +0x34 = −1, +0x13 = 0x14 ; 0x66976 : +0xB1 + 1, position + (+0x13 + 0x14, +0x13 + 5), +0x65 +=
  +0x34, hauteur +0x5F += +0x65 ; bord (case x 1 / 62, y 1 / 55) → +0x13 = 0 ; hauteur > 65 000 → retour à la
  position, démolition 0x31748, cases brûlées (0x28 + interdit). K+0x9F + 1 à chaque appel (avions comptés 2 fois).
- Dessin 0x1D87A état 0x24 : seulement le 1er élément de l'image (0x66DFA), agrandi de (taille + 10 × +0xB1) /
  taille (repère VGA : 5 × +0xB1 ici), y − hauteur / 2 (VGA, / 4 ici). Le saut dure ~25 tops.
- Ces deux états étaient « restent absents » plus haut : faits.
- Avions testés en jeu (headless, partie.sav, objet 224) : état 0x26 avec les passagers à bord, ~200 tops de rotation
  (images 1448..1451), puis 0x6662D de nouveau : éjection, débris, démolition, P+0x9F + 2. Conforme.
- Cases brûlées (fin de 0x6662D) : toujours 22 tirages RND & 3 sur les décalages bruts du modèle (+0x34, inutilisés
  compris = case d'ancrage), index = B8(+9) × 0x40 + B8(+7) − (+0x2A) + décalage. Le remake ne tirait que ntiles fois :
  hasard décalé après chaque explosion. Corrigé ; référence de non-régression refaite (explosion du modèle 19 à
  l'horloge 12 648 dans le parc de démonstration).
- 0x6662D n'affiche aucun message : « Une attraction a explosé… » est un ajout du remake (message()).

## Tri des fonctions non citées (≥ 120 octets) — 21 novembre 2026
- Bibliothèque C, DOS4GW, son HMI, VESA, fichiers : 0x7C000 et au-delà, 0x10xxx–0x11xxx (souris, minuterie, écran),
  0x54D38–0x55FCF (copies d'écran), 0x5F550–0x604D9 (chargement des sons, DRUM.DIG), 0x60FB9 (FLC) : sans objet.
- Réseau (0x48xxx–0x499F2, 0x47DBA) : non repris.
- Équivalents dans le remake sous d'autres noms : chaînes d'objets par case 0x1864A / 0x1883E / 0x18918 / 0x18ADF
  (obj_place), 0x281D5 / 0x282E7 / 0x28671 (formes, sens, images d'état), 0x31D32 (outil entrée après la pose),
  0x30E22 / 0x416EA (aperçus de pose), 0x44BB8 / 0x44C91 (voitures du monorail), 0x4121E (retrait d'un décor),
  0x2C4E5 / 0x2CBC0 (fond mémorisé), 0x3B011 / 0x3B3B8 / 0x3D8B8 (écrans), 0x64D9A (tournée), 0x6A73D (dessin
  sans passagers), 0x7B3F6 (jauges de l'entrepôt), 0x2E9E8 / 0x51094 (profil, menus).
- Manquants repérés et faits : états 0x24 / 0x26 (ci-dessus) ; défilement au bord de l'écran (0x149A4 zones 0..3 →
  0x47598 : 15 tops d'horloge puis 0x183EC ; remake : Legacy, 24 images puis en continu comme les flèches, pas quand
  la souris a quitté la fenêtre) ; démo automatique (0x110D0 / 0x5B55A / 0x5B5D0 / 0x5B82A : au menu, 3 000 tours
  sans entrée et SAVE/DEMO.GY présent → le parc de démonstration, vue posée tous les 500 (11 cases, table dans
  legacy_fb.inc), arrêt à 6 000 ou à la moindre entrée → retour au menu). Le tri est terminé.

## RECOMMENCER (ordre 0x3A, 0x2DD42) et solde 0xD6718 — 21 novembre 2026
- Menu 0x50CCD cas 6 : oui à 0x78E36(LANG 631) → ordre 0x3A avec la graine du moment (0xD3AF4 → 0xD4420 / 0xD4422).
  Exécuteur 0x2DD42 : 0xD3AF4 = cette valeur, pays = J+5, 0x19EEE, 0xB7B52[pays] = joueur, B+0x3E = 0x468 + (2 −
  0xB7B45[pays]) × 500 (l'achat 0x56CB6 donne (2 − éco) × 1000 + 500 : formules différentes, gardées).
- 0x19EEE ne touche pas 0xD3AF4 ; 0x1A2CA : J+10 = J+0x16 = 0xD6718, prêt J+0x12 = moitié arrondie à 50 000 si
  0xD66F1 = 2 et 0xD671C = 0. 0xD6718 = solde au départ du parc (terrain retiré en 0x56C9B ; la vente, 0x2xxxx :
  0xDE1C4 − prêt + argent) : il ne bouge pas en cours de partie.
- 0x19EEE remet aussi 0xD66F5 = 1 (Moyen), 0xD66F0 = 0xB7F8B (25 concurrents), 0xD66F1 = 2 (Globale) : après
  RECOMMENCER l'original repart donc en Globale avec 25 concurrents. Bug corrigé dans le remake (réglages du parc gardés).
- Remake : World.start_bal (v43) = 0xD6718, posé par game_new, lu par RECOMMENCER et par la carte du monde en
  partie (wm_money) ; recalculé au chargement d'une sauvegarde v42 ou plus ancienne. L'ordre s'exécute aussitôt :
  le hasard reprend donc la valeur du moment, comme l'original. Points « RECOMMENCER » et « solde 0xD6718 » réglés.
- (Remake) Vente du parc : le parc suivant prenait les réglages du formulaire de Game (new_* / np_*), vides après un
  chargement → « Mon parc » et 0 concurrent. keep_settings() les reprend du parc vendu (comme 0x1A2CA avec 0xD6690 /
  0xD66D0). Comme l'original (0x19EEE), les concurrents repartent de zéro et reviennent en fin d'année (4 au plus par
  an, 0x7401C) ; 0x19EEE remet aussi 0xD66F0 = 25 : réglage du joueur gardé, comme pour RECOMMENCER.
- (Remake) Bulle jaune (toast) retirée en partie : les messages de la simulation (message()) et les retours d'action
  (toast()) passent par le conseiller, dans les deux thèmes ; un même texte répété est redit. La bulle reste hors de
  la partie (menu, carte du monde, écrans de démarrage), où il n'y a pas de conseiller.

## Nettoyeur libre : marche 0x62FEA et recherche d'allée 0x62CBB — 21 novembre 2026
- Le remake refusait les cases « interdites » (+3 & 8) : l'entrée sous l'arche (31 / 33, lignes 54..59) et
  l'arrêt de bus n'étaient jamais balayés par un nettoyeur sans tournée. L'original ne regarde que les propriétés
  & 0x1A (allée 2, file 8, entrée 0x10) et les sorties de la forme de la case.
- 0x62FEA (case atteinte, état 24) : pas = 0x100 / vitesse ; désigné (+5 & 2) → 0x645AD ; tournée → 48 ; toilettes
  sales voisines (propriété 0x8000, classe 0x18, état 2, +0x3C > qmax / 2) → 38 ; sinon sorties :
  allée 0xB4990[forme] | voisines 0x10 (0x62F72) ; entrée 0xB49D3[forme] | voisines d'allée ; file 0xB49D3[forme]
  sans le retour, et le retour seul si la case visée a un guichet (classe 6) ou n'a pas 0x18 ; aucune → état 26.
  Sans le retour : aucune → demi-tour ; une → 0xB4970[masque] ; plusieurs → la plus sale (cases sales d'affilée,
  ≤ 5, arrêt sur une case sans 0x1A ; strictement plus grand, ordre N E S O), sinon r = RND % masque, masque &= r
  si non nul, 0xB4970[masque]. Animation de marche remise au début ; puis 0x6386F : case sale → état 28 (le pas
  est déjà choisi).
- 0x62CBB (état 26) : losange à partir de la case + 0xB4920[(sens − 1) & 3], pas en diagonale (paires 0x62CB3 :
  1+0, 1+2, 3+2, 3+0), deux côtés par tour, 40 tours, index 0x42..0xE7F (lignes 1 à 57), propriétés & 0x1A →
  état 34 vers la case (reprise 24) ; rien → (32, 56), reprise 26.
- Porté tel quel (cleaner_dir, S_CLN_OFF). Référence de non-régression refaite.

## Pose d'une attraction : case d'ancrage et empreinte (ordre 0x0A, 0x2EBB7) — 21 novembre 2026
- Souris → case (0x149A4, zone 0x1D) : colonne = (x − 0xD6624 − y / 2) / 0xD663A, ligne = y / 0xD6654 (projection
  oblique) ; même calcul que screen_to_tile du remake.
- Outil 0x1A (attraction) : l'ordre 0x0A porte 0xD6676, la case sous la souris, telle quelle. 0x2EBB7 en fait la case
  d'ancrage : cases = ancrage + décalages +0x34 (de −3 à 0 en x et y, −4 pour les spectacles) → l'empreinte s'étend
  vers le haut et la gauche du curseur, qui désigne la case de devant. Le remake centrait l'empreinte (ancrage =
  case + (−min / 2)) : une case plus bas et plus à droite que l'original. Corrigé (ride_anchor = case sous la souris),
  dans les deux thèmes.
- 0x2EBB7 parcourt les 22 emplacements dont le type +0x60 n'est pas nul (propriétés 0 et pas « interdit » exigés) ;
  le simulateur de vol (modèle 0, 3 × 3) a des emplacements vides (3 et 7) : le remake s'arrêtait au premier et ne
  posait que 3 cases sur 9. Corrigé dans rules.c (les emplacements vides sont sautés). Le parc de démonstration a
  un simulateur de vol en (20, 52) : référence de non-régression refaite.
- Labyrinthe (nom LANG 100) : en plus, les cases ancrage + 62 et + 63 (x − 2 et x − 1, ligne y + 1 : entrée et
  sortie) ne doivent pas être « interdites ». Ajouté à ride_fits.
- Le remake refuse aussi une case portant un objet (bld), l'arrêt de bus ou la sortie du parc : sans effet (ces
  cases ont des propriétés non nulles ou sont interdites).

## Audit des récompenses de fin d'année (0x7401C → 0x76FA3) — 26 novembre 2026
- Ordre : 0x729D8, (B+0x636 = 2 : faillite, fin), 0x51111, notes 0xB79FE.. remises à 0, 0x76FA3, prime en catégorie 15.
  Le remake suit cet ordre (le test de faillite est fait avant 0x729D8 : sans effet, la partie s'arrête).
- Conformes : parc le mieux coté (25 fiches, actives ou non, Business seulement), variété (+1 pour les 2 premiers
  exemplaires d'un modèle, −1 au-delà ; seuils 2a + 6 ou 20 / 3a/2 + 5 / a + 4 / a/2 + 3), records de montagnes russes
  (fiches humaines sinon tables 0xBDDA0 / 0xBDD96 / 0xBDD92), technologie (P+0x12C / (a + 1) : 200 / 150 / 100 / 50),
  sécurité ((P+0xCC − P+0x82 / 4) × 16 + P+0x93 − 3 × P+0x97 − P+0xA1 / (a + 1) − 128 × P+0x9F / (a + 1) : 30 / 15 / 0 / −30),
  popularité (P+0x33 × 100 / (P+0x51 × 12) : 90 / 75 / 55 / 35), ambiance (P+0xAE contre P+0 et P+2, −100 et −200).
- P+0x93 (fiabilité moyenne = Σ +0xA8 du modèle / P+0x82), P+0x97 (usure moyenne), P+0xAE (bonheur moyen des
  visiteurs dont +0x4F ≠ −1, / P+0x1F) sont posés par 0x68E34 : une fois par mois du joueur (0x6EE22, compteur J+0x33
  jusqu'à J+0x2E = 1 000) et à chaque pose / démolition d'attraction. Le mois du joueur tombe sur le même top que la fin
  d'année : le remake les calcule au moment des récompenses, même résultat.
- Écart corrigé : longueurs de la rivière et du circuit auto. L'original les compte en suivant la boucle à la pose de
  la station (0x2EBB7, local_1c / local_24, jamais remis à zéro entre deux voisines essayées : les essais ratés
  comptent) et garde le maximum dans B+0x648 / B+0x64A, même après démolition. Le remake comptait en fin d'année les
  cases reliées à la station (embranchements et rallonges compris). Porté dans track_station_ok / place_ride.
- Popularité : P+0x33 est un mot (reboucle à 65 536 entrées : un parc très fréquenté retomberait à « lamentable ») ;
  bug d'origine corrigé, bloqué à 65 535 (comme dans rivals_sync_in). P+0x51 nul ferait planter l'original (division
  par zéro) : pas de note dans ce cas.
- Libellé LANG 696 « mise en place autour des attractions » : en anglais « YOUR RIDE COMPLEMENT IS » = la variété.

## Gardes (0x34149 état 52, 0x3455A état 54, 0x3436C, 0x34728 état 56) — 26 novembre 2026
- Embauche (0x32232) : +0x14 = +0x20 = 400 (période), sens 0, état 0x34.
- 52 posté : image tous les 6 tops (0xD3AF8 % 6) ; +0x14 − 1 ; à 0 : regard droit devant, case suivante puis
  RND % 5 + 1 cases tant qu'elles ne sont pas bloquantes (propriétés & 0x39C5 = 0) ; un intrus (classe 0x1A) sur
  l'une → cible, état 54, reprise 52 ; sinon +0x14 = +0x20. Quand +0x14 % (+0x20 / 4) = 0 : quart de tour (RND & 1 :
  à droite, sinon à gauche), animation de repos (+0x28) + sens. Puis 0x3436C, à chaque top.
- 0x3436C : sa case et les 4 voisines (0xB4928) ; intrus d'état ≠ 1, 7, 8 avec +5 & 2 (mauvais coup) → il le suit
  (état 8, +0x61 = garde, liste +0x1E) ; cible B+0x2CA = la case de l'ARRÊT DE BUS (x, 60) ; état 54, reprise 56 ;
  case de retour +0x4D = case du garde si elle est vide. Un seul par appel.
- 54 marche : image tous les 4 tops ; à chaque case, 0x3436C d'abord (il en arrête d'autres en emmenant), puis
  0x349EB (portée 0x32, masque 0x39C5) ; arrivé ou impossible → état repris, repos, +0x20 = +0x14 = 400.
- 56 : chaque intrus emmené → état 7, posé au centre de la première voisine bloquante (& 0x39C5 : la route, (x, 61)),
  animation 0xB537C (la moto) ; le garde repart vers +0x4D (état 54, reprise 52), liste et +0x4D vidées. Ensuite
  0x4DA0C (état 7) puis état 1 : il s'en va vers l'ouest par la route.
- Bug d'origine corrigé : 0x34728 lit l'animation de moto avec le n° du GARDE (+0x59 du garde) au lieu de celui de
  l'intrus ; on prend celle de l'intrus.
- Le remake emmenait les intrus devant le portail, n'arrêtait plus en chemin, scrutait 1 à 5 cases sans s'arrêter aux
  obstacles toutes les 200 images et ramenait le garde à son poste d'embauche : remplacé. Le parc de démonstration a
  un garde : référence de non-régression refaite.
- Vérifié en partie (26/11, partie.sav + 3 gardes, 4 intrus) : apparition en (63, 61) (types 0..3 : animations 499 moto,
  500 scooter, 498 chopper, 499), route vers l'ouest avec le son 0x2D (THUGBKE) à chaque case, escalade de l'arrêt,
  vol / bagarre, arrestation, expulsion sur la route, départ à moto : les 4 sont repartis. Sans garde (partie.sav
  seule), un intrus par an au plus (une tentative tous les 12 000 tops, R / 512 avec R ≥ 32) et il ne repart jamais.
  En Legacy la route (ligne 61) est tout en bas de la vue, contre le panneau : il faut défiler jusqu'en bas pour les voir.

## Son : équilibre bruitages / musique — 26 novembre 2026
- Bruitages : SNDS0-1 (8 bits non signés, 22 050 Hz ; SNDS0-0 = 11 kHz, SNDS0-2 = 16 bits 44 kHz), joués par 0x80C80
  (toujours) / 0x80FE0 (pas si le même son tourne déjà), volume 0x7FFF, hauteur 0x100, sur la sortie numérique de la
  carte ; la musique sur la puce FM. Les sons « du dessin » (caisse 0x1CE56, marteau 0x1E9A7, humeurs 0x1CE75) ne partent
  que pour un objet dessiné ; THUGBKE (0x4C696) part de la simulation, à l'écran ou non. Feux d'artifice (P+0x77) :
  aucun arrêt automatique dans l'original (seulement la touche F ou 0x19EEE).
- Remake : chaque bruitage était divisé par 2 dans le mélangeur → environ trois fois sous la musique FM (moto à peine
  audible). Plein niveau désormais, somme sur 32 bits et limiteur doux (au-delà de 24 000) sur le mélange final.
  Réglage « Volume des bruitages » (Options > Son, 50..150 %, reglages.cfg « vol_bruitages », 100 % par défaut).

## Explosion d'une station à circuit (0x6662D, début) et démolition 0x31748 — 26 novembre 2026
- 0x6662D : station d'état +0x0C = 6 (mode 6) ayant une pièce de voie (classe 0x12) sur une case voisine : monorail
  (nom 0xDB) → 0x44BB8 (chaîne des stations +0xC0 / +0xC2 refaite sans elle : la ligne continue) ; 0x41EB4 (son
  train +0x45 / +0x61 retiré) ; 0x2C6B8 sur ses 5 pièces (0xB7A47 / 0xB7A49, orientation 0xB48EC[+0x12]).
- 0x31748 ensuite : monorail → de nouveau 0x44BB8 et les 5 pièces ; autres → 0x41EB4 puis 0x44C91, qui suit la boucle
  depuis la case devant la station (0xB4920[+0x12]) : cette pièce vient d'être retirée, la boucle n'est plus trouvée.
  Une montagne russe qui explose laisse donc sa voie sur la carte, sans station (à retirer au bulldozer).
- Remake : la démolition retirait toutes les pièces et voitures de l'attraction (comme une démolition normale).
  Porté (ride_destroy_track) : pièces restantes détachées (link = 0). Testé sur le parc de démonstration : montagnes
  russes 129 → 124 pièces dont 55 sans station, voitures retirées ; une pièce orpheline part au bulldozer.
- Porté (26 novembre 2026, ride_destroy_track) : 0x41EB4 remet à 0 le +0x7A de la pièce liée (+0x7E) d'une voiture d'état 12 (looping).
- Démolition normale d'une station de monorail (0x31748, nom 0xDB) : 0x44BB8 + ses 5 pièces, rien d'autre : la ligne
  continue. Porté (mono_demolish ; le remake fermait toute la ligne). Écarts voulus : ses voitures sont retirées et
  leurs passagers rendus (l'original les laisse pointer vers une station effacée) ; 0x44BB8 ne remet pas à 0 le +0xC2
  de la dernière station restante (corrigé) ; les pièces liées à la station démolie passent à la nouvelle tête de
  ligne. Test (OTP_MONODEM=1 / 2, ligne à 2 stations) : l'autre station reste ouverte avec ses 2 voitures, 3 000 tops
  plus tard aussi.

## Nettoyeur aux toilettes, visiteur au comptoir, qui n'est pas dessiné — 26 novembre 2026
- Nettoyeur, états 0x26 / 0x28 (0x6369E, 0x63803). 0x62FEA (ou 0x63A85 en tournée) : toilettes voisines (état 2)
  utilisées plus de +0x32/2 fois → case et sens gardés (+0x56/+0x57, +0x58), état d'avant en +0x0D, sens vers elles,
  état 0x26. 0x26 : un pas de 256 / vitesse jusqu'à la case des toilettes (image suivante tous les 4 tops) ; au bout :
  état 0x28, centre de la case (0x80, 0x80), attente = utilisations × 8 + +0x31 du modèle × 2, K+0x84 −= utilisations
  et compteur à 0 TOUT DE SUITE. 0x28 : attente ; au bout, sens +0x58 et état 0x22 vers la case gardée.
- Dessin des employés (0x1E9A7, table 0x1E9B3 de 0x1D états, défaut = rien) : 0x20, 0x28 et 0x2A n'y sont pas → pas
  dessinés. Le nettoyeur disparaît donc dans les toilettes (le remake le laissait debout dessus). Porté.
- Dessin des visiteurs (0x1C9EE, 0x22 états, défaut = rien) : absents 0x0E (attraction), 0x16 (il joue au stand),
  0x1C (bus), 0x24, 0x26, 0x30. Le joueur d'un stand n'est plus dessiné (porté) ; attraction et bus l'étaient déjà
  (objet retiré de la carte).
- Visiteur qui entre dans une boutique (0x22E22 → état 0x14, 0x25E1B) : 0x80 / vitesse + 1 pas depuis le centre de sa
  case : il passe juste le bord de la case de la boutique. Au bout du compte : 256 / vitesse et sens vers la case de
  l'objet principal (+0x49), un axe à la fois ; arrivé → état 0x38, SANS recentrage : il reste au bord, devant le
  comptoir. Le remake le remettait au centre de la case (dans la baraque des glaces, des frites…) : corrigé. Le retour
  (0x2641F, (0x180 − sous-y) / vitesse) est fait pour cette position. Vérifié (0x3568E, pose d'une boutique) : le jeu
  ne crée qu'UN objet classe 10, sur la case d'emprise qui porte l'image (la 1re, décalage (0, 0) = l'ancrage) ; les
  autres cases ne reçoivent que le type 0x9E. On n'entre donc que par la case d'ancrage, comme dans le remake ; le
  renvoi +0x49 de 0x22E22 ne sert pas aux boutiques posées par le joueur.
- Vu en passant (déjà là avant, à reprendre) : des partants (état 0x40) se coincent sur l'herbe ou sur une file avec une
  sous-position décalée d'un ou deux pas (0x88 / 0x90 en y) et tournent en rond 0x40 → 0x20 → 6 → 0x40, ce qui tire le
  bonheur moyen vers le seuil « mécontent » sur les longues parties du parc de démonstration.

## Visiteurs qui tournent en rond (26 novembre 2026)
- Relu 0x349EB (chemin) contre world.c : conforme (ligne droite, prolongement ≤ 0x96, deux palpeurs, contournement,
  diagonale, sortie +0x71). Seul ajout du remake : le garde-fou contournement ↔ ligne droite (16 tours).
- 0x22BA6 (partants), 0x2276C (coincé), 0x2293A (égaré) : conformes. Le partant prend son premier pas dans l'ancien sens
  (0x22E22 pose +0x14 = 256 / vitesse avant de passer en 0x40) : il marche ensuite décalé d'un pas, comme dans le jeu.
  Les partants coupent par l'herbe (libre pour le masque 0x29CD) et peuvent s'y enfermer : 0x40 → 0x20 → 6 → 0x40, tel quel.
- Bug d'origine corrigé (0x2293A) : « sens & sorties » au lieu de « (1 << sens) & sorties ». Le sens du chemin était
  presque toujours remplacé par la 1re sortie de la case ; sur une allée qui mène à un bout de file refusé (attraction
  déjà faite), le visiteur repartait vers la file, redevenait égaré dessus, revenait… sans fin. Sur le parc de
  démonstration (30 000 tops) : égarés depuis la marche 1 233 → 720, coincés 4 144 → moins de 50.
- Le « bonheur » moyen du relevé de non-régression est tiré par quelques partants très longs (jusqu'à −32 000, 0x672A5 à
  chaque pas) : ce n'est pas un bon indicateur de fidélité.

## Volumes par famille de sons (remake, Options > Son) — 26 novembre 2026
- Six curseurs : musique générale (0x800AB, 0..127, comme les touches [ et ]), musique des attractions (0x1B837),
  autres musiques (ouverture 0x13, négociation 0x12, films, fin d'année, intro), bruitages du parc (file de la
  simulation et sons du dessin), ambiance (boucles : foule 0x80568 / 0x805A4, boucles 'R' de l'intro), interface (clics).
  100 % = niveau d'origine ; 0..150 % (musique générale 0..100 %). reglages.cfg : vol_musique, vol_musique_attractions,
  vol_musique_evenements, vol_bruitages (déjà là), vol_ambiance, vol_interface.
- Musique : le gain de la famille s'applique au volume de voie (CC7) comme 0x800AB, renvoyé au début de chaque morceau.

## Améliorations (remake, Options > Améliorations) — 27 novembre 2026

Toutes désactivées par défaut, sans effet en Legacy (`game_enh` : `!legacy && (enh & bit)`), enregistrées dans
reglages.cfg (`ameliorations=`, `sauvegarde_auto_mois=`). La simulation n'en dépend pas (non-régression identique).
- Vitesse × 8 : 5e segment de la commande de vitesse ; + / − passent de × 4 à × 8.
- Sauvegarde automatique : emplacement JEU 09, tous les n mois de jeu (1..12, réglable).
- Menu Vues (barre du haut, touche H) : bonheur, faim, soif, affluence, saleté des allées, attente aux files, usure.
  Dessinées dans l'image du jeu (palette d'origine, trame 3 points sur 4 sur le sol), rampe rouge → vert de 5
  couleurs : aucune commande de dessin de l'interface en plus (la liste de 4 096 commandes avait débordé).
- Attente aux files : panneau au-dessus du guichet, dans l'image du jeu (cadre noir, police de la vue 0xBA2FC,
  horloge 7 × 7) ; attente = tours × (durée + 40) tops, affichée en minutes:secondes à 30 tops par seconde.
- Fiche visiteur détaillée, Historique (Finances, 3e onglet : présents, bonheur %, saleté, argent, 120 mois).
- Son positionnel : sortie stéréo ; bruitages placés (sfx_at / snd_fb) répartis gauche / droite, atténués hors de
  l'écran (48 / 256 au moins). Sans l'option, gauche = droite = mono d'avant.

## Employés rapides qui glissent (recherche « personnel ») — 27 novembre 2026

La recherche du domaine personnel (0x53F13, cas 3) ajoute 8 à la vitesse du type (0xD35F1, jusqu'à 0x80) et la recopie
dans +0x13 de tous les employés du type, sans plafond ; l'embauche (0x32232) prend la même valeur. À 0x40 / 0x80, une
case se fait en 4 / 2 tops. Or 0x62FEA (et les autres marches) remet l'image de marche à la 1re du cycle à chaque case :
les jambes ne bougent plus, l'employé glisse (vu sur une partie du joueur : nettoyeurs à 64 et 128). C'est l'original.
Thème OpenThemePark : au dessin seulement, la marche d'un employé de vitesse > 16 suit l'horloge (une image tous les
4 tops, décalée par objet). Simulation et Legacy inchangés.
Le remake plafonnait à 64 la vitesse des employés déjà là (pas celle des embauchés) : plafond retiré, comme l'original.

## Thème « Style d'origine » (OTP) calqué sur les écrans de 1994 — 27 novembre 2026

Couleurs relevées dans les fichiers du joueur : sable MREQ-0 n° 160 (FFDB86 / FFEB92 / FFCB79, la mosaïque des
écrans, gabarits 0xB67C4 type 6), biseaux orangés (EF8641 / A65D1C), boutons bleu ciel HPANEL-0 (grain : intérieur du grand panneau n° 21, 72 × 24, ×2 ; 6DC3FF, reflets
96EFFF, ombres 3C79D7 / 2859A6, contour noir), choix = sable, croix rouge B61010, texte brun-rouille 753C14.
Les plaques reçoivent la mosaïque de sable (nouvelle commande UC_TILE, ×3), lue au lancement dans MREQ-0.
Barre des menus bleue, titre ouvert en sable ; barres de titre = bandeau bleu en relief.

## Visage de la barre du bas figé sur « moyen » — 27 novembre 2026

Le visage (0xB93BC, 7 humeurs : HPANEL-0 28, 29, 30, 77..80) se choisit sur K+0xAE du joueur comparé à K+0 / K+2.
K+0xAE (bonheur moyen) est posé par 0x68E34 (Σ +0x54 des visiteurs dont +0x4F ≠ −1, / K+0x1F), une fois par mois du
joueur : le remake ne le posait jamais (0 → toujours le visage n° 30, en Legacy comme dans le thème Origine).
Calculé maintenant chaque mois dans econ_month. Non-régression identique.

## Menu d'accueil, Nouvelle partie et F9 — 27 novembre 2026

- Le menu d'accueil est toujours celui du remake, en OpenThemePark comme en Legacy. Les écrans de démarrage de 1994
  (titre 0x1B6A8, « QUEL EST VOTRE SURNOM ? » 0x1A836, menu à 6 entrées) ne s'affichent plus.
- Nouvelle partie : deux cartes, OpenThemePark (formulaire du remake) ou Legacy (formulaire lg_form et carte du monde
  de 1994). Le choix règle l'interface (reglages.cfg), modifiable à tout moment : Options > Affichage, ou F9.
- Le surnom (J+…, np_nick → Park.nick) n'est lu nulle part dans le remake : il est seulement enregistré.

## Inflation des coûts : débordement 32 bits (audit)

Chaque mois, `cost += inflation × cost / 10000` pour les attractions et les boutiques (rivals.c, branche
B_(J,0) == 1). Après une vingtaine d'années de jeu, le produit dépasse 2^31 : dans l'original (imul 32 bits)
il repart en négatif. Le remake reproduit ce débordement modulo 2^32 (macro IMUL32, sim.h) au lieu de
laisser un comportement indéfini en C : le résultat est identique à l'original, la référence de
non-régression ne change pas. Bug d'origine non corrigé (à décider : plafonner le coût changerait la partie).

## Usure : elle accélère avec l'âge de l'attraction

À chaque départ (manèges à cycles) : usure += (7 − délai) + durée / 256 + tours / 6, où « tours » est le
compteur +0x3A de l'attraction. Il n'est mis à 0 qu'à la construction (0x2EBB7) et jamais remis à zéro ensuite,
ni par les réparations : une attraction ancienne s'use donc de plus en plus vite et finit par devoir être
remplacée. L'original lit ce compteur en non signé (ushort / 6) : repris tel quel. Les attractions sans
cycle (passagers comptés un par un) s'usent à vitesse constante. +0x3A > 64 : l'attraction est signalée
comme dangereuse (0x68E34, +0xA5).

## Sauvegardes d'origine (SAVE/<nom>.G0 .. .G9, .GY, .GD) — décodage pour la comparaison DOS / remake

Écrites par 0x2DF12, relues par 0x2E035 : la suite des blocs de la table 0xB1515 (8 octets par entrée :
adresse, taille ; les trois premières adresses sont recopiées de 0xD3B00 / 0xD3B08 / 0xD3B10). 304 668 octets.
Adresses ci-dessous = adresse de la table + 0xB0000.

| fichier | taille | contenu |
|---|---|---|
| 0x00000 | 0x3552 | fiches joueurs J (25 × 0x222) ; argent du joueur humain = J+10 |
| 0x03552 | 0x4000 | carte 64 × 64 × 4 (lien i16, type, drapeaux) |
| 0x07552 | 0x3A980 | 1200 objets de 200 octets (classe +4) |
| 0x41ED2 .. 0x41EDC | 2 × 6 | 0xD667A, 0xD6666, 0xD6662, 0xD666A, 0xD6660, 0xD6668 |
| 0x41EDE | 4 | horloge 0xD3AFC |
| 0x41EE2 | 4 | graine du hasard 0xD3AF4 (sauvée : rejouer exactement est possible) |
| 0x41EE6, 0x41EE8 | 2, 2 | 0xD6672, 0xD6674 |
| 0x41EEA | 0x1E | 0xD441E |
| 0x41F08 | 0x21CA | 0xD443C : fiches B (5 × 0x6C2, B = 0xD443C + joueur × 0x6C2, 0x4615) |
| 0x440D2 .. 0x440F3 | petits | 0xD665C, 0xD6676, 0xD6670, 0xD666E, 0xD666C, 0xD6678, 0xD663C, 0xD663E, 0xD77A0 (1), 0xD6658, 0xD665A, 0xD6648, 0xD664E, 0xD664A, 0xD6646, 0xD6650, 0xD6644, 0xD779D (1) |
| 0x440F4 | 0x39D0 | fiches de parc K (25 × 0x250) ; K+0xAE bonheur moyen |
| 0x47AC4 .. 0x47AC8 | 1, 2, 1, 2 | 0xD7798, 0xD6624, 0xD778D, 0xD661C |
| 0x47ACA | 0x1900 | 0xCCED0 (modèles d'attractions, copie vivante) |
| 0x493CA | 0x786 | 0xD3C62 (boutiques) |
| 0x49B50 | 0x460 | 0xCCA70 (décor) |
| 0x49FB0 | 0x2C | 0xD37DC |
| 0x49FDC | 0xE | 0xD43E8 |
| 0x49FEA | 0x21C | 0xD35C0 (personnel) |
| 0x4A206, 0x4A26B | 0x62 × 2 | 0xD3C00 (stocks ; écrit deux fois) |
| 0x4A268, 0x4A269 | 1, 2 | 0xD7768, 0xD6634 |
| 0x4A2CD | 0x2BC | 0xB7B38 (pays) |
| 0x4A589 | 0x8D | 0xD6690 (nom du joueur, du parc…) |
| 0x4A616, 0x4A617 | 1, 1 | 0xD7763, 0xD7762 |
| 0x4A618 | 4 | compteur des mises à jour 0xD3AF8 |

Vérifié sur deux sauvegardes de test faites sous DOSBox à 1 441 tops d'écart (horloge et compteur avancent
du même nombre) : états des visiteurs (+0x0C) = ceux du remake (8 marche, 10 / 12 file, 14 attraction, 28, 34,
64…), bonheur +0x54 sur un octet. Attention aux largeurs : l'usure +0x2E est sur 16 bits (le mot suivant est
un autre champ), « transportés » n'est pas à +0x3C en 32 bits. Prochaine étape : importeur complet
(champ par champ, d'après le code), puis rejouer de la première sauvegarde à l'horloge de la seconde.

## Comparaison DOS / remake : importeur et premier relevé G0 → G1 — 29 novembre 2026

Outil : `out/otp_dos <DATA> <G0> <G1> [étape 1-4] [graines]` (src/dosimport.c, src/doscmp.c ; CMake : otp_dos).
Import par étapes cumulatives (1 globales, 2 carte, 3 bâtiments et personnel, 4 visiteurs et bus), puis contrôle
« G0 = remake juste après l'import » (identique sur tous les compteurs), puis on fait tourner jusqu'à l'horloge de G1.
`graines` > 1 rejoue avec la graine du hasard décalée : donne la dispersion du remake ; un écart dans la plage n'est
pas un défaut. Les objets gardent leur numéro d'origine (les liens +0x16, +0x1E, +0x47… restent valables).

Correspondances relevées pendant l'import (largeurs d'après le décompilé) :
- Liste d'objets d'une case : lien de la case = tête, +2 = suivant, +0 = précédent ; insertion EN TÊTE (0x185C1).
  Le remake ajoute en queue : l'import garde l'ordre d'origine.
- Visiteur : +0x4F = n° du joueur une fois le portail passé, −1 avant et après (0x22E22 n'ouvre le portail qu'à −1,
  0x28752). +0x6F argent sur 16 bits, +0x82 séjour sur 16 bits signé, +0x75 / +0x5B / +0x20 sur 32 bits, +0x18 bits
  des attractions faites (32 bits), +0x58 sens d'avant, +0xB7 bulle (n° MSTA) et +0xB9 sa durée.
- Attraction : +0x16 = n° du modèle × 200, +0x13 délai, +0x14 compte à rebours d'image (rechargé à 2 × délai,
  au départ à délai : 0x31ED3), +0x1C départ, +0x20 boucles (32 bits), +0x34 durée, +0x36 minuterie, +0x3A tours,
  +0x3C passagers (16 bits), +0x49 entrée, +0x4B ouverte (−1 réparation), +0x61 mécanicien, +0x73 n° de case de sortie.
- Boutique : +0x16 = n° × 107. Toilettes : +0x16 = n° de décor, utilisations = **+0x3C** (+0x14 vaut 150 et ne
  bouge pas : ce n'est pas un compteur).
- **+0x5F** (mécanicien : image à l'arrivée ; attraction : image de l'accident) contient une IMAGE déjà lue dans MSTA
  (0x333CB : +0x5F = MSTA[0xCD]), le remake un n° d'animation : l'import cherche l'animation qui commence par elle.
- Bus : +0x45 partants (chaînés par leur +0x45), +0x47 arrivants, +0x49 case de l'arrêt, +0x58 sens, +5 & 1 servi ;
  numéro de l'objet bus en B+0x2BE.
- Mécanicien : +0x16 = GUICHET visé (pas l'attraction) ; réservation = +0x4D du guichet.
- Non sauvés : météo 0xB14CC.. ; 0xD77A2 (parcs créés) recompté sur les fiches J actives ; 0xD668C / 0xD668E
  (conjoncture) recalculés en fin d'année.

Écarts trouvés et corrigés dans le remake (chacun change tools/regress_ref.txt, voir le commit) :
1. **K+0xAE** (bonheur moyen, visage de la barre du bas) : le remake sommait tous les visiteurs (`in_park != −1`, or
   in_park ne vaut jamais −1) puis divisait par les présents : moyenne gonflée par les visiteurs du bus. Corrigé :
   seulement ceux qui sont dans le parc (+0x4F ≠ −1).
2. **Fin d'année** (0x7401C) : B+0x6B8, B+0x6BC (partants : tours, nombre) et K+0x43 (Σ bonheur des partants) sont
   remis à 0. Le remake les gardait, ce qui faussait la pénalité du bus (0x67CD4) l'année suivante.
3. **J+0x95** : après les six classements, la page du classement général (0x7401C cas 0x0A) remplace la somme des
   rangs par la place (1 à n), que 0x73347 lit pour la réputation. Le remake gardait la somme : un joueur seul
   (somme 0) tombait dans le « premier quart » (réputation −8 → 0 dans le relevé, bus de 20 au lieu de 12).
4. **Séjour +0x82 sur 16 bits** : il déborde (+ nombre d'attractions × 1024 à chaque appel de 0x672A5 quand le
   visiteur les a toutes faites ; −22 947 dans G0). Le remake (32 bits) montait sans fin. Débordement gardé (bug
   d'origine, effet : le visiteur redevient « frais » pour les tests de départ).
5. **Bus** : 0x283A6 suit le passage des objets dans la même image ; le bus repart du bord est au top où il a
   disparu. Le remake attendait un top (position du bus décalée de 2 cases × 16 dans G1, exacte maintenant).

Relevé après corrections (G0 horloge 22 818 → G1 24 259, 32 graines) : horloge, compteur, bus (position, état,
passagers 12), réputation, pénalité, prêt, partants, stocks : identiques. Argent 178 960 (DOS 180 128, plage
176 480 .. 181 445), K+0xAE 650 (652, plage 626 .. 660), visiteurs 80 (79), présents 68 (67), passagers 74 (76),
ventes 274 (280), cases sales 8 (4, plage 2 .. 11) : tout dans la dispersion du remake.
Approché ou non importé (à reprendre si un écart apparaît) : champs propres aux nettoyeurs et aux gardes (+0x28,
+0x61, +0x64…), voitures et pièces des circuits, livre de comptes et séries des graphiques, conseiller.
Pour aller plus loin : des sauvegardes plus rapprochées (quelques centaines de tops) et un parc avec circuit,
gardes et artistes.

### Parc de démonstration (FN.G0 → FN.G1, 884 tops ; FN.G1 → FN.GY, 106 tops) — 29 novembre 2026
22 attractions (dont 2 montagnes russes, rivière, karts, 4 spectacles), 15 boutiques, 29 employés. Ajouts à
l'importeur : pièces de voie (classe 0x12 : +0x0C forme, +0x16 type de voie, +0x44 forme dessinée, +0x79 hauteur,
+0x85 station, +0x61 tête de looping, +0x90 / +0x80 / +0x7A looping, +5 & 4 pièce fixe), voitures (classe 0x0E autre
que le bus : +0x0E vitesse, +0x13 accélération, +0x45 tête, +0x61 suivante, +0x47 passager, +0x7A..+0x7E looping),
bus = objet n° B+0x2BE (les voitures sont aussi de classe 0x0E). Station : +0x12 = côté 0..3 (le remake garde côté + 1),
entrée = +0x49 (objet 6 sur la station, il doit passer devant l'emprise sur la carte) ; l'objet 0x1C est le dessin de
la station (aucun traitement dans 0x21681), sans équivalent. Minuterie +0x36 négative = durée écoulée (remake : 0).
Chaînes du bus refaites depuis l'objet bus (+0x47 arrivants, +0x45 partants).

Écarts corrigés dans le remake :
6. **Création d'un visiteur** (0x2845A) : argent = B+0x3E − hasard(128) sur 16 bits, sans borne (le parc de démo a
   B+0x3E = 0 : visiteurs à ~65 400, Σ argent des visiteurs juste maintenant) ; ordre des tirages argent, vitesse,
   type, puis un tirage de plus pour le type 0 (drapeau +5 & 4, image 0x544 / 2 au retour de boutique, non gardé).
   Le remake bornait l'argent (200..10 000) et tirait le type d'abord.
7. **Cadence des images** : +0x14 est un compte à rebours, l'image avance quand l'ancienne valeur est < 1 : attraction
   classique tous les 2 × délai + 1 tops (0x2FB85), spectacle délai + 1 (0x30803, rechargé à +0x13 et pas × 2) ; au
   départ +0x14 = délai (0x31ED3). Le remake avançait tous les 2 × délai (spectacles compris).
8. **Spectacle** (0x30803) : la construction (+0x38) n'est payée qu'avec du public à bord ou à l'embarquement ; le
   remake payait aussi le spectacle vide (−33 000 de trop sur le relevé).

Relevé après corrections : argent 486 147 (DOS 486 587), K+0xAE 298 (306), présents 151 (150), passagers 148 (151),
usure 343 (353), bus identique (passagers, position, état). Restent hors plage, de peu : Σ bonheur des visiteurs
(+8 % sur le parc de démo, −0,5 % sur l'autre), Σ faim, visiteurs de l'année + 1 ; par attraction : 1re montagne
russe 4 tours au lieu de 5, rivière (aucun bateau parti), une attraction qui n'a pas démarré. À suivre : humeur
(0x672A5) et embarquement des circuits (0x3006A, 0x41F3D).

### Suite du relevé (humeur, arrivées, décor) — 29 novembre 2026
Nouveau contrôle dans otp_dos : la graine est sauvée, donc le **nombre de tirages du hasard** fait par le jeu entre deux
sauvegardes se retrouve en itérant le multiplicateur (0x18B92). Jeu / remake : MATT G0→G1 3 705 / 3 696, G1→GY
564 / 554, FN G0→G1 20 261 / 20 146, G1→GY 2 313 / 2 326. Les tirages du remake se comptent par appelant
(rnd_count dans Sim). La météo (0xB14CC, hors sauvegarde) en fait quelques-uns qu'on ne peut pas reproduire.

Correspondances ajoutées : **lien de case < 0 = petit décor** (arbre…), valeur = +0x26 du modèle (0x22E22 cherche le
modèle dont +0x26 vaut le lien) ; l'importeur le met dans dmodel (256 sur le parc de démo, 22 sur l'autre).
Pendant un tour de bateau ou de kart, **+0x58 = vitesse à pied** (rendue en fin de tour), sinon sens d'avant.
Artiste en spectacle : +0x4D = case visée (n° de case).

Écarts corrigés :
9. **Humeur des passagers** (0x24F41 → 0x672A5) : « état 14 et appel multiple de 8 » est une seule condition ; les
   7 autres appels (tous les 8 tops en phase 1) prennent la branche générale (voisins, saleté, faim, séjour).
10. **Arrivée du bus** (0x2223B → 0x282E7) : tourné vers l'allée, +0x14 = 256 / vitesse, il fait le pas avant de
   décider ; le remake décidait sur place, hors allée, et passait égaré (état 6).
11. **Bonus de décor** (0x277E1) : K+0x37 += prix / 16 (score « décor » des classements, 0x7401C) ; fin d'année :
   K+0x37 et K+0x3F remis à 0 pour le joueur, K+0x43 / +0x37 / +0x3F pour les concurrents (manquaient).
Comparaison par visiteur (même numéro d'objet, écart de bonheur entre deux sauvegardes) : la plupart des visiteurs
ont exactement le même écart dans le remake ; les autres ont divergé (chemin, artiste rencontré).
À suivre : sur FN G0→G1, le remake donne 50 % de bonus de décor en plus (K+0x37 : +1 959 contre +1 308) et un bonheur
total plus haut (+16 %), alors que G1→GY et l'autre parc concordent ; rivière (0x3006A) et ventes un peu basses.
Importeur, suite : l'objet 0x1C est l'**entrée-station** quand c'est le +0x49 de la station (rivière, karts : dessinée
par orientation) et un simple dessin sinon (montagnes russes, dont l'entrée +0x49 est un objet 6). Un visiteur en pause
(état 60 / 26) garde dans +0x20 l'étape de l'état repris (+0xBC) : sans elle, un visiteur en pause au portail, déjà
entré, repayait l'entrée (K+0x33 + 1 sur le relevé). Bonheur total du parc de démo maintenant dans la plage ; restent
un peu hors plage les ventes (−9 %), la faim et le bonus de décor (+7 %), sans écart de règle trouvé dans 0x68149
(achat, relu : identique) ni 0x277E1.
**Le dessin consomme le hasard du jeu** (relevé des 51 fonctions qui appellent 0x18B92) : 0x1DD27 (voitures sur la
voie, bus) tire un nombre pour faire trembler une voiture d'attraction usée (usure > fiabilité, −(hasard & 3) en
hauteur) ; 0x69840 (passagers dessinés) choisit au hasard le visiteur montré dans le labyrinthe (+0x4D / +0x85 de
l'attraction, image du visiteur posée par le dessin, 0xB4E5A). Ces tirages n'ont lieu que pour ce qui est à l'écran :
la suite du hasard du jeu dépend de la vue, une reprise exacte est donc impossible en général, et une partie de
l'écart sur le nombre de tirages (parc de démo : −115 sur 20 261) vient de là. Le remake garde un hasard
indépendant de l'affichage (choix voulu, à garder) ; le dessin du labyrinthe ne touche pas la simulation.
Aussi hors simulation dans l'original, mais sur le même hasard : 0x36BFC / 0x398DF (écran des pensées, 3 et 4 tirages).

### Concurrents (parc de démo, 20 parcs IA) — 29 novembre 2026
otp_dos compare maintenant les fiches J et K des concurrents octet par octet (graine sauvée). Sur FN G0 → G1, avant
corrections : argent, prêts, présents et cours identiques pour les 20 parcs, mais deux erreurs de signe :
12. **0x6EE22, prix des boutiques** (K+0xF2 / +0xFE / +0xE8) : le coefficient 0xBDE7C[…] est un octet NON signé ; le
   remake le lisait signé → prix négatifs (199 → −20) dès le premier mois de chaque parc.
13. **0x7085C, K+0xB6 (argent moyen des visiteurs) et K+0xBA** : non signés (comparaison, décalages >> 3 / >> 4,
   divisions par le nombre de visiteurs) ; le remake divisait en signé (−41 au lieu de 0x00FFFFD6 sur le relevé).
Après corrections : 20 parcs, 1 octet différent dans J (J10+0x35, compteur de prudence, +10 d'écart) et 3 dans K
(prix d'entrée K+0x1D de trois parcs dont le calcul tire au hasard % (J+0x1F + 1) : écart de hasard). La simulation
du parc de démonstration (regress) n'en dépend pas.

### Personnel — 29 novembre 2026
otp_dos compare aussi chaque employé (état, case) à la seconde sauvegarde. Correspondances ajoutées à l'import :
recherche de chemin (0x349EB) **+5 & 0x10 / 0x20 = contournement main gauche / droite**, **+0x71 = n° de la case de
sortie du contournement** (pour tous les objets mobiles ; un mécanicien qui contournait un obstacle repartait de
l'autre côté) ; **+0x4D = n° de case** : retour après une grève, case de retour du garde, case visée par l'artiste.
FN G1 → GY : 24 employés sur 29 identiques ; les écarts restants sont des nettoyeurs à un carrefour sans case sale
(choix au hasard, 0x62FEA) et des artistes dont le public diffère. Ventes du parc de démo revenues dans la plage.
Spectacles (0x30803) : +0x59 = n° du spectacle, **+0x36 = rang dans la suite 0xB8C60** (pas une minuterie), +0x89 = image
du numéro, +0x87 = image du décor, +0x92 compteur d'images. Importés : les quatre spectacles du parc de démo font les
mêmes tours et les mêmes entrées que le jeu sur les deux intervalles.

### Météo, artistes, choix de sortie des visiteurs — 29 novembre 2026
- **La météo fausse la comparaison** : 0xB14CC.. n'est pas sauvé. Sur MATT G1→GY le remake tirait une pluie (−30 de
  bonheur à tous les visiteurs) que le jeu n'a pas eue (aucun visiteur « parapluie », +5 & 0x80, dans les sauvegardes
  de test). Option `sans-meteo` d'otp_dos ; avec elle, sur MATT G1→GY, chaque visiteur reste à moins de 30 points
  du jeu (Σ −371 contre −380). Les relevés plus anciens « dans la plage » du parc de démo l'étaient en partie grâce
  à des pluies du remake.
14. **Artistes au repos (0x326DA) et en marche (0x32A06), choix du public (0x32E81)**, transcrits dans l'ordre : au
   repos, compte +0x14, regard 1 à 5 cases devant, +0x20 divisé par 2, < 26 → vers l'arrêt du bus (B+0x2CA :
   x − (hasard(10) − 5), **y − hasard(5)** ; le remake visait la rangée du mur − 1), demi-tour d'un quart quand
   +0x14 % (+0x20 / 4) = 0 (un tirage, toujours ; le remake comptait sur l'horloge, deux tirages, une fois sur deux),
   puis 0x32E81 en dernier ; image de repos MSTA[+0x28 + sens]. En marche : si un visiteur est à côté (même content),
   l'artiste ne bouge pas ce top. 0x32E81 tel quel : visiteur en état 8 (le test « état 10 / 12 » porte sur l'artiste)
   et +0x8B de l'artiste < 1.
15. **Choix de sortie d'un visiteur** (0x22E22, fin) : pour la case voisine, le jeu lit 0xB4990[PROPRIÉTÉS] (mot +0 de
   0xB44D9) au lieu de 0xB4990[forme] ; vérifié dans le code machine (0x23F1A, 0x23F7C, 0x23FC7 : movzwl 0xB44D9 puis
   movzbl 0xB4990). Bug d'origine gardé.
Restent sur FN G0→G1 (sans météo) : bonheur total +6 %, bonus de décor +7 %, ventes −8 %, à la limite de la plage.
16. **Listes d'objets par case : ajout en tête** (0x185C1 : +2 = ancienne tête, +0 de l'ancienne tête = nouvel objet,
   lien de la case = nouvel objet). Le remake ajoutait en queue ; l'ordre décide qui est diverti, servi ou contaminé
   en premier. L'import pose les listes à rebours pour garder l'ordre sauvé.
17. **Passagers dans la liste de leur case** : 0x30B19 (montée) ne retire pas le visiteur de la liste de sa case ;
   dans toutes les sauvegardes, chaque passager (état 14) est chaîné à la case de sa position. Le remake l'en retirait.
18. **Se ranger dans une file** (0x243DD) : le visiteur se met derrière n'importe quel visiteur en attente (état 12,
   +0x1E nul) de la case et prend son +0x16, sans regarder si l'attraction est ouverte. Le remake refusait devant une
   attraction fermée (garde-fou maison) : sur le parc de démo, l'attraction 112, à l'arrêt, avait 13 visiteurs en file
   au lieu de 17, et les autres se promenaient (bonheur et bonus de décor trop hauts). Après correction : file 30
   contre 35 en G1, tirages MATT G0→G1 3646 contre 3705 (3546 avant).
- **Éjections** : 0x253BD pose le bonheur à −1000 (atterrissage d'un éjecté). Sur le parc de démo, entre G0 et G1,
  deux passagers des montagnes russes (attraction 127, usée) ont été éjectés dans le jeu ; le remake en tire 0 à 2
  selon la graine (compteur « éjectés » d'otp_dos ; OTP_DETAIL=1 détaille chaque graine). Avec une éjection double,
  le bonheur total du remake perd environ 3 000 : une bonne part de l'écart restant vient de ce hasard.

### Recherche : le dernier modèle d'un domaine peut rester introuvable (bug d'origine corrigé) — 29 novembre 2026
0x53F13 : un domaine se termine quand B+0x64C (dépense) ≥ B+0x664 (coût = Σ recherche × 512 pour attractions et
boutiques, × 128 pour les équipements) ; les points K+0x120 ne valent que budget / 64 (/ 16 pour les équipements)
arrondi par défaut, et une découverte exige coût × 8 < points (strict). Les points gagnés égalent au mieux la somme des
coûts : le dernier modèle (le plus cher : la Fontaine Centrale, recherche 61) n'est souvent jamais trouvé, puis le
domaine se termine et ses points sont remis à 0. Simulation avec un budget constant de 16 à 3 000 : 1 128 budgets sur
2 985 finissent sans la fontaine. Corrigé : quand un domaine 1, 2 ou 4 est fini (y compris dans une partie déjà
sauvée, au passage mensuel suivant), ce qui reste à découvrir devient disponible, avec l'annonce habituelle.
19. **Client servi (0x260F4, état 0x3A)** : si l'image de service de la boutique (+0x5F) est nulle, la vente se fait
   aussitôt. Le remake avançait l'image 0, qui ne revient jamais à la première : deux clients servis ensemble au même
   comptoir (le premier visiteur de la case est servi, et l'ajout en tête en fait souvent le dernier arrivé) → le
   second restait figé des milliers de tops. Visible dans le parc de démo (boutique 106). Ventes : test de
   non-régression 1 228 → 2 110 clients ; FN G0→G1 150 contre 161 dans le jeu (145 avant), MATT 285 contre 280.
- **Train de l'Ouest (montagnes russes, mode 6)** : un passager peut attendre longtemps à quai (jusqu'à ~2 600 tops dans
  le parc de démo) ; 0x41F3D ne fait partir le train que plein (0x30B19 → 0x31ED3 quand +0x30 ≥ +0x26), sans délai.
  C'est le comportement d'origine (FN G1 → GY : le passager seul de l'attraction 127 attend toujours).

### Le vrai jeu comme arbitre, tic par tic — 30 décembre 2026
**Méthode** (tools/dos, src/doscmp_tic.c) : Theme Park DOS tourne dans un DOSBox 0.74-3 modifié (sans écran, temps
virtuel, ordres par un tube). Une sauvegarde est injectée en mémoire au début d'un tic (blocs de la table 0xB1515, comme
0x2E035). Points d'arrêt : 0x12B1F (début du tic : état complet), 0x2170C (chaque objet : numéro et graine), 0x18B92
(chaque tirage : appelant), 0x11D43 (fin du tic, avant le dessin). Code en mémoire physique = adresse + 0x178000, données
= adresse + 0x15D000. `otp_tic` importe chaque état, joue UN tic du remake en remettant la graine du jeu avant chaque
objet, et compare à l'état suivant : un écart accuse un seul objet.
**Résultat** : FN G0, FN G1, MATT G0, MATT G1, 2 400 tics chacune, puis FN G0 sous pluie, neige et orage (700 tics) :
plus aucun écart d'état, de tirage, d'argent, de faim, de séjour ni d'ordre dans les cases ; reste le bonheur de passagers
de montagnes russes (voir « gardé corrigé »).

Corrigé d'après ces écarts :
20. **Portail** (0x223C1 → 0x6804A) : compare l'accueil BRUT du prix d'entrée au dernier bus, sans pays, pénalité ni
   plafond ; le remake reprenait le calcul du bus (0x67CD4) et refoulait trop de monde.
21. **Dernier plaisir +0x75** : comparé à l'horloge en NON SIGNÉ. La pluie l'avance de (météo + 8) : chez qui sort d'un
   tour, il dépasse l'horloge et le visiteur s'en va (état 0x40). Vérifié sur le vrai jeu. 0x68616 (achat) n'y touche pas.
22. **Vomir** coûte 300 de bonheur, 8 de faim, 4 de soif et 3 000 de séjour : 0x22E22 continue après l'état 0x3E.
23. **Boutiques** : la case où entre un visiteur (état 0x14) le range EN QUEUE (0x18ADF → 0x1883E) ; le servi est le premier
   visiteur de la case ; +0x5F n'est pas remis à 0 ; le client s'anime ; pas de tirage pour un article sans réglage.
   Jeux (0x2634B) : fini quand l'image SUIVANTE est la première ; l'animation gagné / perdu ne se jouait jamais.
24. **Listes de case**, complément du n° 16 : en tête (0x18A44) sauf voitures et entrées de boutique (en queue) ;
   mécaniciens et barrières (0x1864A) : la case est triée par sous-position y à chaque pas.
25. **Sortie d'attraction** (0x24F82) : 1re allée voisine dans l'ordre 0..3. **File** : celui qui se range perd son suiveur
   (+0x1E = 0). **Pause** (0x273C8 / 0x27494) : sens d'avant rendu (+0x58), variantes en fin de pause forcée.
26. **Trains** : 0x31ED3 commun aux classiques (0x65F71 compris) ; éjection AVANT de bouger la voiture, dans le sens du
   visiteur ; déraillement : + (souris x & 3), pas un tirage. **Bateaux** : tirage 0x65E3D à chaque case ; la station ne
   compte que par la case de son objet. **Spectacles** : pas de phase 1 ; 0x65F71 à chaque image.
27. **Personnel** : jamais recentré en marchant ; le mécanicien libre décide en changeant de case (0x33F14) ; fins
   d'animation vues au bon tic (0x33133 à chaque tic, 0x333CB au tic d'image).
28. **Bus** : traité à son rang parmi les objets, départ (0x283A6) après eux ; attente 101 tics ; à la descente, sens est
   si côté de l'arrêt + bit du tirage = 0 (les deux sens étaient inversés).
29. **Images** : cadence sur le compteur commun 0xD3AF8, pas un compte par objet.
Import : panneaux (objet 0x14 état 8), image de service, toilettes, coincés, voitures (+0x14), station 0x1C, dernière pensée.
Gardé corrigé (bug d'origine) : +0x45 (voiture d'un passager) n'est jamais effacé après le tour ; au tour de montagnes
   russes suivant, le jeu ne lui donne pas de voiture : il n'est pas dessiné et ne gagne pas le bonheur de la voie.


### Suite : fin d'année, fins de mois, concurrents, explosions — 30 décembre 2026
`otp_tic` compare aussi le parc, les 25 fiches de concurrents (octet par octet), les pays, les modèles et la carte
(lignes PARC ; OTP_CARTE=1 : chaque case). `tools/dos/cas.py` force un cas (attractions usées, grève).
**Résultat** : 1er janvier 2001 du parc FN (24 concurrents) et 1er janvier 1998 du parc MATT, deux fins de mois, parc de démo,
explosions en série : identiques au jeu, sauf les points « gardé corrigé » ci-dessous.

30. **1er janvier** (0x12B1F) : la fin d'année 0x7401C passe AVANT les comptes du mois ; le remake faisait l'inverse. Le prix
   gagné (0x76FA3) est versé après les classements, donc n'y compte pas. Ordre des tirages : 0xD668C, 0xD668E, pays,
   créations, décor des concurrents, cours (joueur d'abord).
31. **Décor des concurrents** (0x768BA) : +0x7C += hasard(4 × années), +0x7E += hasard(années) / 2 : il manquait.
32. **Création d'un concurrent** (0x6E7E6) : décalages en mots lus comme des octets ; l'achat prévu (+0x0F) valait 0 au lieu
   de −1 : un nouveau concurrent n'embauchait personne. +0x4B (entrepôt), +0xA7..+0xA9 corrigés ; salaires de la table vivante.
33. **Ventes des concurrents** (0x7085C) : quantités tronquées à 16 bits, prix non signés. **Montagnes russes** (0x6EE22) :
   comparaison non signée ; un concurrent endetté prévoyait d'en acheter une. Records du cours +0x6E / +0x72 à la fin d'année.
34. **Bus moyen** (0x68E34, K+0x51) : relevé à la phase du compteur J+0x33, et à chaque pose ou démolition d'attraction (avec
   l'accueil du prix +0x2C0) ; le cours de l'action du joueur s'en sert (le remake prenait toujours 20).
35. **Dividendes** (0x729D8) : le joueur n'en verse jamais (le test porte sur la fiche qui reçoit). Comme l'original.
36. **Bordure fleurie** (0x12B1F, fin) et **petits arbres** : la bordure effaçait les arbres au bord des allées ; une case avec un
   lien négatif est occupée. **Admirer un décor** (0x22E22) : seulement si aucun visiteur n'est sur la case.
37. **Deuxième exemplaire d'une attraction** (0x2EBB7 / 0x31748) : l'attrait ajouté est divisé par le nombre d'exemplaires, elle
   comprise (la 2e vaut la moitié) ; le remake la comptait en entier.
38. **Démolition et explosion** : les cases redeviennent herbe haute (0) ; la case de file devant l'entrée part aussi ; les
   visiteurs en file ne sont pas touchés, chacun s'en aperçoit à son tour (0x24DFE) ; les panneaux oublient l'objet démoli
   (le remake gardait une cible périmée, reprise ensuite par un autre objet) et partent s'ils n'ont plus de cible.
   Débris (0x664F1 / 0x665AE) : 6 tics, fiche prise après celle de l'attraction.
Import : nombre de concurrents (0xD66F0, et non la force 0xD66F6), pays occupés, comptes du mois et graphiques, débris, arbre
sous un visiteur, point du tour du mécanicien (emplacements vides du modèle).
Gardé corrigé (bugs d'origine) : un débris qui disparaît compte comme un visiteur qui part (0x28752 : présents − 1 à chaque
explosion) ; l'impôt local lit 64 cases après la carte ; livre plein, une ligne écrite hors du tableau (solde de départ ajusté).


### Suite : construction, tondeurs, négociations, grève, application — 30 décembre 2026
`tools/dos/ordres.py` joue de vrais ordres du joueur dans le jeu DOS (exécuteur 0x2CCF8, code 0xD441F, case 0xD4420) et
`otp_tic` les rejoue ; `porte.py` pose entrée et sortie à la souris ; `nego.py` force une négociation.
**Résultat** : allées, files, haies, lacs, rivières, circuits de karts, ponts, arbres, boutiques, toilettes, fontaine, personnel,
sens uniques, bulldozer, attractions, stations et voies : même carte et mêmes objets. Circuit et rivière neufs avec visiteurs :
2 467 tics identiques. Tondeurs : 7 ouvriers, 661 tics. Négociations : 10 tours sans écart, puis grève sur 400 tics.
Entrée et sortie cliquées à la souris (4 attractions, un labyrinthe compris) : mêmes places, sens et images.

39. **Arbres** (0x28943) : un arbre empêche de poser allée et haie ; un arbre sur un arbre le remplace, pas sous un visiteur.
40. **Pont de file** (0x28E5A / 0x2BCEE) : une file franchit une rivière droite, et son retrait rend la rivière ; les ponts ne
   se raccordent pas en diagonale ; une allée se raccorde à la sortie d'une station de circuit dont la file est reliée (0xB8C4E).
41. **Fiches à la pose** : 1re libre = entrée, 2e = attraction, 3e = dessin de station ; ni départ ni phase 1 à la pose d'une
   station ; entrée du labyrinthe posée telle quelle. La fontaine marque sa case centrale (0x67).
42. **Tondeur** (0x617E0, 0x619BF, 0x61BEC, 0x61DE9, 0x61F81, 0x627D3, 0x629DB) : porté tel quel (bandes, demi-tours, reprise).
43. **Grève** (états 58, 60, 62) : jamais recentrés, marchent même sans allée. **Point de rendez-vous** : la case de l'arrêt de
   bus ; le remake visait une ligne trop haut (artistes compris).
44. **F9** : passer en Legacy ferme les fenêtres d'OpenTP, qui restaient par-dessus l'écran d'origine.
Gardé corrigé : +0x2A (compte de la file) ne redescend jamais pour rivières et karts dans le jeu ; rivière ou circuit sur un arbre
l'enlève ; le bulldozer enlève la pièce de voie (le jeu n'efface que la case).
Application : `tools/app/souris.c` (à lier avec -Wl,--wrap=SDL_PollEvent,--wrap=SDL_GetTicks,--wrap=SDL_Delay,
--wrap=SDL_RenderPresent) joue un scénario à la souris sans écran, écrit par `tools/app/scenario.py`. Partie neuve jouée sous
ASan / UBSan : aucune erreur.
