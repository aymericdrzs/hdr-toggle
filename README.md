# HDR Toggle

Une petite icône dans la zone de notification de Windows 11 : **un clic active ou désactive le HDR**.

*A tiny Windows 11 tray icon that turns HDR on/off with one click.*

## Fonctions

- **Clic gauche** : active / désactive le HDR sur les écrans choisis.
- **Clic droit** : HDR écran par écran, choix des « écrans pilotés par le clic », paramètres d'affichage, lancement au démarrage, quitter.
- L'icône suit les changements faits ailleurs (Paramètres, Win+Alt+B, écran branché…).
- Utilise l'API HDR de Windows 11 24H2 quand elle existe, sinon l'ancienne API « couleur avancée ».

## Ultra léger

- C natif + Win32, **aucun runtime** (.NET, VC++…) : un seul `.exe` d'environ 90 Ko.
- **≈ 2 Mo de mémoire, 0 % de processeur au repos** : pas de sondage, l'application dort jusqu'à un clic ou un message de Windows.
- Aucun droit administrateur, aucune connexion réseau, réglages dans `HKCU\Software\HDRToggle`.

## Installation

1. Téléchargez `HDRToggle.exe` dans les [Releases](../../releases).
2. Lancez-le (ou posez `install.ps1` à côté et exécutez-le : copie dans `%LOCALAPPDATA%\Programs`, raccourci dans le menu Démarrer).
3. Clic droit sur l'icône › **Lancer au démarrage de Windows**.

Ligne de commande : `HDRToggle.exe --status | Out-String` (état des écrans), `HDRToggle.exe --toggle`.

## Compiler

```powershell
winget install zig.zig
.\build.ps1        # -> bin\HDRToggle.exe
```

Les icônes sont dessinées au moment de la compilation par `src\HdrIcons.cs` (compilé avec le `csc.exe` du .NET Framework présent sur Windows).

## Licence

MIT
