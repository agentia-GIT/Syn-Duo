# Historique des versions

## 1.3.0 — 2026-12-28
- **Bouton engrenage** (⚙ v1.3.0) dans la barre d'outils, à la place du bouton « Rechercher une mise à jour » : il affiche toujours la **version installée**, et une pastille `▲ x.y.z` quand une nouvelle version existe.
- Menu de l'engrenage : version, **Mettre à jour maintenant** (ou *Rechercher une mise à jour*), case **Vérifier au démarrage** (réglage mémorisé), lien vers la page GitHub du projet.

## 1.2.1 — 2026-12-28
- Correctif : le mode `--selftest` (développeur) n'écrase plus les réglages mémorisés à la fermeture.
- Première version publiée après la mise en place de la mise à jour en ligne : permet de tester la mise à jour depuis la 1.2.0.

## 1.2.0 — 2026-12-28
**Ajouts**
- **Mise à jour en ligne** : bouton *Rechercher une mise à jour* et vérification automatique au démarrage (désactivable). Lit `version.json` sur la branche `main` du dépôt GitHub, télécharge `release/SyncDuo.exe`, **refuse le fichier si son SHA-256 diffère**, remplace l'exe (l'ancien devient `.old`, supprimé au lancement suivant) et propose de redémarrer. Rien n'est installé sans confirmation.
- **Annuler le dernier renommage** (fenêtre de renommage en lot) : journal du dernier lot, restauration des noms sans jamais écraser un fichier existant.
- **Mémorisation des réglages** (`%APPDATA%\SyncDuo\SyncDuo.ini`) : Source A, Source B, options du renommage (sous-dossiers, extension, casse).
- **Ctrl+A** dans les listes de différences : tout sélectionner.
- Numéro de version affiché dans le titre de la fenêtre.

**Projet**
- Dépôt Git propre : `src/`, `release/`, `docs/`, `prompts/`, `archive/`, `tools/`.
- `tools/release.sh` : compilation, archivage de la version précédente et génération de `version.json` (SHA-256).
- Documentation complète et prompts du projet.

## 1.1.0 — 2026-12-06
- **Renommage en lot** : fenêtre avec aperçu en direct (ancien nom → nouveau nom, état), remplacement ou suppression d'un motif, portée Source A / B / les deux, sous-dossiers, respect de la casse, extension protégée par défaut, détection des conflits (nom existant, doublons, nom invalide ou vide), confirmation avant action, jamais d'écrasement.
- Accès par le bouton *Renommer en lot...*, la touche **F2** et le clic droit sur une ligne (renommage des lignes sélectionnées).
- Après un renommage, l'analyse est relancée automatiquement.

## 1.0.0
- Version initiale : synchronisation bidirectionnelle manuelle de deux dossiers ou lecteurs, arborescences de type Explorateur, glisser-déposer, listes de différences avec cases à cocher et sens par fichier, export CSV, copie avec progression et annulation, chemins longs (`\\?\`), DPI par écran.
