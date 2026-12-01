# Claude Profile Switcher — guide rapide en français

Ouvrez plusieurs comptes Claude Desktop sur un même PC Windows. Chaque compte a sa propre fenêtre et conserve sa connexion.

[Guide d’utilisation](docs/guide.fr.md) · [Versions](https://github.com/Piwqust/claude-switcher/releases) · [English](README.md) · [Русский](README.ru.md)

## Installer

1. Installez [Claude Desktop](https://claude.ai/download) sur Windows 10 ou 11.
2. Téléchargez l’exécutable pour [Windows x64 (Intel ou AMD)](https://github.com/Piwqust/claude-switcher/releases/latest/download/ClaudeProfileSwitcher-x64.exe) ou [Windows ARM64 (Snapdragon)](https://github.com/Piwqust/claude-switcher/releases/latest/download/ClaudeProfileSwitcher-arm64.exe).
3. Lancez l’exécutable, puis cliquez sur **Ajouter** pour ouvrir une fenêtre Claude et vous connecter à un autre compte. L’installation ne nécessite pas de droits administrateur.

Le sélecteur s’ouvre avec **Ctrl+Alt+C**. Ouvrez directement un compte avec **Ctrl+Alt+1** à **Ctrl+Alt+9**. Les options de démarrage, la langue et les mises à jour se trouvent dans **Paramètres**.

## Reprendre une conversation Claude Code sur un autre compte

Sur le compte source, ouvrez **⋯ → Copier les conversations Code…**. Cochez les conversations, puis choisissez le compte destinataire. Ce compte doit avoir ouvert l’onglet **Code** au moins une fois. S’il est déjà ouvert, redémarrez-le pour voir les copies.

La conversation reste disponible sur le compte source. Poursuivez-la dans un seul compte à la fois, car les copies partagent le même historique.

## Compiler

Installez Visual Studio 2022 ou Build Tools avec **Développement Desktop en C++**. Exécutez `build.cmd` pour x64, ou `build.cmd arm64` avec les outils ARM64. Les exécutables se trouvent dans `build\x64` ou `build\arm64`.

Claude Profile Switcher est distribué sous [licence MIT](LICENSE). Claude est une marque d’Anthropic. Ce projet est indépendant d’Anthropic.
