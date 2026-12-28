# SyncDuo (v1.3.0)

Synchronisation **bidirectionnelle manuelle** de deux dossiers ou lecteurs, avec **renommage de fichiers en lot** et **mise à jour en ligne**.
Programme Windows natif (Win32 / C) : un seul `.exe`, aucune installation, aucune dépendance.

- Application : [`release/SyncDuo.exe`](release/SyncDuo.exe)
- Dépôt : https://github.com/agentia-GIT/Syn-Duo (branche `main`)
- Documentation : dossier [`docs/`](docs/) · historique : [`CHANGELOG.md`](CHANGELOG.md)

## Démarrage rapide
1. Copier `SyncDuo.exe` dans un dossier **modifiable** (ex. `C:\AppsMich\SyncDuo\`, pour que la mise à jour en ligne puisse le remplacer).
2. Le lancer, choisir **Source A** et **Source B** (bouton *Parcourir*, saisie, ou glisser-déposer de dossiers / lecteurs dans la fenêtre).
3. Cliquer sur **Analyser** : les différences s'affichent dans deux listes (A et B), avec une action proposée pour chaque fichier.
4. Ajuster (cases à cocher, double-clic ou clic droit pour changer le sens `A → B`, `B → A` ou *Ignorer*), puis **Synchroniser la sélection**.

## Fonctions
- **Comparaison** par chemin relatif, taille et date de modification (tolérance 2 s). Fichiers absents d'un côté, plus récents, plus anciens, même date mais différents.
- **Rien n'est copié sans votre accord** : sélection ligne par ligne, résumé (nombre, poids), confirmation avant écrasement, conflit de sens opposés refusé, bouton *Annuler* pendant la copie.
- **Renommage en lot** (`Renommer en lot...`, `F2`, clic droit) : remplace ou supprime un motif dans le nom de plusieurs fichiers d'un coup, aperçu en direct, détection des conflits, jamais d'écrasement. Exemple : retirer `-768` de `monfichier01-768.txt`, `monfichier02-768.txt`, etc.
- **Annuler le dernier renommage** : chaque fichier retrouve son nom d'avant.
- **Rapport CSV** des différences.
- **Mise à jour en ligne** depuis ce dépôt (vérification SHA-256, installation sur demande), via le **bouton engrenage ⚙** qui affiche la version : menu *Mettre à jour maintenant*, *Vérifier au démarrage*, page GitHub.
- **Mémorisation** des deux sources et des options de renommage.

## Arborescence du dépôt
| Chemin | Contenu |
|---|---|
| `release/SyncDuo.exe` | version courante compilée (**chemin lu par la mise à jour en ligne : ne pas renommer**) |
| `version.json` | dernière version publiée : numéro, chemin, SHA-256, notes (**lu par l'application : ne pas déplacer**) |
| `src/` | sources : `main.c`, `app.rc`, `app.manifest`, `app.ico`, `build.sh`, `build.cmd` |
| `tools/release.sh` | compile, archive la version précédente, met à jour `version.json` |
| `docs/` | guide utilisateur, architecture, publication, dépannage |
| `prompts/` | instructions du Project Claude et prompt de reprise du projet |
| `archive/release/` | anciennes versions de l'exe (jamais supprimées) |
| `CHANGELOG.md` | historique des versions |

## Compiler
Prérequis : Python et zig (`pip install ziglang`).
```
src\build.cmd          (Windows)      ou      sh src/build.sh      (Linux / macOS)
```
Pour **publier** une version : voir [docs/03-PUBLICATION.md](docs/03-PUBLICATION.md).

## Prérequis d'exécution
Windows 10 ou 11 (64 bits). Accès Internet uniquement pour la mise à jour en ligne.
