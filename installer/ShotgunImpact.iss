; Inno Setup script: Windows installer for Shotgun Impact
[Setup]
AppName=Shotgun Impact
AppVersion=1.0.0
AppPublisher=Alien Audio
DefaultDirName={autopf}\Shotgun Impact
DisableProgramGroupPage=yes
DisableDirPage=yes
OutputDir=..
OutputBaseFilename=ShotgunImpact-Windows-Setup
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
Compression=lzma
SolidCompression=yes

[Files]
Source: "..\dist\Shotgun Impact.vst3\*"; DestDir: "{commoncf64}\VST3\Shotgun Impact.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
