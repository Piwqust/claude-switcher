# Guide d’utilisation

[Accueil](../README.fr.md) · [English](guide.md) · [Русский](guide.ru.md)

## Installation et mise à jour

1. Téléchargez l’exécutable correspondant à votre processeur dans les [versions](https://github.com/Piwqust/claude-switcher/releases). Dans Windows, la rubrique **Paramètres → Système → Informations système** indique le type de système.
2. Lancez le fichier. L’application s’installe dans `%LOCALAPPDATA%\ClaudeProfiles\.switcher` et crée ses raccourcis.
3. Si Windows affiche SmartScreen à cause de l’absence de signature, vous pouvez comparer l’empreinte du fichier au fichier `SHA256SUMS.txt` de la version avec `Get-FileHash .\ClaudeProfileSwitcher-x64.exe -Algorithm SHA256`.

Lorsqu’une nouvelle version est disponible, cliquez sur **Mettre à jour** dans la zone de notification ou dans **Paramètres → À propos**. Windows 10 ou 11 et Claude Desktop sont requis.

## Ouvrir et gérer les comptes

Cliquez sur **Ajouter**, puis connectez-vous dans la nouvelle fenêtre Claude. Chaque compte conserve sa session dans son propre profil. Le point vert sur une carte indique que la fenêtre est déjà ouverte. Un clic sur la carte la ramène au premier plan.

| Action | Raccourci ou menu |
| --- | --- |
| Afficher le sélecteur depuis une autre application | **Ctrl+Alt+C** |
| Ouvrir directement un compte | **Ctrl+Alt+1** à **Ctrl+Alt+9** |
| Sélectionner plusieurs comptes | **Ctrl+clic**, puis **Ouvrir** |
| Renommer un compte | **F2** |
| Redémarrer Claude pour un compte | **Ctrl+R** ou **⋯ → Redémarrer** |
| Supprimer un compte secondaire | **Suppr** ou **⋯ → Supprimer…** |
| Ouvrir les paramètres | **Ctrl+,** |

Le menu **⋯** permet aussi de fermer Claude, de créer un raccourci sur le Bureau ou d’accéder au dossier du profil. La barre des tâches peut afficher un bouton par compte si vous activez cette option expérimentale.

## Copier les conversations Claude Code

1. Ouvrez l’onglet **Code** au moins une fois dans le compte destinataire.
2. Dans Claude Profile Switcher, cliquez sur **⋯** sur la carte du compte source, puis sur **Copier les conversations Code…**.
3. Cochez les conversations et choisissez la destination avec **Copier vers**.
4. Si le compte destinataire est déjà ouvert, redémarrez sa fenêtre Claude. Ouvrez ensuite son onglet **Code** pour reprendre la conversation.

La conversation reste dans le compte source. Les deux copies partagent le même historique. Terminez votre session dans un compte avant de reprendre dans l’autre.

## Choisir un compte Claude Code pour le terminal

Sur la carte du compte voulu, choisissez **⋯ → Utiliser pour Claude Code**. Après vérification, les nouvelles sessions lancées avec la commande `claude` sous le même utilisateur Windows utilisent ce compte. Redémarrez les sessions Code déjà ouvertes pour appliquer le changement.

Laissez le sélecteur ouvert dans la zone de notification pour suivre les renouvellements de connexion Desktop. Pour revenir à votre connexion précédente, cliquez sur **Paramètres → Claude Code → Rétablir la connexion**. Certains réglages explicites, notamment dans WSL ou via `CLAUDE_CONFIG_DIR`, peuvent utiliser des identifiants différents. Le fichier `%USERPROFILE%\.claude\settings.json` peut contenir un jeton d’accès après l’activation de cette option. Gardez-le privé.

## Démarrage, raccourcis et langue

Dans **Paramètres**, choisissez si le sélecteur démarre avec Windows, quels comptes s’ouvrent automatiquement et combien de temps attendre avant de les ouvrir. Pendant le compte à rebours, appuyez sur une touche pour choisir vous-même. Un clic sur l’icône dans la zone de notification affiche les comptes. Un double-clic ouvre la fenêtre principale.

Par défaut, le sélecteur suit la langue de Windows si elle est prise en charge. Vous pouvez choisir **Français**, **English**, **Русский** ou **Système** dans **Paramètres → Langue**. Les préférences de langue déjà enregistrées sont reprises.

## Dépannage

- **La connexion dans le navigateur revient au mauvais compte.** Dans les paramètres Windows, associez le protocole **CLAUDE** à **Claude Profile Switcher**.
- **Claude.exe est introuvable.** Sélectionnez son emplacement lorsque l’application vous le demande, ou lancez le sélecteur avec `--claude-path "<dossier>\Claude.exe"`.
- **Le raccourci global ne répond pas.** Un autre logiciel peut l’utiliser. Choisissez une autre combinaison dans **Paramètres → Accès rapide**.
- **Les quotas n’apparaissent pas.** Les compteurs de 5 heures et 7 jours s’affichent quand Claude a enregistré une mesure récente.
- **Un raccourci pointe vers un compte introuvable.** Recréez le raccourci après avoir renommé ou supprimé le profil. Le journal se trouve dans `%LOCALAPPDATA%\ClaudeProfiles\switcher-error.log`.

Pour les options en ligne de commande et la désinstallation, consultez le [guide d’origine](guide.md).
