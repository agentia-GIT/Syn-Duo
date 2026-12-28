# Procédure de publication d'une nouvelle version

Règle permanente : **chaque version est livrée en `.exe` ET en sources, et synchronisée sur GitHub** (dépôt `agentia-GIT/Syn-Duo`, branche `main`). Les applications installées lisent `version.json` sur cette branche pour se mettre à jour.

## 1. Modifier le code
Éditer `src/main.c` (voir [02-ARCHITECTURE.md](02-ARCHITECTURE.md)). Compiler pour essayer : `src\build.cmd` (Windows) ou `sh src/build.sh`. Aucun avertissement ne doit apparaître.

## 2. Publier : un seul script
```
tools/release.sh 1.3.0 "Notes de version courtes"
```
Le script :
1. archive l'ancien exe dans `archive/release/SyncDuo_v<ancienne version>.exe` ;
2. met à jour `APP_VERSION` (`src/main.c`) et les numéros de version (`src/app.rc`) ;
3. compile `release/SyncDuo.exe` ;
4. calcule le **SHA-256** et réécrit `version.json`.

Ensuite : mettre à jour `CHANGELOG.md`, `README.md` et la documentation concernée, puis :
```
git add -A
git commit -m "v1.3.0 : ..."
git push origin main
```

## 3. Vérifier
- `https://raw.githubusercontent.com/agentia-GIT/Syn-Duo/main/version.json` affiche la nouvelle version (le cache de GitHub peut retarder de ~5 minutes).
- `https://raw.githubusercontent.com/agentia-GIT/Syn-Duo/main/release/SyncDuo.exe` répond en 200 et son SHA-256 est celui de `version.json` :
  ```
  curl -sL https://raw.githubusercontent.com/agentia-GIT/Syn-Duo/main/release/SyncDuo.exe | sha256sum
  ```
- Sur un poste avec l'ancienne version : bouton *Rechercher une mise à jour* → la nouvelle version est proposée.

## 4. Contraintes à respecter
- **Ne jamais renommer ni déplacer** `release/SyncDuo.exe` et `version.json` : les versions installées les lisent à ces emplacements.
- `version.json` et l'exe doivent être **commités ensemble** : un SHA-256 incohérent bloque la mise à jour (le fichier est refusé).
- Ne jamais supprimer un ancien exe du dépôt (archivage dans `archive/release/`).
- Numérotation `x.y.z` (SemVer simple) : la comparaison est numérique, `1.10.0` > `1.9.0`.
- L'exe n'est pas signé numériquement : Windows SmartScreen peut afficher un avertissement au premier lancement (voir [04-DEPANNAGE.md](04-DEPANNAGE.md)).
- Les versions antérieures à 1.2 n'ont pas de mise à jour en ligne : elles doivent être remplacées une fois à la main par la 1.2 ou plus.

## 5. Lier le dossier local au dépôt (une seule fois)
Dans le dossier du projet (`C:\Claude\SyncDuo - Dossier windows`) :
```
git init -b main
git remote add origin https://github.com/agentia-GIT/Syn-Duo.git
git fetch origin
git reset origin/main
git status
```
`git reset` (mixte) aligne l'index sur `origin/main` sans toucher aux fichiers ; `git status` doit être propre. Les dossiers `Application Windows/` et l'ancien `SyncDuo_source.zip` sont ignorés par `.gitignore`.

Alternative : `git clone https://github.com/agentia-GIT/Syn-Duo.git`.

## 6. Copie de travail
L'application utilisée au quotidien peut rester dans `Application Windows\SyncDuo.exe` : elle se met à jour toute seule depuis ce dépôt.
