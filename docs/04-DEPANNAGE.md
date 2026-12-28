# Dépannage

## Windows SmartScreen / antivirus
`SyncDuo.exe` n'est pas signé numériquement. Au premier lancement : *Informations complémentaires* → *Exécuter quand même*. En cas de blocage par un antivirus, vérifier l'empreinte du fichier (`Get-FileHash .\SyncDuo.exe`) par rapport au champ `sha256_exe` de `version.json` sur GitHub.

## Mise à jour en ligne
| Symptôme | Cause probable | Solution |
|---|---|---|
| « Impossible de lire les informations de version » | pas d'Internet, proxy, pare-feu | autoriser `raw.githubusercontent.com` (HTTPS) ; réessayer |
| « Fichier corrompu … SHA-256 » | téléchargement tronqué, ou cache GitHub pas encore à jour après une publication | patienter ~5 minutes puis réessayer |
| « SyncDuo ne peut pas se remplacer… » | exe dans un dossier protégé (`Program Files`) | déplacer `SyncDuo.exe` dans un dossier modifiable |
| La mise à jour n'est jamais proposée | version locale ≥ version publiée, ou version < 1.2 (pas de mise à jour intégrée) | comparer avec `version.json` ; remplacer à la main une version 1.0 / 1.1 |
| Je ne veux plus la vérification au démarrage | — | `%APPDATA%\SyncDuo\SyncDuo.ini` : `AutoUpdate=0` |
| `SyncDuo.exe.old` reste dans le dossier | l'exe n'a pas encore été relancé | il est supprimé au lancement suivant ; sinon supprimer à la main |

## Renommage en lot
| Symptôme | Cause / solution |
|---|---|
| Lignes en rouge « Conflit : ce nom existe déjà » | un fichier porte déjà le nouveau nom : modifier le motif, ou renommer/déplacer l'autre fichier |
| « Conflit : même nom pour plusieurs fichiers » | le retrait du motif rend deux noms identiques dans un même dossier (ex. `a-1.txt` et `a-2.txt` en retirant `-1`/`-2`) : affiner le motif |
| « Nom vide » | le motif retiré est tout le nom : ne pas utiliser ce motif sur ces fichiers |
| Erreur « Le fichier est utilisé par un autre processus » | fichier ouvert dans un autre programme : le fermer et recommencer |
| Aucun fichier listé | motif absent des noms, **extension protégée** (décocher l'option pour modifier l'extension), mauvaise portée, ou source non définie |
| Bouton *Annuler le dernier renommage* grisé | aucun lot enregistré (un seul lot est conservé, il est effacé après une annulation réussie) |
| Annulation partielle | des fichiers ont été déplacés, supprimés ou leur ancien nom est repris depuis : ils sont ignorés et comptés dans le message |

## Synchronisation
- **Fichier « Différent » alors qu'il semble identique** : seule la date de modification (tolérance 2 s) et la taille sont comparées. Les systèmes de fichiers FAT/exFAT ont une précision de 2 s ; certains NAS décalent les heures (heure d'été).
- **Copie refusée** : fichier ouvert ailleurs, droits insuffisants sur la destination, ou disque plein : le message d'erreur Windows est affiché à la fin avec le chemin.
- **Chemins très longs** : gérés (`\\?\`), mais certains outils Windows ne les affichent pas.
- **Analyse longue** : disques réseau ou très gros dossiers ; `Échap` interrompt l'analyse sans rien modifier.

## Réinitialiser SyncDuo
Fermer l'application et supprimer `%APPDATA%\SyncDuo\` (sources mémorisées, options, journal d'annulation).

## Signaler un problème
Noter : version (titre de la fenêtre), message exact, et si possible le rapport CSV exporté.
