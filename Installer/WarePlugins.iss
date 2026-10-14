; Instalador de todos los plugins Ware para Windows (Inno Setup 6).
; Lo arma GitHub Actions (.github/workflows/build.yml): compila cada plugin y deja sus archivos en Installer\Payload\<Plugin>.

#define AppName "Ware Plugins"
#define AppVersion "1.2.0"
#define AppPublisher "Benja"

[Setup]
AppId={{3C8F2A61-9D4E-4B7A-A1F5-7E2B9C0D4F18}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir=Output
OutputBaseFilename=Ware Plugins Installer
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName={#AppName}

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full";    Description: "Completa (todos los plugins VST3 + apps independientes)"
Name: "plugins"; Description: "Solo los plugins VST3"
Name: "custom";  Description: "Personalizada (elegir cuales)"; Flags: iscustom

[Components]
Name: "limiter";            Description: "Ware Limiter"; Types: full plugins custom
Name: "vocaleq";            Description: "Ware Vocal EQ"; Types: full plugins custom
Name: "master";            Description: "Ware Master"; Types: full plugins custom
Name: "bpmkey";            Description: "Ware BPM Key"; Types: full plugins custom
Name: "delay";            Description: "Ware Delay"; Types: full plugins custom
Name: "reverb";            Description: "Ware Reverb"; Types: full plugins custom
Name: "armonia";            Description: "Ware Armonia"; Types: full plugins custom
Name: "espacio";            Description: "Ware Espacio"; Types: full plugins custom
Name: "spacer";            Description: "Ware Spacer"; Types: full plugins custom
Name: "pcout";            Description: "Ware PC Out"; Types: full plugins custom
Name: "standalone";        Description: "Apps independientes (probar sin DAW)"; Types: full

[Files]
Source: "Payload\WareLimiter\VST3\Ware Limiter.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Limiter.vst3"; Components: limiter; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareLimiter\Standalone\Ware Limiter.exe"; DestDir: "{app}"; Components: limiter and standalone; Flags: ignoreversion
Source: "Payload\WareVocalEQ\VST3\Ware Vocal EQ.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Vocal EQ.vst3"; Components: vocaleq; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareVocalEQ\Standalone\Ware Vocal EQ.exe"; DestDir: "{app}"; Components: vocaleq and standalone; Flags: ignoreversion
Source: "Payload\WareMaster\VST3\Ware Master.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Master.vst3"; Components: master; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareMaster\Standalone\Ware Master.exe"; DestDir: "{app}"; Components: master and standalone; Flags: ignoreversion
Source: "Payload\WareKey\VST3\Ware BPM Key.vst3\*"; DestDir: "{commoncf64}\VST3\Ware BPM Key.vst3"; Components: bpmkey; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareKey\Standalone\Ware BPM Key.exe"; DestDir: "{app}"; Components: bpmkey and standalone; Flags: ignoreversion
Source: "Payload\WareDelay\VST3\Ware Delay.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Delay.vst3"; Components: delay; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareDelay\Standalone\Ware Delay.exe"; DestDir: "{app}"; Components: delay and standalone; Flags: ignoreversion
Source: "Payload\WareReverb\VST3\Ware Reverb.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Reverb.vst3"; Components: reverb; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareReverb\Standalone\Ware Reverb.exe"; DestDir: "{app}"; Components: reverb and standalone; Flags: ignoreversion
Source: "Payload\WareArmonia\VST3\Ware Armonia.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Armonia.vst3"; Components: armonia; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareArmonia\Standalone\Ware Armonia.exe"; DestDir: "{app}"; Components: armonia and standalone; Flags: ignoreversion
Source: "Payload\WareEspacio\VST3\Ware Espacio.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Espacio.vst3"; Components: espacio; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareEspacio\Standalone\Ware Espacio.exe"; DestDir: "{app}"; Components: espacio and standalone; Flags: ignoreversion
Source: "Payload\WareSpacer\VST3\Ware Spacer.vst3\*"; DestDir: "{commoncf64}\VST3\Ware Spacer.vst3"; Components: spacer; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "Payload\WareSpacer\Standalone\Ware Spacer.exe"; DestDir: "{app}"; Components: spacer and standalone; Flags: ignoreversion
Source: "Payload\WarePCOut\VST3\Ware PC Out.vst3\*"; DestDir: "{commoncf64}\VST3\Ware PC Out.vst3"; Components: pcout; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Ware Limiter"; Filename: "{app}\Ware Limiter.exe"; Components: limiter and standalone
Name: "{group}\Ware Vocal EQ"; Filename: "{app}\Ware Vocal EQ.exe"; Components: vocaleq and standalone
Name: "{group}\Ware Master"; Filename: "{app}\Ware Master.exe"; Components: master and standalone
Name: "{group}\Ware BPM Key"; Filename: "{app}\Ware BPM Key.exe"; Components: bpmkey and standalone
Name: "{group}\Ware Delay"; Filename: "{app}\Ware Delay.exe"; Components: delay and standalone
Name: "{group}\Ware Reverb"; Filename: "{app}\Ware Reverb.exe"; Components: reverb and standalone
Name: "{group}\Ware Armonia"; Filename: "{app}\Ware Armonia.exe"; Components: armonia and standalone
Name: "{group}\Ware Espacio"; Filename: "{app}\Ware Espacio.exe"; Components: espacio and standalone
Name: "{group}\Ware Spacer"; Filename: "{app}\Ware Spacer.exe"; Components: spacer and standalone
Name: "{group}\Desinstalar {#AppName}"; Filename: "{uninstallexe}"

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Limiter.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Vocal EQ.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Master.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware BPM Key.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Delay.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Reverb.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Armonia.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Espacio.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware Spacer.vst3"
Type: filesandordirs; Name: "{commoncf64}\VST3\Ware PC Out.vst3"

[Messages]
spanish.FinishedLabel=Los plugins Ware quedaron instalados.%n%nAbre tu DAW y vuelve a escanear los plugins VST3 para que aparezcan.
