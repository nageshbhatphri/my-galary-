; Inno Setup script for Folder Gallery
; Version is passed from CMakeLists.txt via: iscc /DAppVersion=0.1.1 /DStageDir=... installer/FolderGallery.iss

#ifndef AppVersion
  #define AppVersion "0.3.2"
#endif
#ifndef StageDir
  #define StageDir "..\dist\win64"
#endif
#ifndef OutDir
  #define OutDir "..\dist"
#endif

[Setup]
AppId={{8E9B7F5A-4F6E-49C9-9E5C-1D4E2B8D4F01}
AppName=Folder Gallery
AppVersion={#AppVersion}
AppPublisher=Folder Gallery
DefaultDirName={autopf}\Folder Gallery
DefaultGroupName=Folder Gallery
UninstallDisplayIcon={app}\FolderGallery.exe
Compression=lzma2/ultra64
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutDir}
OutputBaseFilename=FolderGallery-Setup-{#AppVersion}
WizardStyle=modern
PrivilegesRequired=lowest

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Bundle FolderGallery.exe and every deployed Qt / vcpkg / VC++ runtime DLL
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Folder Gallery"; Filename: "{app}\FolderGallery.exe"
Name: "{autodesktop}\Folder Gallery"; Filename: "{app}\FolderGallery.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\FolderGallery.exe"; Description: "{cm:LaunchProgram,Folder Gallery}"; Flags: nowait postinstall skipifsilent
