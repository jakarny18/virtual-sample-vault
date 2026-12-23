# VirtualSampleVault

Bibliothèque de samples virtuelle : plugin **VST3** (instrument) et application **Standalone** pour Windows. JUCE 8, C++17. Conçue pour des centaines de milliers de fichiers.

## Lecture seule

Les fichiers audio sont uniquement ouverts en lecture, par une seule fonction (`openReadOnly`). Le plugin n'écrit que dans `%APPDATA%\VirtualSampleVault` :

| Fichier | Contenu |
|---|---|
| `library.json` | Dossiers suivis, favoris, catégories et tags. Petit et lisible : c'est **lui** qu'il faut sauvegarder. |
| `index.bin` | Cache des infos de fichiers. Peut être effacé : il se reconstruit. |
| `library.json.bak` | Copie de secours si le JSON était illisible. |

Le glisser-déposer interdit le déplacement (`canMoveFiles = false`) : la cible ne peut que copier ou référencer le fichier. Les fichiers « en ligne seulement » (OneDrive, Dropbox) ne sont pas ouverts, car cela les téléchargerait ; ils comptent comme illisibles.

## Compiler

### Avec GitHub Actions

Pousse le projet dans un dépôt : `.github/workflows/build.yml` compile, teste, puis fournit l'archive **VirtualSampleVault-Windows** dans l'onglet *Actions*.

### Sur ton PC

Il faut Visual Studio 2022 (« Développement Desktop en C++ »), CMake 3.22+ et Git. JUCE se télécharge tout seul.

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

Résultat dans `build\VirtualSampleVault_artefacts\Release\` (`VST3` et `Standalone`).

## Installer

Copie le dossier `VirtualSampleVault.vst3` entier dans `C:\Program Files\Common Files\VST3`, puis relance l'analyse des plugins dans Live. Il apparaît parmi les **instruments** : place-le sur une piste MIDI.

Le glisser vers Live échoue si Live est lancé en administrateur et pas l'autre application (ou l'inverse) : c'est un blocage de Windows.

## Utilisation

| Action | Effet |
|---|---|
| Clic, Haut / Bas, Entrée | Pré-écoute |
| Clic dans la forme d'onde | Aller à cet endroit |
| Échap ou Stop | Arrêt |
| F, ou clic sur l'étoile | Favori |
| Ctrl+F | Recherche (nom, dossier, tag, catégorie, tonalité ; accents ignorés) |
| Clic sur la catégorie | Change la catégorie |
| Clic droit | Favori, catégorie, tags, Explorateur (aussi sur plusieurs samples) |
| Glisser des lignes ou la forme d'onde hors de la fenêtre | Envoie les samples vers Live |
| Déposer un dossier sur la fenêtre | L'ajoute à la bibliothèque |

**Tempo projet** cale les boucles dont le BPM est connu sur le tempo et la position de Live. La vitesse change, donc la hauteur aussi (pas de time-stretch). Demi-tempo et double tempo sont gérés.

## Le scan

1. **Inventaire** : la liste des fichiers. Dès qu'il est fini, tout est visible, cherchable et écoutable.
2. **Analyse** : durée, fréquence, BPM et tonalité, en parallèle et en priorité basse. Interrompue, elle reprend au lancement suivant.

Un rescan ne rouvre que les fichiers nouveaux ou modifiés.

## À savoir

- Favoris, catégories et tags sont liés au **chemin** du fichier. Si tu déplaces ou renommes toi-même un sample, il redevient « nouveau ».
- Un dossier indisponible (disque débranché) garde son index au rescan.
- Le BPM vient du nom du fichier, sinon des métadonnées ACID / Apple Loops quand elles collent à la durée. Il n'est pas mesuré dans le son.
- Dès que la plage de BPM est réduite, les samples sans BPM connu sont masqués.
- La pré-écoute charge au maximum les 3 premières minutes d'un fichier.

## Licences

JUCE est sous double licence AGPLv3 / commerciale : à vérifier avant de distribuer le plugin. La police est dérivée de Roboto (SIL Open Font License, voir `Assets/OFL.txt`).

## Code

| Fichier | Rôle |
|---|---|
| `Catalog` | Liste compacte des fichiers et cache `index.bin` |
| `Library` | Scan, `library.json`, favoris et tags |
| `SampleView` | Tri et recherche |
| `NameParser` | BPM, tonalité et catégorie d'après le nom |
| `PreviewEngine` | Décodage en arrière-plan, lecture, calage sur le projet |
| `SampleTable`, `PreviewBar`, `FilterPanel`, `PluginEditor`, `Theme` | Interface |
| `Tests/Main.cpp` | Tests (`-DVSV_BUILD_TESTS=ON`) ; `--stress=300000` mesure une très grosse bibliothèque |
