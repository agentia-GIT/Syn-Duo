# Prompt de reprise du projet SyncDuo

À coller au début d'une nouvelle conversation pour reprendre le projet sans rien réexpliquer. Il reflète l'état de la **version 1.3.0** (2026-12-28).

---

Tu reprends le projet **SyncDuo** (Windows, C / Win32). Relis d'abord le dossier du projet (`C:\Claude\SyncDuo - Dossier windows`) et le dépôt https://github.com/agentia-GIT/Syn-Duo (branche `main`) : `version.json`, `CHANGELOG.md`, `docs/`, `src/main.c`. Ne repars pas de mémoire.

## Objet
Application native Windows (un seul `.exe`, aucune installation) qui **synchronise manuellement deux dossiers ou lecteurs** dans les deux sens, **renomme des fichiers en lot** et **se met à jour en ligne**.

## Fonctions livrées (v1.3.0)
- Sources A / B : Parcourir, saisie, glisser-déposer ; arborescences de type Explorateur ; mémorisées entre deux lancements.
- Analyse par chemin relatif + taille + date de modification (tolérance 2 s) ; états *Absent B, Absent A, Différent – plus récent / plus ancien / même date*.
- Listes de différences avec cases à cocher, sens par fichier (`A → B`, `B → A`, *Ignorer*), tri naturel, résumé, conflit de sens opposés refusé, export CSV, copie avec progression et annulation, confirmation avant écrasement, chemins longs, DPI par écran, `Ctrl+A`.
- **Renommage en lot** (bouton, `F2`, clic droit) : remplacer / supprimer un motif dans les noms de fichiers (ex. retirer `-768`), portée A / B / les deux / lignes sélectionnées, sous-dossiers, casse, extension protégée par défaut, aperçu en direct, détection des conflits (existant, doublon, invalide, vide), **jamais d'écrasement**, confirmation, **annulation du dernier lot**.
- **Bouton engrenage ⚙ vX.Y.Z** (menu : version, mise à jour directe, vérification au démarrage, page GitHub) ; pastille `▲` si une version plus récente existe.
- **Mise à jour en ligne** : `version.json` sur `main` (version, `exe`, `sha256_exe`, notes) ; téléchargement de `release/SyncDuo.exe` ; refus si le SHA-256 diffère ; remplacement de l'exe (ancien en `.old`) ; redémarrage proposé ; vérification au démarrage désactivable (`AutoUpdate=0` dans `%APPDATA%\SyncDuo\SyncDuo.ini`).

## Architecture (résumé)
Tout est dans `src/main.c` : utilitaires → réglages INI → analyse (`ScanDir`, `CompareSources`) → listes (ListView à textes à la demande) → arborescence → actions / CSV → **renommage en lot** (fonctions pures `ReplaceAll`, `BuildNewRel`, `ValidFileName` entre `BEGIN/END RENAME-PURE`) → synchronisation (`CopyFileEx`) → interface → mise à jour en ligne → `WndProc` / `OnNotify` / auto-test `--selftest` / `WinMain`. Détails dans `docs/02-ARCHITECTURE.md`.

## Règles
1. Livrer **exe + sources** à chaque évolution avec `tools/release.sh <x.y.z> "<notes>"`, puis mettre à jour `CHANGELOG.md`, `README.md`, les docs, commiter et pousser sur `main`.
2. Ne **jamais** renommer / déplacer `release/SyncDuo.exe` ni `version.json` ; ne jamais supprimer d'ancien exe (`archive/release/`).
3. Aucune opération destructive sans confirmation ; aucun écrasement implicite ; accès disque via `LongPath`.
4. Compilation : `python -m ziglang cc -target x86_64-windows-gnu …` (voir `src/build.sh`), zéro avertissement `-Wall`.
5. L'environnement de dev est Linux : **dire précisément ce qui est testé** (logique pure, compilation) et ce qui doit être essayé sur Windows. Ne jamais affirmer qu'une interface fonctionne sans l'avoir exécutée.
6. Répondre en français, précis, avec les chemins et noms de fonctions.

## Pistes d'évolution (non réalisées)
- Exclusions configurables (`Thumbs.db`, `desktop.ini`, `*.tmp`, dossiers).
- Comparaison optionnelle par empreinte (hash) pour les fichiers de même taille et de dates proches.
- Mode miroir (une source fait foi) et suppression des fichiers absents, avec confirmation renforcée.
- Renommage : ajout de préfixe / suffixe, numérotation, expressions régulières, conservation de plusieurs lots d'annulation.
- Copie : reprise après erreur, vérification après copie, journal de synchronisation.
- Signature numérique de l'exe (SmartScreen).
- Tests Windows automatisés (`--selftest` étendu au renommage et à la mise à jour).

## Première action
Lire `version.json` et `CHANGELOG.md`, résumer l'état du projet en trois lignes, puis me demander ce que je veux faire.
