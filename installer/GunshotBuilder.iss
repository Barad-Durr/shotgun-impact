; Inno Setup script: Windows installer for Gunshot Builder
[Setup]
AppName=Gunshot Builder
AppVersion=1.0.0
AppPublisher=Alien Audio
DefaultDirName={autopf}\Gunshot Builder
DisableProgramGroupPage=yes
DisableDirPage=yes
OutputDir=..
OutputBaseFilename=GunshotBuilder-Windows-Setup
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
Compression=lzma
SolidCompression=yes

[Files]
Source: "..\dist\Gunshot Builder.vst3\*"; DestDir: "{commoncf64}\VST3\Gunshot Builder.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
