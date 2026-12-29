# Guide utilisateur — SyncDuo 1.5

## 1. Principe
SyncDuo compare deux sources (dossiers ou lecteurs) **sans rien modifier**, vous montre les différences, et ne copie que ce que vous avez coché. Chaque fichier a un **sens** : `A → B`, `B → A` ou *Ignorer*.

## 2. Choisir les sources
- Bouton **Parcourir...** (boîte de dialogue de l'Explorateur), ou saisie / collage du chemin.
- **Glisser-déposer** : un dossier déposé sur la moitié gauche devient la Source A, sur la moitié droite la Source B ; deux dossiers déposés d'un coup remplissent A puis B. Un fichier déposé donne son dossier.
- Les arborescences (type Explorateur) permettent de parcourir les sous-dossiers.
- Les deux sources sont mémorisées pour le prochain lancement.
- Refus : sources identiques, ou une source contenue dans l'autre.

## 3. Analyser
Le bouton **Analyser** parcourt les deux sources (progression dans la barre d'état) et compare chaque fichier par **chemin relatif**, **taille** et **date de modification** (tolérance de 2 secondes). Le contenu n'est pas lu.

| État | Signification | Action proposée (cochée) |
|---|---|---|
| Absent B | existe en A seulement | A → B (cochée) |
| Absent A | existe en B seulement | B → A (cochée) |
| Différent - Plus récent / Plus ancien | même chemin, contenu différent, dates distinctes | de la version la plus récente vers l'autre (**non cochée**) |
| Différent - même date | taille différente, même date | *Ignorer* (non cochée) : à vous de choisir le sens |

Colonnes : Nom, Format, Créé le, Poids, État, Action. Clic sur un en-tête = tri (ordre naturel : `fichier2` avant `fichier10`).
Sont ignorés : `$RECYCLE.BIN` et `System Volume Information` à la racine, ainsi que les liens/jonctions (points d'analyse).

## 4. Choisir quoi synchroniser
- **Case** de chaque ligne ; boutons *Tout cocher* / *Tout décocher* par source.
- **Double-clic** sur une ligne : fait défiler `A → B`, `B → A`, *Ignorer*.
- **Clic droit** : choisir l'action pour toute la sélection, cocher / décocher la sélection, **Renommer la sélection**.
- **Ctrl+A** : sélectionne toutes les lignes de la liste.
- Le résumé en bas indique le nombre d'opérations et le poids à copier. Si une même paire est cochée dans **deux sens opposés**, un avertissement rouge apparaît et la synchronisation est refusée.

## 5. Synchroniser
**Synchroniser la sélection** → confirmation (nombre, poids, et nombre de fichiers existants qui seront **écrasés**). Pendant la copie, le même bouton devient **Annuler**. La copie conserve les dates ; les dossiers manquants sont créés ; les attributs lecture seule / caché / système du fichier remplacé sont levés. Les erreurs sont listées à la fin. L'analyse est ensuite relancée.

## 6. Exporter le rapport
**Exporter le rapport** : fichier CSV (séparateur `;`, UTF-8 avec BOM, ouvrable dans Excel) avec source, nom, format, date, poids, état, action, case cochée.

## 7. Renommer des fichiers en lot
Ouvrir : bouton **Renommer en lot...**, ou sélectionner des lignes puis **F2** / clic droit → *Renommer la sélection...*.

1. **Portée** : Source A, Source B ou *Sources A et B* (avec ou sans sous-dossiers), ou *Uniquement les lignes sélectionnées dans les listes*.
2. **Rechercher** : le texte à remplacer. **Remplacer par** : le nouveau texte (**vide = supprimer**).
3. Options : *Respecter la casse* ; *Ne pas toucher à l'extension* (cochée par défaut : `.txt`, `.mp4`... restent intactes).
4. L'**aperçu** se met à jour à chaque frappe : Source, Dossier, Nom actuel, Nouveau nom, État. Rien n'est modifié tant que vous n'avez pas cliqué sur **Renommer** puis confirmé.

**Exemple** : Rechercher `-768`, Remplacer par (vide) → `monfichier01-768.txt` devient `monfichier01.txt`, `monfichier02-768.txr` devient `monfichier02.txr`, dans tout le dossier d'un coup.

**Un seul fichier précis** : sélectionnez sa ligne, `F2` : son nom (sans extension) est pré-rempli, modifiez « Remplacer par ».

**Règles de sécurité**
- Un fichier n'est **jamais écrasé** : si le nouveau nom existe déjà, ou si deux fichiers d'un même dossier recevraient le même nom, les lignes sont marquées *Conflit* (rouge) et ignorées.
- *Nom invalide* : caractères interdits (`\ / : * ? " < > |`), nom se terminant par un point ou un espace, plus de 255 caractères. *Nom vide* : le motif retiré ne laisse rien.
- Seuls les **noms de fichiers** sont modifiés, jamais les noms de dossiers.
- Les espaces laissés en début / fin de nom sont retirés (`clip 768 .avi` → `clip.avi`).
- Pour garder deux sources cohérentes, renommez **les deux** (*Sources A et B*) : sinon la synchronisation suivante verra des fichiers « nouveaux » d'un côté et « absents » de l'autre.
- En mode *lignes sélectionnées*, seuls les fichiers qui **diffèrent** entre A et B sont dans les listes ; pour renommer des fichiers identiques, utilisez la portée Source A / B.

**Annuler le dernier renommage** : bouton en bas à gauche de la fenêtre. Restaure le dernier lot (un seul lot est conservé). Les fichiers déjà déplacés, supprimés ou dont l'ancien nom est repris sont ignorés et signalés.

## 7 bis. PDF du contenu de la Source A
Le bouton **imprimante** (à droite de l'engrenage) crée un document PDF A4 du contenu de la **Source A** (pas besoin d'avoir lancé l'analyse).
1. Choisir la Source A, cliquer sur l'imprimante, indiquer où enregistrer le PDF.
2. SyncDuo lit la source (la barre d'état affiche le nombre de fichiers ; `Échap` annule), puis ouvre le PDF.

Contenu : titre, **nom du dossier racine** (pas le chemin complet), **nombre de dossiers / de fichiers / taille totale** et date, puis chaque **dossier et sous-dossier** (ordre naturel, parent avant ses sous-dossiers) avec ses **fichiers triés par nom** et leur **taille**. Un bandeau par dossier rappelle le chemin complet, le nombre de fichiers et leur poids total. Pied de page : `Page n / N`.
**Naviguer et rechercher dans le PDF**
- **Signets** : le panneau de signets du lecteur s'ouvre à gauche ; un signet par dossier, rangés en arborescence avec le nombre de fichiers. Chaque dossier se **déplie** (flèche) pour montrer ses sous-dossiers puis **ses fichiers avec leur taille** ; un clic saute à la ligne correspondante.
- **Index cliquable** : dès 4 dossiers, la page 1 contient l'index de tous les dossiers avec leur page ; cliquer une ligne mène au dossier.
- **Recherche** : `Ctrl+F` dans le lecteur retrouve un nom de fichier ou de dossier (le texte est réel, pas une image).

Tous les dossiers de l'Explorateur y figurent, **y compris les dossiers vides, ceux qui ne contiennent que des sous-dossiers, et les disques ou dossiers montés par jonction / lien symbolique** (suivis pour le PDF uniquement ; l'analyse A/B les ignore toujours).

Remarques : les noms en caractères non latins s'affichent avec des `?` ; un nom trop long est coupé par « ... ». Pour garder le PDF, enregistrez-le hors de la source (sinon il apparaîtra dans la liste à la prochaine impression).

## 8. Mise à jour en ligne
- Le bouton **⚙ vX.Y.Z** de la barre d'outils affiche la version installée. Au démarrage, SyncDuo vérifie discrètement s'il existe une version plus récente (désactivable) : si oui, le bouton affiche `▲ x.y.z` et la barre d'état l'indique.
- Cliquer sur l'engrenage ouvre un menu : **Mettre à jour maintenant** (ou *Rechercher une mise à jour* s'il n'y a rien de nouveau), **Vérifier au démarrage** (case à cocher) et **Page du projet (GitHub)**.
- L'installation demande toujours confirmation, affiche les notes de version, **vérifie l'empreinte SHA-256**, remplace l'exe puis propose de **redémarrer**. L'ancienne version est conservée sous `SyncDuo.exe.old` jusqu'au lancement suivant.
- Source : `https://raw.githubusercontent.com/agentia-GIT/Syn-Duo/main/version.json`.
- Le dossier de `SyncDuo.exe` doit être modifiable (pas `C:\Program Files`).

## 9. Fichiers et réglages
Dossier `%APPDATA%\SyncDuo\` :

| Fichier | Rôle |
|---|---|
| `SyncDuo.ini` | `SourceA`, `SourceB`, `RenSub`, `RenExt`, `RenCase` (1/0), `AutoUpdate` (mettre `0` pour désactiver la vérification au démarrage) |
| `last_rename.txt` | journal du dernier renommage (pour l'annulation) |
| `version.json` | copie temporaire des informations de mise à jour |

Supprimer ce dossier remet SyncDuo à zéro.

## 10. Raccourcis
| Touche | Action |
|---|---|
| `F2` (dans une liste) | renommer les lignes sélectionnées |
| `Ctrl+A` (dans une liste) | tout sélectionner |
| `Entrée` (champs de chemin) | charger l'arborescence |
| `Échap` | annule l'opération en cours (analyse ou copie) |
