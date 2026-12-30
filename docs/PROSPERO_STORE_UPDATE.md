# Procédure de mise à jour — ApazPlayer PS5 & Prospero Store (`PPSA88127`)

Ce document résume les étapes exactes pour publier une nouvelle version d'**ApazPlayer PS5** sur GitHub, `apazplayer.com` et **Prospero Store**.

## 1. Incrémenter la version

Remplacer `<OLD>` par `<NEW>` (ex. `1.0.34` → `1.0.35`, et `01.000.034` → `01.000.035`) dans :
- `sce_sys/param.json` : champ `"contentVersion"` (format `01.000.XXX`)
- `opengl-ui/ps5/src/tv_license.cpp` : `kAppVersion` et `kUserAgent`
- `README.md` : version actuelle (`v<NEW>` / `01.000.XXX`) et tableau *Dernières versions* (affiché directement sur la page GitHub)

## 2. Compiler et vérifier le package PS5 natif

Depuis Windows (WSL Ubuntu requis) :

```powershell
cd "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5"
.\apaz\build.ps1 native
```

L’archive compilée est produite dans WSL sous `/home/jo/apazplayer-ps5-build/dist/PPSA88127.zip`.

Copier l’archive à la racine du projet avec le nom attendu par le site et le catalogue :

```powershell
wsl -d Ubuntu -- cp /home/jo/apazplayer-ps5-build/dist/PPSA88127.zip "/mnt/c/Users/jorda/Desktop/STZ Player/ApazPlayer-PS5-<NEW>-PPSA88127.zip"
```

## 3. Pousser le code et créer la Release GitHub (`apazplayertv/apazplayer-ps5`)

```powershell
git -C "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5" add -A
git -C "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5" commit -m "v<NEW>: <résumé concis>"
git -C "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5" tag -a v<NEW> -m "ApazPlayer PS5 <NEW> (PPSA88127)"
git -C "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5" push origin HEAD --tags

gh release create v<NEW> "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5-<NEW>-PPSA88127.zip" `
  -R apazplayertv/apazplayer-ps5 `
  --title "ApazPlayer PS5 <NEW> (PPSA88127)" `
  --notes "<notes en anglais, discrètes et orientées utilisateur>" `
  --latest
```

> **Note :** Rester discret et orienté utilisateur dans les notes (pas de détails internes, serveurs, sécurité ou API). Toujours mentionner les firmwares PS5 supportés (ex. `FW 4.xx–14.42`).

## 4. Mettre à jour le site (`apazplayer.com`)

`https://apazplayer.com/api/latest` détecte automatiquement la dernière Release GitHub.
Mettre à jour les fallbacks / textes si nécessaire dans `ApazPlayer/site/` :
- `api/latest.js` (`FALLBACK.ps5.version` et `FALLBACK.ps5.zip`)
- `ps5.html` et `index.html` (si la liste des firmwares supportés change)

Pousser vers `apazplayertv/apazplayer-site`, puis vérifier :

```powershell
Invoke-RestMethod "https://apazplayer.com/api/latest" | ConvertTo-Json -Depth 4
```

## 5. Mettre à jour Prospero Store (`darkxex/ps5-homebrew-catalog`)

Prospero Store est mis à jour via une **Pull Request** sur `darkxex/ps5-homebrew-catalog` (depuis le fork `apazplayertv/ps5-homebrew-catalog`) modifiant `apps/PPSA88127.json`.

> [!CAUTION]
> **NE JAMAIS modifier `name` ni `description` lors d'une mise à jour Prospero Store !**
> Garder exactement :
> - `name`: `"ApazPlayer"`
> - `description`: `"Fast native 4K 60fps IPTV player (M3U/Xtream) for PS5 (FW 4.xx–14.42) — 2-panel Movies/Series & Live-TV browsing, unified search, 13 languages, 8 themes, EPG & 1-scan QR setup."`

```powershell
$ver = "<NEW>" # ex: 1.0.35
$zip = "C:\Users\jorda\Desktop\STZ Player\ApazPlayer-PS5-$ver-PPSA88127.zip"
$sha = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()

$tmp = Join-Path $env:TEMP "ps5-catalog-update-$ver"
if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
gh repo clone apazplayertv/ps5-homebrew-catalog $tmp -- --depth 1
Set-Location $tmp
git remote add upstream https://github.com/darkxex/ps5-homebrew-catalog.git
git fetch upstream main --depth 1
git checkout -B "update-ppsa88127-$ver" upstream/main

$jsonPath = Join-Path $tmp "apps\PPSA88127.json"
$obj = [ordered]@{
  titleid      = "PPSA88127"
  name         = "ApazPlayer"
  kind         = "app"
  category     = "video"
  description  = "Fast native 4K 60fps IPTV player (M3U/Xtream) for PS5 (FW 4.xx–14.42) $([char]0x2014) 2-panel Movies/Series & Live-TV browsing, unified search, 13 languages, 8 themes, EPG & 1-scan QR setup."
  license      = "GPL-3.0"
  author       = "ApazPlayer"
  version      = $ver
  source_repo  = "https://github.com/apazplayertv/apazplayer-ps5"
  artifact_url = "https://github.com/apazplayertv/apazplayer-ps5/releases/download/v$ver/ApazPlayer-PS5-$ver-PPSA88127.zip"
  sha256       = $sha
  icon_url     = "https://raw.githubusercontent.com/apazplayertv/apazplayer-ps5/v$ver/sce_sys/icon0.png"
}
$json = ($obj | ConvertTo-Json -Depth 4) + "`n"
[System.IO.File]::WriteAllText($jsonPath, $json, [System.Text.UTF8Encoding]::new($false))

git add apps/PPSA88127.json
git commit -m "Update ApazPlayer (PPSA88127) to $ver"
git push origin "update-ppsa88127-$ver" --force

# Attendre que GitHub CDN propage icon0.png (sinon le bot échoue en HTTP 503)
$iconUrl = "https://raw.githubusercontent.com/apazplayertv/apazplayer-ps5/v$ver/sce_sys/icon0.png"
for ($i = 0; $i -lt 10; $i++) {
  try {
    $code = (Invoke-WebRequest -Uri $iconUrl -Method Head -UseBasicParsing).StatusCode
    if ($code -eq 200) { break }
  } catch {}
  Start-Sleep -Seconds 5
}

gh pr create -R darkxex/ps5-homebrew-catalog `
  --head "apazplayertv:update-ppsa88127-$ver" `
  --base main `
  --title "Update ApazPlayer (PPSA88127) to $ver" `
  --body "Updates **ApazPlayer** (``PPSA88127``) to **v$ver**.`n`n### What's new`n- <point 1>`n- <point 2>`n`n**Artifact:** https://github.com/apazplayertv/apazplayer-ps5/releases/download/v$ver/ApazPlayer-PS5-$ver-PPSA88127.zip`n**SHA-256:** ``$sha``"
```

> **Astuce :** Vérifier que le compte `gh` actif est bien `apazplayertv` (`gh auth status`) avant de lancer la création de release ou de PR.
