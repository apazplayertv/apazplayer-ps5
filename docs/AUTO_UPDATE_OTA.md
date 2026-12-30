# Auto-update OTA in-app — ApazPlayer PS5 (`PPSA88127`)

Ce document résume l'architecture exacte, les invariants critiques, la checklist de release et les pièges à éviter pour que **toutes** les futures mises à jour automatiques PS5 passent sans erreur pour les utilisateurs.

> **Statut** : validé en conditions réelles sur PS5 (`1.0.74` → `1.0.75` en direct via `apazplayer.com/api/latest`, sans `dev/update-offer.txt`, panneau traduit en français, fermeture par PID, remplacement atomique et relance automatique).

---

## 1. Architecture de bout en bout

Une application PS5 ne peut pas écraser son propre `eboot.bin` tant qu'elle tourne dans son sandbox (`/mnt/sandbox/`). Le mécanisme fonctionne en 6 étapes :

1. **Détection (au lancement, non bloquant)** — `opengl-ui/ps5/src/tv_update.cpp` interroge `https://apazplayer.com/api/latest` (`ApazPlayer/site/api/latest.js`).
   - L'API retourne dynamiquement l'objet `ps5` depuis GitHub Releases (`apazplayertv/apazplayer-ps5`) avec :
     ```json
     {
       "version": "1.0.75",
       "zip": "https://github.com/apazplayertv/apazplayer-ps5/releases/download/v1.0.75/ApazPlayer-PS5-1.0.75-PPSA88127.zip",
       "sha256": "<64_hex_lowercase>",
       "size": 34970556
     }
     ```
   - `tv_update.cpp` convertit `1.0.75` → `01.000.075` (ou lit un `contentVersion` explicite) et n'active **`SELF_UPDATE_AVAILABLE`** que si **les 4 conditions** sont vraies :
     1. Version distante strictement supérieure à `contentVersion` dans `sce_sys/param.json`.
     2. URL `zip` commençant par `https://github.com/` (autorisée par `self_update_url_allowed()` dans `self_update.c`).
     3. `sha256` présent et exactement 64 caractères hexadécimaux.
     4. `size` présent et `> 0`.
   - Sinon, l'app retombe prudemment en mode annonce uniquement (`SELF_UPDATE_NOT_INSTALLABLE`) — **aucun téléchargement cassé possible**.
2. **UI traduite (14 langues)** — `opengl-ui/src/tv/update_sheet.cpp` affiche le panneau **ApazPlayer** (pas `ProsperoTV`) dans la langue de l'utilisateur (`tr(...)` sur les 7 fichiers `.inc`).
3. **Transfert vers le helper hors sandbox** — `self-updater.elf` (compilé et embarqué dans `/data/homebrew/PPSA88127/`) est envoyé au payload loader local (`127.0.0.1:9021`). Si le port `9021` est fermé, l'app échoue proprement sans rien modifier.
4. **Vérifications strictes avant tout changement** (`opengl-ui/ps5/update_helper/updater.cpp`) :
   - Détecte le dossier d'installation via ShadowMountPlus (`/user/app/PPSA88127/mount.lnk`), ou scanne les racines connues. Refuse si installé en image.
   - Vérifie l'espace disque libre avant téléchargement **et** avant décompression.
   - Vérifie le **SHA-256** exact du ZIP téléchargé.
   - Décompresse dans `<drive>/self-update/PPSA88127/staged` et vérifie `sce_sys/param.json` (`titleId == "PPSA88127"` **et** `contentVersion == available`).
