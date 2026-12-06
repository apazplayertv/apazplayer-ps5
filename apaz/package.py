#!/usr/bin/env python3
# ApazPlayer PS5 - Local test delivery with source and license notices.
# SPDX-License-Identifier: GPL-3.0-or-later
from pathlib import Path
import hashlib
import json
import shutil
import subprocess
import sys
import zipfile

root = Path(__file__).resolve().parent.parent
app = Path(sys.argv[1]).resolve()
delivery = Path(sys.argv[2]).resolve()
subprocess.run([sys.executable, str(root / 'apaz/verify-package.py'), str(app)], check=True)
delivery.mkdir(parents=True, exist_ok=True)
(app / 'licenses').mkdir(exist_ok=True)
shutil.copyfile(root / 'LICENSE', app / 'licenses/ApazPlayer-GPL-3.0.txt')
shutil.copyfile(root / 'THIRD_PARTY_NOTICES.md', app / 'licenses/THIRD_PARTY_NOTICES.md')
shutil.copyfile(root / 'apaz/README.md', app / 'licenses/APAZ-SOURCES.md')
binary = delivery / 'ApazPlayer-PS5-0.3.2-test.zip'
with zipfile.ZipFile(binary, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for file in sorted(app.rglob('*')):
        if file.is_file():
            info = zipfile.ZipInfo(file.relative_to(app.parent).as_posix())
            info.create_system = 3
            executable = file.name == 'eboot.bin' or file.suffix.lower() in ('.elf', '.prx', '.sh')
            info.external_attr = ((0o100755 if executable else 0o100644) << 16)
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, file.read_bytes())

def source_files(repo):
    output = subprocess.check_output(['git', '-C', str(repo), 'ls-files', '-z', '--cached', '--others', '--exclude-standard'])
    return sorted({Path(name.decode('utf-8')) for name in output.split(b'\0') if name})

sources = delivery / 'ApazPlayer-PS5-0.3.2-sources.zip'
kit = root / 'opengl-ui/.deps/ps5-homebrew-ui'
with zipfile.ZipFile(sources, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
    for repo, prefix in ((root, 'ApazPlayer-PS5'), (kit, 'ApazPlayer-PS5/third_party/ps5-homebrew-ui')):
        for relative in source_files(repo):
            file = repo / relative
            if file.is_file():
                z.write(file, prefix + '/' + relative.as_posix())
    # Preserve the precise upstream provenance of the native dependency tree.
    manifest = {
        'upstream': 'https://github.com/ThatGuyKalvin/ProsperoTV',
        'base_commit': '9106a61d37dde08ca7975de6a96510074ce2bea8',
        'kit_commit': subprocess.check_output(['git', '-C', str(kit), 'rev-parse', 'HEAD'], text=True).strip(),
        'title': 'PPSA88127', 'version': '00.003.002',
        'dependencies': 'Pinned download and integrity checks are in the included build scripts; see THIRD_PARTY_NOTICES.md.'
    }
    z.writestr('ApazPlayer-PS5/apaz/SOURCE-MANIFEST.json', json.dumps(manifest, indent=2) + '\n')

guide = '''APAZPLAYER PS5 0.3.2 — INTERFACE MULTILINGUE APAZPLAYER

L'archive ApazPlayer-PS5-0.3.2-test.zip contient le dossier PPSA88127.
Utiliser ce dossier comme pour ProsperoTV, avec votre lanceur homebrew existant.
Conserver le dossier complet : eboot.bin seul ne suffit pas.
Le titre est distinct de PPSA99003 : ne pas remplacer votre installation ProsperoTV.
Ce n'est ni un installateur PKG ni une application publiée sur le PlayStation Store.

Au premier démarrage, ajouter une source personnelle dans Sources (M3U ou Xtream).
Aucun compte ni catalogue IPTV réel n'est fourni. Le PC n'est pas nécessaire pour lire.
Les réglages et favoris sont propres à ApazPlayer. Les mises à jour sont manuelles.

MANETTE
L1 / R1 : rubriques. Croix : choisir/lire. Rond : retour.
Accueil : haut/bas entre les rangées, gauche/droite entre les contenus.
Triangle : rechercher. Options : commandes selon la page, ou menu de lecture.
Films et Séries ont chacun leur rubrique. Carré : favoris. Pavé tactile : fiche.
Les neuf points donnent accès aux catégories réelles de la source.
Paramètres propose cinq thèmes et les réglages avancés du lecteur.
Langue de l’interface : français, anglais, espagnol, portugais, arabe
ou langue du système. Le choix est appliqué au prochain lancement.
La disposition et les commandes sont adaptées de droite à gauche en arabe.

STATUT
Compilation native et tests PC réalisés. Cette compilation reste à valider
sur votre PS5 13.00 : démarrage, source, TV, film, épisode, audio et plein écran.
La version ApazPlayer 0.2 fonctionne sur cette console selon votre retour.
La nouvelle version 0.3 doit encore être vérifiée sur la console.
Pour mettre à jour : quitter ApazPlayer et remplacer son dossier PPSA88127
par le dossier complet de cette archive. Conserver les données /data/apazplayer.

SOURCES
Le code du portage et du kit d'interface est dans l'archive sources jointe.
Les scripts de compilation référencent les dépendances et leurs versions fixées.
Base ProsperoTV : https://github.com/ThatGuyKalvin/ProsperoTV
Licence GPL-3.0-or-later. Voir les notices incluses et apaz/README.md.
'''
(delivery / 'LIRE-MOI.txt').write_text(guide, encoding='utf-8')
records = []
for file in (binary, sources):
    with zipfile.ZipFile(file) as z:
        assert z.testzip() is None, f'Archive damaged: {file.name}'
    records.append(hashlib.sha256(file.read_bytes()).hexdigest() + '  ' + file.name)
(delivery / 'SHA256SUMS.txt').write_text('\n'.join(records) + '\n', encoding='ascii')
print('\n'.join(records))
