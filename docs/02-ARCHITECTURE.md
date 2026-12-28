# Architecture technique

## Vue d'ensemble
Application **Win32 native en C** (un seul fichier `src/main.c`, ~2 600 lignes), compilée avec **zig cc** (`x86_64-windows-gnu`) en un `.exe` autonome (~180 Ko), sans runtime ni bibliothèque à installer. Interface en `UNICODE` (UTF-16), contrôles communs v6 (manifeste), DPI par écran (PerMonitorV2), chemins longs (`longPathAware` + préfixe `\\?\`).

## Fichiers de `src/`
| Fichier | Rôle |
|---|---|
| `main.c` | tout le code |
| `app.rc` | version (VERSIONINFO), icône, manifeste |
| `app.manifest` | Common Controls 6, DPI, chemins longs, `asInvoker` |
| `app.ico` | icône |
| `build.sh` / `build.cmd` | compilation locale |

## Organisation de `main.c` (dans l'ordre)
1. **Constantes et types** : `APP_VERSION`, `APP_TITLE`, identifiants, `Entry` (fichier scanné), `Row` (ligne affichée), `App g` (état global).
2. **Utilitaires** : `xmalloc`, `JoinPath`, `LongPath` (préfixe `\\?\` / `\\?\UNC\`), `NormalizePath`, `FormatSize`, `FormatDate`, `ExtOf`.
3. **Réglages** (`IniGet/IniSet`) : `%APPDATA%\SyncDuo\SyncDuo.ini`, créé en UTF-16 (BOM) pour conserver les accents.
4. **Analyse** : `ScanDir` (récursif, `FindFirstFileEx`, ignore points d'analyse et dossiers système racine), `CompareSources` (tri puis fusion des deux listes → `Row`, tolérance 2 s).
5. **Opérations** : `ComputeOps` (lignes cochées, détection des conflits de sens), `UpdateSummary`.
6. **Listes** : `ListView` en mode rapport avec textes à la demande (`LVN_GETDISPINFO`), tri (`LvCompare`), cases à cocher (`SyncCheckedFromLists` : l'état affiché fait foi).
7. **Arborescence** : `TreeView` chargée à l'ouverture d'un nœud (`TreePopulate`).
8. **Actions** : changement de sens, menu contextuel, export CSV (`WriteReport`).
9. **Renommage en lot** : voir ci-dessous.
10. **Synchronisation** : `DoSync` (`CopyFileEx` avec rappel de progression et annulation).
11. **Interface** : `Relayout`, `CreateControls`, glisser-déposer (sous-classement des contrôles pour `WM_DROPFILES`).
12. **Réglages et mise à jour en ligne** : `LoadSettings`, `SaveSettings`, `UpdThread`, `InstallUpdate`...
13. **Procédure principale** `WndProc`, `OnNotify`, **auto-test** (`--selftest`), `WinMain`.

## Renommage en lot
Fenêtre modale créée par code (classe `SyncDuoRenameWnd`, pas de ressource de dialogue).
- **Fonctions pures** (sans API Windows, testées à part sous Linux entre les repères `BEGIN/END RENAME-PURE`) : `ReplaceAll` (sensible ou non à la casse), `BuildNewRel` (ne touche que le nom du fichier, jamais les dossiers ; option « extension protégée » ; retrait des espaces de bord), `ValidFileName`.
- `RenScanAll` : candidats = fichiers de la/des source(s) (récursif ou non) **ou** lignes sélectionnées.
- `RenRecompute` : nouveaux noms → doublons dans un même dossier (tri sur `(source, nouveau chemin)`) → existence sur disque → remplit l'aperçu (liste en mode texte à la demande).
- `RenApply` : `MoveFileEx` **sans** `MOVEFILE_REPLACE_EXISTING` (aucun écrasement), journal du lot (`last_rename.txt`, UTF-8, `ancien<TAB>nouveau`).
- `RenUndo` : relit le journal, restaure dans l'ordre inverse, ignore ce qui a changé depuis.
- La touche `Entrée` est volontairement **sans effet** dans la fenêtre : jamais de renommage involontaire.
- En mode « lignes sélectionnées », la fenêtre se ferme après un renommage réussi pour que SyncDuo relance l'analyse (les listes seraient périmées).

## Mise à jour en ligne
```
démarrage ──► thread UpdThread : URLDownloadToFile(version.json?t=…) ──► PostMessage(WM_APP_UPDCHK)
                                                                         │
UI : lecture de %APPDATA%\SyncDuo\version.json ◄─────────────────────────┘
     version distante > APP_VERSION ?  oui → bouton « Mise à jour disponible (x.y.z) »
clic : confirmation → téléchargement release/SyncDuo.exe → <exe>.new
       contrôles : > 100 Ko, signature « MZ », SHA-256 == sha256_exe de version.json
       → renomme l'exe courant en .old, <exe>.new → exe  (retour arrière si échec)
       → proposition de redémarrage (CreateProcess)
au lancement suivant : CleanupOldExe supprime <exe>.old
```
- Seul le **chemin relatif** de `version.json` est accepté (`..`, `://`, `/` initial refusés) : l'URL reste dans le dépôt.
- Le SHA-256 protège contre un téléchargement tronqué ou corrompu ; il ne protège pas contre une compromission du dépôt lui-même.
- API : `URLDownloadToFileW` (urlmon, HTTPS système), CryptoAPI (`advapi32`) pour le SHA-256.

## Bibliothèques liées
`comctl32 comdlg32 shell32 shlwapi ole32 uuid uxtheme user32 gdi32 urlmon advapi32`

## Auto-test développeur
`SyncDuo.exe --selftest <dossierA> <dossierB> <log> [capture.bmp|-] [secondes]` : mode sans confirmation qui exerce l'analyse, la sélection, les conflits, l'export CSV et la synchronisation, puis écrit un journal. Les réglages et la mise à jour en ligne sont désactivés dans ce mode.

## Conventions de code
- C99, `-Wall` sans avertissement. Chaînes UTF-8 dans le source (`-finput-charset=UTF-8`).
- Toute allocation par `xmalloc` / `xrealloc` / `wdup` (arrêt propre en cas d'échec).
- Tout accès disque passe par `LongPath` (chemins > 260 caractères).
- Aucune opération destructive sans confirmation, jamais d'écrasement implicite lors d'un renommage.