5. **Fermeture réelle par PID & échange atomique** :
   - `opengl-ui/ps5/src/main.cpp` écrit `getpid()` dans `/data/apazplayer-update.pid` juste avant `sys::quit()`.
   - `updater.cpp` lit `/data/apazplayer-update.pid` (en boucle, pour éviter toute course au démarrage) et poll **`kill(pid, 0)`** jusqu'à `ESRCH`.
   - Attend 2 s (`settle`), puis appelle `swap_entries()` avec un dossier `backup` : seules les entrées présentes dans le ZIP sont remplacées, et en cas d'erreur tout est remis en place automatiquement.
   - Met à jour les fichiers enregistrés (`refresh_registered`), nettoie `<drive>/self-update/PPSA88127` et `/data/apazplayer-update.pid`, puis poste une notification PS5.
6. **Relance automatique best-effort** (`opengl-ui/ps5/update_helper/main.cpp`) :
   - Charge dynamiquement `libSceUserService.sprx` et `libSceSystemService.sprx` via `dlopen` / `dlsym`.
   - Appelle `sceSystemServiceLaunchApp("PPSA88127", nullptr, &param)` après 1,5 s.
   - En cas d'échec, les fichiers sont déjà mis à jour et l'utilisateur ouvre simplement l'app depuis l'accueil.

---

## 2. Fichiers clés

| Fichier | Rôle |
| --- | --- |
| `ApazPlayer-PS5/opengl-ui/ps5/src/tv_update.cpp` | Requête `/api/latest`, parsing `ps5` (`version`, `contentVersion`, `zip`, `sha256`, `size`), support `dev/update-offer.txt`. |
| `ApazPlayer-PS5/opengl-ui/ps5/src/main.cpp` | Écriture du PID dans `/data/apazplayer-update.pid` juste avant `sys::quit()`. |
| `ApazPlayer-PS5/opengl-ui/ps5/update_helper/main.cpp` | Logs POSIX dans `/data/apazplayer-update.log` (et fallback `dev/update.log`), callback `relaunch_app()` (`sceSystemServiceLaunchApp`). |
| `ApazPlayer-PS5/opengl-ui/ps5/update_helper/updater.hpp` | Déclaration du hook `environment.relaunch`. |
| `ApazPlayer-PS5/opengl-ui/ps5/update_helper/updater.cpp` | Vérification PID (`kill(pid, 0)`), `swap_entries()` avec backup, notification d'erreur avec `errno`, appel de `environment.relaunch`. |
| `ApazPlayer-PS5/opengl-ui/src/tv/update_sheet.cpp` | Interface du panneau de mise à jour (`ApazPlayer` / `apazplayer.com`). |
| `ApazPlayer-PS5/opengl-ui/src/tv/translations*.inc` | Traductions des 38 clés de `update_sheet.cpp` dans les 14 langues (`en`, `fr`, `es`, `de`, `it`, `pt`, `nl`, `ar`, `he`, `ja`, `zh`, `ru`, `pl`, `tr`). |
| `ApazPlayer/site/api/latest.js` | Endpoint `https://apazplayer.com/api/latest` qui expose `version`, `zip`, `sha256` et `size` depuis GitHub Releases. |

---

## 3. Checklist obligatoire à chaque future release PS5

