# ApazPlayer pour PlayStation 5

**Lecteur multimédia natif 4K pour PlayStation 5 (OpenGL / DualSense).**

- **Site officiel** : [apazplayer.com](https://apazplayer.com)
- **Téléchargement de la dernière version (`v1.0.82`)** : [GitHub Releases](https://github.com/apazplayertv/apazplayer-ps5/releases/latest)
- **Portail d'activation & Playlists (MAC + Key / QR Code)** : [panel.apazplayer.com](https://panel.apazplayer.com)
- **Support** : [support@apazplayer.com](mailto:support@apazplayer.com)

> **ApazPlayer est exclusivement un lecteur logiciel.** Aucune chaîne TV, film ou abonnement n'est fourni, hébergé ou vendu. Vous ajoutez librement vos propres playlists M3U ou comptes Xtream.

---

## Identité & Version

| Propriété | Valeur |
| --- | --- |
| Titre | `ApazPlayer` |
| Title ID | `PPSA88127` |
| Version actuelle | `1.0.82` (`contentVersion: 01.000.082`) |
| Plateforme | PlayStation 5 (application native C++20 / OpenGL) |
| Stockage local | `/data/apazplayer` |

---

## Fonctionnalités

- **Interface 4K OpenGL pensée pour la DualSense** : navigation rapide au D-Pad, L2/R2, recherche instantanée, favoris et reprise de lecture.
- **Décodage matériel PS5 natif & HDR** : H.264, HEVC (H.265) et VP9 jusqu'en 4K, avec HDR10/HLG natif (`VideoOut`), conversion GPU Dolby Vision Profile 5 et repli automatique en tone mapping SDR si le téléviseur ne prend pas le mode HDR en charge.
- **8 thèmes complets immersifs (60 fps natif GPU)** : *Aurore* (par défaut), *Vice Sunset*, *Tropical*, *Zen Forêt*, *Chill Lo-Fi* et 3 thèmes additionnels transforment toute l'application (arrière-plan, teinte des cartes en verre, bordures et accents), tout en respectant *Réduire les animations* et le mode *Contraste élevé*.
- **Indicateur de mise à jour discret intégré** : pastille non intrusive dans les Paramètres vérifiant automatiquement la dernière version disponible via `apazplayer.com` (fonctionne aussi pour les installations hors ProsperoStore).
- **1 an d'accès complet offert sur PS5 & QR Code 1-scan** : adresse MAC, Device Key et QR Code scannable affichés directement sur la TV pour envoyer vos playlists M3U/Xtream depuis votre téléphone via [panel.apazplayer.com](https://panel.apazplayer.com) (sans taper à la manette).
- **Sources M3U / M3U8 & Xtream Codes** : TV en direct 2 panneaux avec déduplication, Films & Séries (grille 2 panneaux avec barre de catégories épinglables/masquables), guide EPG, rattrapage (catch-up), contrôle parental +18 et Multiview.
- **13 langues intégrées** : Français, English, Español, Português, Deutsch, Italiano, Nederlands, Polski, Türkçe, العربية (RTL complet), 日本語, 中文 et Русский.
- **Contrôle complet pendant la lecture** : badge qualité dans l'OSD, indicateur réseau lissé, pistes audio, sous-titres, format d'image, pause du direct, minuterie de veille et statistiques de flux.

---

## Dernières versions

| Version | Nouveautés principales |
| --- | --- |
| **`1.0.82`** | **Notes de version & présentation** : version publiée avec la présentation complète d'ApazPlayer PS5 et la protection d'identité console de la `v1.0.81` (écran de récupération traduit dans les 13 langues). |
| **`1.0.81`** | **Protection d'identité console** : refuse de générer une nouvelle identité aléatoire dans le sandbox `/download0` lorsque l'accès système (`/data/apazplayer`) est indisponible au lancement, évitant les doublons d'appareils après un échec d'élévation. Affiche un écran dédié traduit dans les 13 langues invitant à vérifier le jailbreak puis fermer et relancer l'application. |
| **`1.0.80`** | **Identité console unifiée** : l'identité de l'appareil est désormais partagée au niveau de la console (`/data/apazplayer/`) afin d'éviter la création d'un nouveau profil lors d'un changement d'utilisateur PSN local ou d'un repli temporaire de stockage. Migration automatique transparente des profils existants. |
| **`1.0.79`** | **Diagnostic auto de playlist & traductions** : nouveau raccourci **Triangle (`△`)** dans **Sources** pour tester une playlist en arrière-plan (8 s max, détection IP locale, auth/expiration Xtream, compteurs `Live / Films / Séries`, vérification `#EXTM3U`, remontée anonymisée vers le panel admin sans URL ni identifiants). Traduit dans les **12 langues** + correction des retours à la ligne `\n` dans l'encadré QR. |
| **`1.0.78`** | **Maintenance & stabilité** : version incrémentée pour l'auto-update OTA (intégration recommandations d'amis sur l'Accueil, compatibilité panel & licences à jour). |
| **`1.0.77`** | **Signalement de flux en 1 clic** : nouvelle option **Support → Signaler ce flux** dans le menu de lecture pour envoyer un diagnostic technique instantané en arrière-plan (sans ralentir la vidéo et sans jamais transmettre d'URL ni d'identifiant fournisseur). Traduit dans les **14 langues**. |
| **`1.0.76`** | **Synchronisation entre amis & fluidité améliorées** : meilleure synchronisation de *Share with Friends* entre vos appareils liés, amélioration de la fluidité de lecture (TV en direct, Films & Séries) et de la réactivité générale de l'application. Inclut la mise à jour automatique in-app avec relance automatique. |
| **`1.0.75`** | **Première mise à jour automatique en direct (OTA)** : valide le cycle complet `apazplayer.com/api/latest` → vérification `sha256` + taille → téléchargement GitHub → remplacement sécurisé par PID → **relance automatique**, avec le panneau de mise à jour traduit dans les **14 langues**. |
| **`1.0.74`** | **Mise à jour automatique in-app avec relance automatique** : télécharge la nouvelle version directement depuis l'application, vérifie son intégrité (SHA-256 + `param.json`), remplace proprement les fichiers après fermeture réelle du processus (détection par PID), conserve toutes vos données et **relance automatiquement ApazPlayer**. Panneau de mise à jour entièrement traduit dans les **14 langues** (`en`, `fr`, `es`, `de`, `it`, `pt`, `nl`, `ar`, `he`, `ja`, `zh`, `ru`, `pl`, `tr`) avec journalisation dans `/data/apazplayer-update.log`. |
| **`1.0.73`** | **Synchronisation multi-appareils améliorée pour *Share with Friends*** : les notifications toast ne marquent plus automatiquement les recommandations comme lues afin qu'elles restent bien visibles sur vos autres appareils liés (**Android / Android TV, Windows & Espace Membre `/vip`**) jusqu'à ce que vous les ouvriez ou les masquiez avec `Carré`. |
| **`1.0.72`** | **Nouveauté majeure — Partage & Recommandations entre amis (Share to Friend)** : recommandez vos films et séries préférés directement depuis la fiche détaillée à la manette (`★ Recommander`), recevez instantanément les coups de cœur de vos amis sur l'Accueil PS5 dans la nouvelle ligne **« Recommandations d'amis »** (avec vraie affiche du film, notification automatique, recherche pré-remplie en 1 clic et masquage via `Carré`), même entre appareils différents (**PS5, Android / Android TV, Windows & Espace Membre `/vip`**) et même avec des playlists différentes — **100 % privé, zéro URL ou identifiant fournisseur partagé**. Traductions complètes dans les **13 langues**. |
| **`1.0.71`** | **Défilement accéléré dans la liste des catégories** : sur **TV en direct**, **Films** et **Séries**, un appui simple sur Haut/Bas reste précis (1 catégorie), tandis qu'un appui prolongé accélère progressivement le défilement (jusqu'à 8 catégories par pas) et s'arrête proprement sur la première catégorie en remontant. |
| **`1.0.70`** | **Expérience *Reprendre la lecture* plus fluide, plus propre et plus fiable** : 1 seule carte par série sur tous les profils (déduplication intelligente), reprise instantanée sans erreur des séries synchronisées entre appareils (ouverture directe sur le bon épisode jouable), conservation et récupération automatique des affiches lors de l'enchaînement d'épisodes ou sur les titres déjà enregistrés, et nettoyage automatique en arrière-plan des anciennes entrées cloud. |
| **`1.0.69`** | **Correction des doublons et de la reprise des séries dans *Reprendre la lecture*** : déduplication fiable des épisodes de séries (par identifiant de série, préfixe de titre et profil, y compris sur les profils secondaires), priorité automatique aux vraies lignes d'épisode locales par rapport aux placeholders synchronisés depuis le cloud (fin de l'erreur *« Impossible d'ouvrir / packet sync failed »* au lancement), et nettoyage automatique des anciens placeholders lors de la synchronisation. |
| **`1.0.68`** | **Nouvelle interface 2 panneaux sur Films & Séries** (colonne Catégories fixe à gauche avec badges de compteurs, favoris `★`, épinglage/masquage direct et grille compacte **6 × 2** de jaquettes à droite), **focus intelligent** dès l'ouverture dans les catégories (`×` pour zapper d'une catégorie à l'autre, `→` pour entrer dans les titres), **recherche globale unifiée** sur toutes les catégories et **grille Live-TV compactée en 4 × 3 (12 chaînes visibles au lieu de 6)** avec bannière *Hero* affinée et pagination `L2 / R2` ajustée. |
| **`1.0.67`** | Suppression des doubles téléchargements en file d'attente lors d'une synchronisation déjà en cours sur la même source, et affichage du compteur de chaînes chargées en direct dans la notification *"Mise à jour en cours"*. |
| **`1.0.66`** | Amélioration générale de la fluidité et de la réactivité, expérience de lecture 4K et séries encore plus stable, et optimisation des performances globales ainsi que de la synchronisation de votre bibliothèque. |
| **`1.0.65`** | Reconnexion HTTP `Range` renforcée en lecture VOD 4K (6 tentatives avec délais progressifs jusqu'à ~10,75 s), reprise automatique si l'ouverture échoue après un saut dans le film (*seek*) et réinitialisation du budget de tentatives à chaque *seek* pour réduire les coupures. |
| **`1.0.64`** | Suppression définitive synchronisée dans *Reprendre la lecture* (`removed_history_keys` / `removed_resume_keys`) sur **tous les profils** (Principal, Famille, Invité, Enfants) : un titre retiré sur PS5 disparaît aussi sur Windows & Android et ne revient plus. |
| **`1.0.63`** | Correction de la synchronisation cloud des épisodes de séries sur le profil **Principal** (regroupement par série parente, suppression des doublons `S01E01`/`S01E02` et récupération automatique de l'affiche). |
| **`1.0.62`** | Thème par défaut **Chill Lo-Fi** et **Profils famille** (`R3` dans *Paramètres* : Principal, Famille, Invité, Enfants avec masquage automatique `+18`), 100 % traduits dans les 13 langues. |
| **`1.0.61`** | **Filtre automatique des catégories par langue** (`R3` dans *Catégories* → masque en 1 clic les catégories étrangères, réversible) et **regroupement intelligent des doublons de qualité** sur les films (badge `×N` sur la jaquette, meilleure version par défaut, sélecteur `L2 / R2` dans la fiche détaillée). |
| **`1.0.60`** | **Traduction intégrale (100 % des 168 chaînes manquantes)** dans les 12 langues sur *Sources*, *Reprendre la lecture*, *Paramètres*, *Trakt*, *Partage*, *VOD* et *OSD* ; correction du glyphe `×` et de l'espacement du bouton *Retirer* ; détection étendue des pistes **Audiodescription** par titre/métadonnées (`AD`, `Audiodeskription`, `Commentary`, `Erzähler`). |
| **`1.0.59`** | Sélection intelligente de la piste audio par défaut (MP4 / MKV / HLS) : priorise automatiquement les pistes audio normales avant les pistes **Audiodescription** (`visual_impaired`) ou **Commentaires** (`comment`), puis les pistes marquées `default`. |
| **`1.0.58`** | En-tête de navigation épuré (sans rectangle, léger dégradé fondu vertical), rétablissement du **tri alphabétique des catégories**, traductions complètes (12 langues) sur les boutons/hints de la fiche détaillée et des favoris, et correction de l'affichage des caractères allemands/espagnols/portugais (`ß`, `ü`, `ä`, `ñ`, `é`) dans le menu de lecture. |
| **`1.0.57`** | Déduplication des séries dans *Reprendre la lecture* (1 seule carte par série avec le dernier épisode regardé, suppression propre de toute la série avec **Retirer**) et optimisation majeure de vitesse dans les très gros catalogues (100k–174k+ films) pour éliminer les freezes lors des rafraîchissements et changements de menus. |
| **`1.0.56`** | Fiche détaillée à l'ouverture d'un film, d'un épisode ou d'un élément de l'Accueil / Ma liste (Croix → fiche avec boutons **▶ Lire** et **+ Ma liste / ✓ Dans ma liste**), affichage de la note et du casting sur l'Accueil, badge favori `★` sur les affiches de la grille, notifications toast favoris et cohérence des contrôles DualSense. |
| **`1.0.55`** | Reconnexion automatique HTTP `Range` en lecture VOD (jusqu'à 4 tentatives avec délais progressifs) pour éviter les coupures de films/séries en cas de micro-coupure réseau ou timeout serveur, et traduction du message d'erreur de lecture interrompue. |
| **`1.0.54`** | Correction des freezes et pertes de cache VOD/Séries au redémarrage : suppression du `QuickCheck` bloquant sur les caches VOD, écriture SQLite rapide en mémoire pour les résumés et annulation propre avant sauvegarde. |
| **`1.0.53`** | Optimisation majeure de vitesse et de mémoire pour les très gros catalogues de films (100k+ titres) : suppression des doublons dans le cache SQLite, pré-allocation mémoire et court-circuit du parsing. |
| **`1.0.52`** | Timeout réseau étendu (30 s) pour le chargement des très gros catalogues VOD / Séries et playlists M3U / Xtream. |
| **`1.0.51`** | Synchronisation cloud plus rapide (20 s) et reprise multi-appareils des séries. |
| **`1.0.50`** | Améliorations de la synchronisation et des jaquettes *Continuer à regarder*, optimisations de performances. |
| **`1.0.49`** | Ajout des langues **Polski** et **Türkçe** (13 langues), *Aurore* par défaut + 3 nouveaux thèmes (8 thèmes), badge qualité dans l'OSD et indicateur réseau lissé. |

---

## Compilation (Développeurs)

Les scripts et la configuration spécifiques à ApazPlayer PS5 se trouvent dans [`apaz/`](apaz/README.md).

```powershell
.\apaz\build.ps1 native
```

Le paquet généré (`PPSA88127`) est livré sous forme d'archive `.zip` prête à déployer.

---

## Notes importantes

Cette version PS5 est un paquet homebrew non distribué via le PlayStation Store et nécessite une console compatible homebrew. Utilisation sous votre seule responsabilité.

### Provenance, Crédits & Différences (GPL-3.0)

ApazPlayer PS5 est développé et maintenu par **ApazStudio** (studio de développement spécialisé en logiciel).

Base technique open-source : le projet est dérivé de [ProsperoTV](https://github.com/ThatGuyKalvin/ProsperoTV) et basé sur [`ps5-native-app-boilerplate`](https://github.com/BlackBearReloaded/ps5-native-app-boilerplate) (BlackBearReloaded), tous deux distribués sous licence **GPL-3.0**.

Par rapport à la base d'origine, ApazPlayer PS5 apporte :
- **Portail web & QR Code natif (`panel.apazplayer.com`)** : affichage sur la TV d'une adresse MAC virtuelle, d'une Device Key et d'un QR Code pour gérer et envoyer ses playlists M3U / Xtream depuis un smartphone sans tout saisir à la manette.
- **Écosystème multi-plateformes unifié** (Windows, Android / Android TV, PS5, Samsung Tizen, LG webOS).
- **Support complet 13 langues** (Français, English, Español, Português, Deutsch, Italiano, Nederlands, Polski, Türkçe, العربية avec mise en forme RTL complète via HarfBuzz/FriBidi, 日本語, 中文 et Русский).
- **Confidentialité** : les URLs et identifiants M3U/Xtream restent stockés localement dans `/data/apazplayer` et ne sont jamais transmis lors du handshake de licence (seuls l'empreinte matérielle locale, la version de l'app et des compteurs numériques de sources sont envoyés). Un accès complet gratuit d'1 an est offert sur PS5, suivi d'une activation optionnelle via le portail.

## Licence & Support

Voir le fichier [LICENSE](LICENSE) à la racine du dépôt.  
Support & contact : **[support@apazplayer.com](mailto:support@apazplayer.com)** · [panel.apazplayer.com](https://panel.apazplayer.com).
