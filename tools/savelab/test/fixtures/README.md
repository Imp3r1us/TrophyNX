# Fixtures des lecteurs gvas / nrbf

- `gvas/` : sauvegardes Unreal Engine réelles (UE 4.23 à 5.3) reprises des tests de la bibliothèque Rust
  [localcc/gvas](https://github.com/localcc/gvas) (licence MIT, voir `gvas/LICENSE`).
  `gvas/ue54_checkpoint.sav` : UE 5.4.1 (nouveaux en-têtes de propriété), `Chap2Checkpoint` de Poppy Playtime Chapter 2
  en fin de chapitre (issue #54).
- `nrbf/` : flux .NET BinaryFormatter produits par `nrbf/Generate.cs` (.NET 8,
  `EnableUnsafeBinaryFormatterSerialization`) : `save0.dat` = début de partie, `save1.dat` = partie avancée,
  plus une chaîne seule (`string.dat`) et une `List<string>` à la racine (`list.dat`).
  `odin.dat` : sauvegarde **synthétique** au format de BALL x PIT (liste de fichiers .NET dont un `byte[]` contient des
  données Odin Serializer), produite par `nrbf/odin_gen.py` (valeurs inventées, décrites en tête du script).

Utilisés par `tools/savelab/test/test_formats.js` et `host/test/test_formats.cpp`, qui vérifient que le Save Lab
et l'app donnent exactement le même arbre.

- `es3/` : sauvegarde Easy Save 3 chiffrée **synthétique** (`SaveFile.es3`, JSON de deux valeurs) avec un mot de passe
  factice (`password.txt`), pour `host/test/test_es3_key.cpp` (recherche du mot de passe par morceaux).

- `botw/` : vraie sauvegarde de Breath of the Wild (`game_data.sav`, début de partie, 1 Ko), pour
  `test_engine.js` (détection du format et liste intégrée). Était dans `host2/saves/`.

- `aes/` : sauvegardes **synthétiques** chiffrées en AES-ECB (`props.sav`, `gvas.sav`) et faux fichiers NSO avec une clé
  factice (`key.txt`), générés par `../make_aes_fixtures.py`, pour `host/test/test_aes_save.cpp` et `test_formats.js`.
