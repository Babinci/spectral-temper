; SPDX-License-Identifier: GPL-3.0-or-later
[Setup]
AppId=com.babinci.spectralflexshaper
AppName=Spectral Temper
AppVersion=1.6.1
AppPublisher=Babinci
VersionInfoCompany=Babinci
VersionInfoDescription=Spectral Temper Installer
VersionInfoProductName=Spectral Temper
VersionInfoProductVersion=1.6.1.0
VersionInfoProductTextVersion=1.6.1
VersionInfoVersion=1.6.1.0
VersionInfoCopyright=Copyright 2026 Babinci and contributors
AppSupportURL=https://github.com/Babinci/spectral-temper
DefaultDirName={autopf}\Babinci\Spectral Temper
DisableDirPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=..\dist
OutputBaseFilename=Spectral-Temper-Windows-x64
Compression=lzma2
SolidCompression=yes
UninstallDisplayName=Spectral Temper
WizardStyle=modern

[Types]
Name: "full"; Description: "VST3 and CLAP"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "vst"; Description: "VST3"; Types: full custom
Name: "clap"; Description: "CLAP"; Types: full

[InstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Spectral Flex Shaper.vst3"; Components: vst
Type: files; Name: "{commoncf64}\CLAP\Spectral Flex Shaper.clap"; Components: clap
Type: filesandordirs; Name: "{commoncf64}\VST3\Spectral Flex.vst3"; Components: vst
Type: files; Name: "{commoncf64}\CLAP\Spectral Flex.clap"; Components: clap

[Files]
Source: "..\stage\Spectral Temper.vst3\*"; DestDir: "{commoncf64}\VST3\Spectral Temper.vst3"; Components: vst; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\stage\Spectral Temper.clap"; DestDir: "{commoncf64}\CLAP"; Components: clap; Flags: ignoreversion
Source: "..\stage\Documentation\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