1. **Incrémenter la version de façon strictement cohérente** (sinon `updater.cpp` refusera l'installation !) :
   - `ApazPlayer-PS5/sce_sys/param.json` → `"contentVersion": "01.000.XXX"` (format obligatoire `NN.NNN.NNN`, correspondant à `1.0.XXX`).
   - `ApazPlayer-PS5/opengl-ui/ps5/src/tv_license.cpp` → `kAppVersion = "1.0.XXX"` et `kUserAgent = "ApazPlayer/1.0.XXX PS5"`.
   - `ApazPlayer-PS5/README.md` → version actuelle + ligne dans le tableau *Dernières versions*.
   - `GEMINI.md` → mettre à jour la dernière release PS5.
2. **Compiler et vérifier** :
   - Lancer `.\apaz\build.ps1 native` depuis `ApazPlayer-PS5/`.
   - Vérifier que la sortie se termine par :
     - `integrity: valid` pour `eboot.bin` et `libc.prx`,
     - `Helpers packaged: lapy.elf (PPSA88127), self-updater.elf`,
     - `ApazPlayer PS5 package identity, files and helper checksum verified`.
   - Copier `~/apazplayer-ps5-build/dist/PPSA88127.zip` vers `ApazPlayer-PS5-1.0.XXX-PPSA88127.zip`.
3. **Publier sur GitHub Releases** (`apazplayertv/apazplayer-ps5`) :
   - Le tag doit être **`v1.0.XXX`** (sans `draft`, sans `prerelease`).
   - **Nom d'asset obligatoire** : `ApazPlayer-PS5-1.0.XXX-PPSA88127.zip` (regex de `latest.js` : `/^ApazPlayer-PS5-.*\.zip$/i`, hors `sources`).
4. **Vérifier l'API en direct** (ne jamais sauter cette étape) :
   ```powershell
   (Invoke-RestMethod "https://apazplayer.com/api/latest" -Headers @{ "Cache-Control" = "no-cache" }).ps5 | ConvertTo-Json
   ```
   - `version` doit être `"1.0.XXX"`,
   - `sha256` (64 hex minuscules) et `size` (entier > 0) **doivent correspondre exactement** au fichier local (`Get-FileHash -Algorithm SHA256` et `(Get-Item ...).Length`).

---

## 4. Pièges à ne JAMAIS répéter

1. **Ne jamais revenir au check `/mnt/sandbox/PPSA88127_000` seul** : sur PS5, le dossier sandbox peut rester présent après fermeture de l'app — c'est pour ça que `title_running()` restait bloqué à `1` pendant 120 s avant le fix `kill(pid, 0)`.
2. **Cohérence stricte `contentVersion` ↔ tag GitHub** : `updater.cpp` rejette la mise à jour si `sce_sys/param.json` dans le ZIP ne vaut pas exactement `01.000.XXX`. Pour une version `1.2.3`, `contentVersion` doit valoir `01.002.003`.
3. **Ne jamais modifier le texte d'une clé `tr("...")`** dans `update_sheet.cpp` sans mettre à jour les 7 fichiers `translations*.inc` (`translations.inc`, `translations_rtl.inc`, `translations_ja.inc`, `translations_zh.inc`, `translations_ru.inc`, `translations_pl.inc`, `translations_tr.inc`) — sinon l'UI retombe en anglais.
4. **URL de téléchargement** : `self_update_url_allowed()` n'autorise que `https://github.com/` (et la redirection `https://release-assets.githubusercontent.com/`). Ne jamais héberger le ZIP ailleurs sans adapter cette whitelist.
5. **Toujours supprimer `dev/` avant un test "client réel"** : si `/data/homebrew/PPSA88127/dev/update-offer.txt` existe, il remplace la réponse de `https://apazplayer.com/api/latest`.

---

## 5. Diagnostic & test local sans impacter les clients

- **Fichier de log principal sur PS5** : `/data/apazplayer-update.log`.
  - Lignes attendues pour une mise à jour réussie :
    - `helper started`
    - `installed folder (ShadowMountPlus): /data/homebrew/PPSA88127`
    - `update PPSA88127 01.000.074 -> 01.000.075 in /data/homebrew/PPSA88127`
    - `tracking app pid=<PID>`
    - `app closed after <N> ms; settling and swapping /data/homebrew/PPSA88127`
    - `updated PPSA88127 to 01.000.075`
    - `relaunch PPSA88127 rc=0x0`
    - `helper exit rc=0`
- **Pour tester une nouvelle version avant publication publique** :
  1. Publier une **prerelease** GitHub temporaire (`latest.js` ignore `prerelease: true`).
  2. Déposer `/data/homebrew/PPSA88127/dev/update-offer.txt` (5 lignes : `contentVersion`, `version`, `url`, `sha256`, `size`).
  3. Supprimer la prerelease et le dossier `dev/` une fois validé.
