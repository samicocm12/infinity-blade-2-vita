# Infinity Blade II – PS Vita

*[English version](README.md)*

![L'écran titre](docs/images/title.jpg)

Portage d'**Infinity Blade II** sur PS Vita. Le moteur de la version Android tourne directement sur la console : un chargeur le place en mémoire, lui fournit les fonctions Android qu'il attend, et traduit ses graphismes avec [vitaGL](https://github.com/Rinnegatamante/vitaGL).

Le portage du premier jeu est ici : [infinity-blade-vita](https://github.com/samicocm12/infinity-blade-vita).

> **Les fichiers du jeu ne sont pas fournis.** Il vous faut votre propre copie de la version Android.

| | |
|---|---|
| ![Combat](docs/images/fight.jpg) | ![Sort de foudre](docs/images/magic.jpg) |
| ![La cour](docs/images/courtyard.jpg) | ![Écran du personnage](docs/images/character.jpg) |

*Ces quatre images et celle du haut viennent d'un essai sur PC, avec le même programme et les mêmes fichiers. Celles prises sur une vraie Vita sont plus bas.*

## Ce que le portage apporte

- Toute l'histoire, avec ses lieux, la magie, les gemmes, l'équipement et les trésors.
- **Écran tactile et boutons**, en même temps ou au choix.
- Un menu **COMMANDES** ajouté au jeu : chaque bouton peut recevoir l'action que vous voulez.
- Un bouton **ANTIALIASING** dans les options, pour des bords plus lisses.
- Le jeu prend la langue de la console, ou celle choisie dans ses options (menus et textes, menu COMMANDES compris).
- Musique, effets sonores et films.

## Installation

### 1. Préparer la console

Il faut une Vita ou une PS TV modifiée (HENkaku / Ensō, voir [vita.hacks.guide](https://vita.hacks.guide)), avec environ **2,4 Go libres** sur la carte mémoire.

#### A. Installer kubridge

Téléchargez `kubridge.skprx` sur [sa page](https://github.com/bythos14/kubridge/releases) et copiez-le dans `ur0:tai/`.

Ajoutez ensuite cette ligne sous `*KERNEL` dans `ur0:tai/config.txt` :

```
ur0:tai/kubridge.skprx
```

#### B. Extraire libshacccg.suprx

Installez et lancez [ShaRKBR33D](https://github.com/Rinnegatamante/ShaRKBR33D/releases), qui l'extrait de votre console.

Le fichier doit se trouver dans `ur0:data/`.

#### C. Redémarrer la console

*Facultatif :* [PSVshell](https://github.com/Electry/PSVshell) permet de monter le processeur à 500 MHz. Le jeu est plus fluide ainsi.

---

### 2. Récupérer les fichiers du jeu

Il faut l'APK Android d'Infinity Blade II, version **1.1.1**, et lui seul :

| | |
|---|---|
| Identifiant de l'application | `com.chair.infinityblade2` |
| Taille | 1 556 112 952 octets |
| SHA-256 | `E7516E98CAEE866E8F5395E22D89EDC258B474E9B6C5A1980E308CD74833358D` |

Le `.ipa` de l'iPhone ne convient pas. Pas besoin de vérifier le fichier vous-même : le programme de l'étape suivante s'en charge avant de commencer.

---

### 3. Préparer les fichiers pour la Vita (PC Windows)

La Vita ne sait pas lire les textures de la version téléphone. Un petit programme les convertit et range tout au bon endroit.

Il ne modifie pas votre APK et ne télécharge rien. Il faut **5 Go libres** sur le PC.

#### A. Télécharger ce dépôt

Bouton vert **Code** en haut de la page, puis **Download ZIP**.

#### B. Le décompresser

Clic droit sur le ZIP, puis **Extraire tout**.

Choisissez un emplacement court, par exemple `C:\Games\ib2`.

#### C. Mettre votre APK dans le dossier `apk`

Ouvrez le dossier décompressé jusqu'à voir ceci :

```
infinity-blade-2-vita-main/
├── apk/         <- votre APK va ici
├── tools/
├── README.md
└── ...
```

Le nom de l'APK n'a pas d'importance.

#### D. Ouvrir PowerShell dans ce dossier

PowerShell est la fenêtre de commandes fournie avec Windows.

1. Revenez dans `infinity-blade-2-vita-main`, le dossier qui contient `apk`.

2. Cliquez dans la **barre d'adresse**, en haut de la fenêtre.

3. Tapez seulement le mot `powershell`, puis appuyez sur **Entrée**.

Une fenêtre bleue ou noire s'ouvre. Sa dernière ligne finit par `infinity-blade-2-vita-main>`.

#### E. Coller la commande

Copiez cette ligne, collez-la **dans cette fenêtre** (clic droit, ou Ctrl + V), puis appuyez sur **Entrée**. Il n'y a rien à y changer :

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\prepare.ps1
```

- `prepare.ps1` est le programme qui fait le travail.

- `-ExecutionPolicy Bypass` autorise Windows à le lancer pour cette fois, sans changer aucun réglage de votre PC.

#### F. Laisser tourner

Comptez **une à trois heures**, selon le PC. Vous pouvez le laisser tourner et faire autre chose.

La fenêtre passe par cinq étapes, de `1/5` à `5/5`. La troisième est la plus longue ; une ligne montre l'avancement toutes les 15 secondes.

Si vous fermez la fenêtre, refaites D et E : le programme reprend où il en était.

#### G. C'est fini

Quand `Done` s'affiche, le dossier `for-the-vita` s'ouvre tout seul.

Il contient le dossier **`ib2`** : c'est lui qu'il faut copier sur la Vita.

#### Les films (facultatif)

Les quatre films du jeu sont trop grands pour la Vita : il faut les réduire, avec le programme gratuit [ffmpeg](https://ffmpeg.org/download.html).

Mettez `ffmpeg.exe` dans le dossier `tools`, puis lancez (ou relancez) la commande. Ce qui est déjà fait est gardé.

Sans lui, le jeu passe les films. Tout le reste marche.

#### Si ça ne marche pas

| Ce que vous voyez | Que faire |
|---|---|
| `there is no APK in the folder` | Mettez l'APK dans `apk`, puis relancez la commande. |
| `This is not the version this port was made for` | Ce n'est pas le bon APK, voir l'étape 2. |
| `Not enough free space` | Libérez 5 Go sur ce disque. |
| Le fichier `prepare.ps1` n'existe pas | PowerShell n'est pas ouvert dans le bon dossier : refaites D. |
| La fenêtre se ferme tout de suite | Ne double-cliquez pas sur `prepare.ps1`. Ouvrez d'abord PowerShell (D), puis collez la commande dedans (E). |

*Pour choisir vous-même les dossiers*, ajoutez ceci à la fin de la commande :

```
-Apk "C:\Games\InfinityBlade2.apk" -Out "C:\Games\ib2-vita"
```

---

### 4. Copier sur la Vita

#### A. Copier les fichiers du jeu

Avec VitaShell (USB ou FTP), copiez le dossier `ib2` (celui de `for-the-vita`) dans `ux0:data/`.

Vous devez avoir :

```
ux0:data/ib2/
├── libIB2.so
├── ib2.dat
└── files/
    ├── textures.bin
    ├── textures.tbl
    └── films/        (seulement si vous avez fait les films)
```

#### B. Installer le portage

Copiez `InfinityBlade2.vpk` (page **Releases** de ce dépôt) sur la console et installez-le avec VitaShell.

Il a sa propre place : le premier jeu, si vous l'avez, n'est pas touché.

#### C. Lancer le jeu

**Le premier démarrage est long** : l'écran reste noir environ deux minutes. La console fabrique les effets du jeu, puis les garde. Pendant les premiers combats, de courts arrêts viennent du même travail. Les démarrages suivants sont bien plus rapides.

## Commandes

L'écran tactile marche toujours, exactement comme sur téléphone. Réglages de départ des boutons :

| Bouton | En combat | Hors combat |
|---|---|---|
| △ | coup vers le haut | équipement |
| ○ | coup à droite | accélérer la scène (tenir) |
| ✕ | coup vers le bas | – |
| □ | coup à gauche | potion |
| Sticks | coup dans l'une des 12 directions | stick droit : caméra |
| L / R | esquive à gauche / à droite | accélérer la scène (tenir) |
| ↓ | bouclier (tenir) | – |
| ← | super attaque | – |
| → | magie | – |
| SELECT | infos sur l'ennemi | montrer ou cacher les infos |
| START | pause | pause / accélérer |

**Lancer un sort :** appuyez sur →, puis dessinez le signe au doigt ou avec un stick.

**Choc des lames :** appuyez vite et plusieurs fois sur △ ○ ✕ □.

**Fin de combat :** ✕, ou un bouton qui accélère, termine le décompte des récompenses, puis passe à la suite.

### Changer les boutons

Dans le jeu : icône du haut (ou START), la roue dentée, puis **COMMANDES**.

![Le menu COMMANDES](docs/images/controls.jpg)

1. Choisissez l'onglet **EN COMBAT** ou **HORS COMBAT**.
2. Touchez un bouton de la liste, ou allez dessus avec les flèches et appuyez sur ✕.
3. Choisissez son action.

**PAR DÉFAUT** remet les réglages de départ, **BOUTONS : OUI / NON** coupe tous les boutons. Vos choix sont gardés dans `ux0:data/ib2/controls.cfg`.

Dans les menus du jeu et pour avancer vers un repère, il faut toucher l'écran : il n'y a pas de curseur aux boutons.

## Fluidité

![Le jeu sur une vraie Vita](docs/images/game-vita.jpg)

*Sur une vraie Vita. Le compteur en haut à gauche est celui de PSVshell, pas celui du jeu.*

Mesuré en jouant sur une vraie Vita, par tranches de 10 secondes :

- un combat entier : entre 58 et 60 images/s ;
- une partie de 21 minutes : 55 à 59 images/s presque partout, avec des arrêts de quelques secondes aux changements de lieu.

Ces mesures datent de versions un peu plus anciennes que la 1.00. Si vous préférez la vitesse aux bords lisses, coupez l'**ANTIALIASING** dans les options.

## Limites connues

- Pas de ClashMob, rien en ligne, pas d'achats.
- Les personnages n'ont pas d'ombre au sol : avec cette bibliothèque graphique, c'est leurs ombres ou le halo du ciel, et le halo a été gardé.
- Textures recompressées : léger écart avec l'original, surtout sur les dégradés.
- Le jeu s'arrête quelques secondes quand il charge le lieu suivant.
- Toute l'histoire a été jouée sur PC, par un joueur automatique. Sur une vraie Vita, une partie seulement a été jouée.
- Pas encore vérifiés sur une vraie Vita : mise en veille puis reprise, retour au jeu après le bouton PS, très longues parties, PS TV.

## En cas de problème

| Ce que vous voyez | À vérifier |
|---|---|
| Le jeu se ferme tout de suite | `kubridge.skprx` est bien sous `*KERNEL`, et la console a redémarré ; `ux0:data/ib2/libIB2.so` et `ib2.dat` existent |
| Fermeture ou écran noir | `libshacccg.suprx` est dans `ur0:data/` ; la première fois, attendez trois minutes entières |
| Il manque des images ou le jeu plante en chargeant | la copie était incomplète : recopiez le dossier `ib2` |
| « This is not the version this port was made for » | ce n'est pas le bon APK, voir l'étape 2 |

Si le jeu s'arrête sur une erreur, il l'écrit dans `ux0:data/ib2/error.txt`. Pour signaler un problème, créez un fichier vide `ux0:data/ib2/debug.txt`, jouez jusqu'à ce qu'il revienne, et joignez `ux0:data/ib2/log.txt`. Supprimez ensuite `debug.txt` : le jeu est plus rapide sans lui.

**Sauvegarde :** le dossier `ux0:data/ib2/files/UnrealEngine3/SwordGame/Cloud`. Copiez-le avant une mise à jour. Supprimer le jeu de l'écran d'accueil ne l'efface pas.

## Compiler

Il faut [VitaSDK](https://vitasdk.org) en version **[softfp](https://github.com/vitasdk-softfp)** avec ses paquets (vitaShaRK, SceShaccCgExt, taihen, kubridge, mathneon, opensles, libsndfile, lame, mpg123, opus, libvorbis, libogg, flac, zlib), plus git, make et cmake. Essayé sous Windows avec MSYS2.

```bash
export VITASDK=/chemin/vers/vitasdk
bash build.sh
```

`build.sh` télécharge la base so-loader à la version exacte utilisée, applique les changements de `patches/`, compile vitaGL puis le portage. Résultat : `build/InfinityBlade2.vpk`.

| Dossier | Contenu |
|---|---|
| `source/` | le chargeur : démarrage, textures, son, films, boutons, menu COMMANDES |
| `tools/` | préparation des fichiers du jeu |
| `apk/` | vide : la place de votre APK |
| `patches/` | nos changements dans vitaGL et FalsoNDK |
| `assets/` | images et lettres du menu, page de lancement |

## Remerciements

- **Chair Entertainment** et **Epic Games**, pour le jeu.
- **Andy « TheFloW » Nguyen**, pour la méthode so-loader.
- **Volodymyr Atamanenko**, pour [soloader-boilerplate](https://github.com/v-atamanenko/soloader-boilerplate) et [FalsoJNI](https://github.com/v-atamanenko/FalsoJNI).
- **Rinnegatamante**, pour [vitaGL](https://github.com/Rinnegatamante/vitaGL), vitaShaRK, [so_util](https://github.com/Rinnegatamante/so_util) et ShaRKBR33D.
- **elliencode**, pour [FalsoNDK](https://github.com/elliencode/FalsoNDK).
- **bythos14**, pour [kubridge](https://github.com/bythos14/kubridge).
- L'équipe de **VitaSDK**.
- **Tokyoship**, pour le [dessin de la Vita](https://commons.wikimedia.org/wiki/File:PlayStation_Vita_illustration.svg) du menu, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/), réduit.

## Licence

Le code de ce dépôt est sous licence MIT, voir [LICENSE](LICENSE). Les bibliothèques gardent la leur (vitaGL : LGPL 3).

Infinity Blade II, son nom, son logo et ses images appartiennent à Epic Games. Projet de fan, sans lien avec Epic Games, Chair Entertainment ou Sony, et sans but commercial.
