#define AppVer GetEnv("ARK_VERSION")
[Setup]
AppName=Arkitekt
AppVersion={#AppVer}
AppPublisher=Loop Cult
AppPublisherURL=https://loopcult.com
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
Uninstallable=yes
OutputDir=..\out
OutputBaseFilename=Arkitekt-{#AppVer}-Windows
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
Compression=lzma2
LicenseFile=..\LICENSE

[Files]
Source: "..\stage\Arkitekt.vst3\*"; DestDir: "{commoncf64}\VST3\Arkitekt.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion
