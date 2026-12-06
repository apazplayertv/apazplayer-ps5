# ApazPlayer pour PS5 — interface cinéma native

Version de développement : `00.003.002`. Identifiant local de test : `PPSA88127`.
Ce dossier est un fork local de ProsperoTV, révision d'origine
`9106a61d37dde08ca7975de6a96510074ce2bea8`.

## Architecture

L'interface est native C++/OpenGL, avec l'identité d'ApazPlayer : oiseau,
fond cinéma, accent bleu, navigation supérieure et accueil à rangées horizontales.
Le moteur IPTV, les importeurs M3U/Xtream et le lecteur matériel proviennent
de ProsperoTV. Aucun serveur Windows, compte ApazPlayer ou service cloud n'est
nécessaire pendant l'utilisation sur la console.

L’accueil présente une bannière cinéma avec affiche, fiche et favoris, puis les
films et épisodes en cours, des films pour la soirée, la prochaine série et
la télévision en direct. Les découvertes sont renouvelées chaque jour UTC
avec un ordre stable pour une même source, sans catalogue fictif fourni.
Les favoris TV passent en priorité dans la rangée de télévision.
Les titres restent sous les images. Sans source, le bouton ouvre Sources.

La navigation reprend Windows : Accueil, TV en direct, Films, Séries, Ma liste,
Sources, Paramètres. La recherche et les neuf points sont dans le bandeau.
Les catégories proviennent des groupes et genres du fournisseur. Films et
Séries ont leur propre grille. Les favoris des trois types sont conservés
localement et isolés par source ; les contenus masqués restent filtrés.
Les cinq ambiances reprennent Océan, Violet, Soleil, Forêt et Rose.
Les réglages techniques natifs restent dans les paramètres avancés.

## Isolation

- Identité et dossier d'application distincts de `PPSA99003`/ProsperoTV.
- Données dans `/data/apazplayer`, ou le stockage privé du titre si cet accès
  n'est pas disponible. Les données de ProsperoTV ne sont pas importées.
- Mises à jour manuelles. Le contrôle des nouvelles versions ProsperoTV est
  désactivé, afin d'éviter de remplacer ApazPlayer par l'application d'origine.
- Aucune source IPTV réelle et aucun identifiant de fournisseur ne sont livrés.
- L'identifiant de test n'est pas une attribution officielle de Sony.

## Compiler et vérifier

Depuis Windows avec Ubuntu 24.04 dans WSL et les dépendances décrites dans
`docs/DEVELOPMENT.md` :

```powershell
.\apaz\build.ps1 preview
.\apaz\build.ps1 test
.\apaz\build.ps1 native
```

Le mode `preview` utilise le même code de dessin que la console et produit des
captures dans `opengl-ui/build/snapshots/`. Les sources et flux des captures
sont des jeux d'essai locaux, jamais le compte du fournisseur.
Ce rendu PC ne valide pas le décodage ni le comportement sur une vraie PS5.

Le mode rapide `APAZ_HOME_REVIEW=1` vérifie également que deux rendus identiques
restent identiques et que le logo/nom ne perdent aucun pixel après le chargement
du catalogue et la navigation. Le patch `mesa-buffer.patch` adapte uniquement
le rendu PC aux pilotes Mesa : chargement complet des instances et liaison
individuelle des atlas de polices. La compilation console définit
`APAZ_PS5_NATIVE` et conserve les deux chemins optimisés d'origine.

Le mode `native` assemble le titre dans `~/apazplayer-ps5-build` sous WSL,
puis génère le dossier `dist/PPSA88127` et son archive. Le contrôle final vérifie
l'identité, la version, les fichiers essentiels et l'empreinte du composant
auxiliaire construit pour ce titre. Il ne déploie rien sur la console.

Sur un PC ARM64, `prepare-builtins.py` extrait le runtime LLVM x86_64 d'une
archive Ubuntu dont l'empreinte est fixée dans le script. Le paquet n'est
jamais installé sur le système hôte. Les autres dépendances conservent les
versions et contrôles d'intégrité du projet d'origine.

## Validation sur console

L’utilisateur a confirmé que la version ApazPlayer 0.2 fonctionne sur sa PS5
13.00. Le moteur de lecture est conservé. Cette version 0.3 doit encore être
vérifiée sur console : commandes, source, TV/film/épisode, retour au catalogue,
reprise, audio et plein écran. Les aperçus PC ne valident pas le décodage PS5.

La vérification rapide de tous les nouveaux écrans utilise
`APAZ_DESIGN_REVIEW=1 TV_LANGUAGE_OVERRIDE=3 bash apaz/build.sh preview`.
Elle emploie uniquement des sources fictives locales au test. Les anciens tests
de navigation de la version 0.1 sont archivés dans `apaz/legacy-tests/` ; les
scénarios actifs visent les nouveaux parcours et conservent les suites backend.

## Sources et licences

Base : https://github.com/ThatGuyKalvin/ProsperoTV

Ce portage dérivé reste sous GPL-3.0-or-later. Voir `LICENSE` et
`THIRD_PARTY_NOTICES.md`. Les copyrights et notices d'origine sont conservés.
Les changements ApazPlayer se trouvent principalement dans `apaz/`,
`opengl-ui/src/tv/{app,draw,home_screen,theme}.*`, les métadonnées et ressources
du lanceur, et les fichiers de stockage/mise à jour de `opengl-ui/ps5/src/`.
Le dépôt source et ses scripts permettent de reconstruire l'application.

## Langues de l’interface (0.3)

Paramètres → Langue de l’interface propose la langue du système, le français,
l’anglais, l’espagnol, le portugais et l’arabe. Le choix est enregistré sur la
console et appliqué au prochain lancement pour reconstruire tous les menus.
Les titres, adresses, identifiants et catégories du fournisseur restent intacts.
L’arabe utilise la composition HarfBuzz/FriBidi et une disposition de droite
à gauche avec navigation directionnelle adaptée ; les polices RTL sont incluses.
Les libellés cinéma sont dans `apaz/cinema-translations.tsv` ; exécuter
`python apaz/generate-translations.py` après leur modification. Les traductions
techniques du lecteur conservent le catalogue existant.
