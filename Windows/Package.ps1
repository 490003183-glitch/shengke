param([string]$Workspace=(Split-Path (Split-Path $PSScriptRoot)))
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
Set-Location $root
$build=Join-Path $Workspace build
$app=Join-Path $build app
$tools=Join-Path $Workspace tools
$pkg=Join-Path $Workspace packages
$env:TEMP=Join-Path $build temp
$env:TMP=$env:TEMP
New-Item -Force -ItemType Directory $pkg,"$app/licenses","$build/msi" | Out-Null
Copy-Item ThirdParty/libebur128/COPYING "$app/licenses/libebur128-MIT.txt" -Force
Copy-Item LICENSE,LICENSE-MIT,NOTICE.md "$app/licenses" -Force
Copy-Item "$tools/ffmpeg-*/LICENSE.txt" "$app/licenses/FFmpeg-LGPL.txt" -Force
Copy-Item "$PSScriptRoot/NAudio-LICENSE.txt","$PSScriptRoot/Dependencies.txt" "$app/licenses" -Force
Copy-Item "$PSScriptRoot/Windows说明.md" $app -Force
$archive="$app/CorrespondingSource.zip"
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$files=@(Get-Content -Encoding UTF8 SOURCE_FILES.txt)+@('SOURCE_FILES.txt')+@(Get-ChildItem Windows,ThirdParty/nlohmann -Recurse -File | ForEach-Object {$_.FullName.Substring($root.Length+1)})
$tempArchive=$archive+'.'+[guid]::NewGuid()+'.tmp'
$zip=[IO.Compression.ZipFile]::Open($tempArchive,[IO.Compression.ZipArchiveMode]::Create)
try{foreach($file in ($files | ForEach-Object {$_.Replace('\','/')} | Sort-Object -Unique)){[void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $root $file),('shengke/'+$file),[IO.Compression.CompressionLevel]::Optimal)}}finally{$zip.Dispose()}
Move-Item -Force -LiteralPath $tempArchive -Destination $archive
function Esc([string]$s){[Security.SecurityElement]::Escape($s)}
$group=@()
$parts=@{}
$counter=0
foreach($dir in 'app','media','licenses'){
    $entries=if($dir -eq 'app'){Get-Item "$app/Shengke.exe","$app/NAudio.dll","$app/ShengkeEngine.dll",$archive,"$app/Windows说明.md"}else{Get-ChildItem "$app/$dir" -File}
    $components=foreach($entry in $entries){
        $id='Payload'+$counter++
        $group+='<ComponentRef Id="'+$id+'"/>'
        $name=Esc $entry.Name
        '<Component Id="'+$id+'" Guid="*" Win64="yes"><File Id="F'+$id+'" Name="'+$name+'" Source="'+(Esc $entry.FullName)+'" KeyPath="yes"/></Component>'
    }
    $parts[$dir]=$components -join [Environment]::NewLine
}
$wxs=@"
<?xml version='1.0' encoding='utf-8'?>
<Wix xmlns='http://schemas.microsoft.com/wix/2006/wi'>
<Product Id='{93E36892-882C-4DFE-844D-1D48A9C2EF02}' Name='声刻' Language='2052' Codepage='936' Version='0.23.1' Manufacturer='Shengke' UpgradeCode='{E15AC6AC-2D12-494D-B6BA-CB9343B529C1}'>
<Package InstallerVersion='500' Compressed='yes' InstallScope='perUser' Platform='x64' SummaryCodepage='936'/>
<MajorUpgrade DowngradeErrorMessage='已安装较新版本的声刻。'/><MediaTemplate EmbedCab='yes' CompressionLevel='high'/>
<Property Id='INSTALLDIR' Secure='yes'><RegistrySearch Id='PreviousInstallDir' Type='raw' Root='HKCU' Key='Software\Shengke\Install' Name='Location' Win64='yes'/></Property>
<Property Id='WIXUI_EXITDIALOGOPTIONALCHECKBOXTEXT' Value='启动声刻'/><Property Id='WIXUI_EXITDIALOGOPTIONALCHECKBOX' Value='1'/>
<Property Id='WixShellExecTarget' Value='[#FPayload0]'/><CustomAction Id='LaunchEditor' BinaryKey='WixCA' DllEntry='WixShellExec' Impersonate='yes' Return='ignore'/>
<UI><Publish Dialog='ExitDialog' Control='Finish' Event='DoAction' Value='LaunchEditor' Order='1'>WIXUI_EXITDIALOGOPTIONALCHECKBOX = 1 AND NOT Installed</Publish></UI>
<Property Id='ARPPRODUCTICON' Value='ShengkeIcon'/><Icon Id='ShengkeIcon' SourceFile='$(Esc "$PSScriptRoot/Shengke.ico")'/>
<Property Id='WIXUI_INSTALLDIR' Value='INSTALLDIR'/><UIRef Id='WixUI_InstallDir'/><WixVariable Id='WixUILicenseRtf' Value='$(Esc "$build/msi/license.rtf")'/>
<Directory Id='TARGETDIR' Name='SourceDir'><Directory Id='LocalAppDataFolder'><Directory Id='UserPrograms' Name='Programs'><Directory Id='INSTALLDIR' Name='Shengke'>
$($parts['app'])
<Directory Id='MediaDir' Name='media'>$($parts['media'])</Directory>
<Directory Id='LicDir' Name='licenses'>$($parts['licenses'])</Directory>
</Directory></Directory></Directory>
<Directory Id='DesktopFolder'><Component Id='DesktopLauncher' Guid='{360EA4D2-BF98-472E-AA6E-42D0E934FE8A}' Win64='yes'>
<Shortcut Id='DesktopShortcut' Name='声刻' Target='[INSTALLDIR]Shengke.exe' WorkingDirectory='INSTALLDIR' Icon='ShengkeIcon'/>
<RegistryValue Root='HKCU' Key='Software\Shengke\Install' Name='DesktopShortcut' Type='integer' Value='1' KeyPath='yes'/>
</Component></Directory>
<Directory Id='ProgramMenuFolder'><Component Id='LaunchShortcut' Guid='{78DE6B14-F74F-4441-AE3D-1B8AFB29ECCB}' Win64='yes'>
<Shortcut Id='StartMenuShortcut' Name='声刻' Target='[INSTALLDIR]Shengke.exe' WorkingDirectory='INSTALLDIR' Icon='ShengkeIcon'/>
<RegistryValue Root='HKCU' Key='Software\Shengke\Install' Name='Location' Type='string' Value='[INSTALLDIR]' KeyPath='yes'/>
<RegistryValue Root='HKCU' Key='Software\Classes\Applications\Shengke.exe\shell\open\command' Type='string' Value='&quot;[INSTALLDIR]Shengke.exe&quot; &quot;%1&quot;'/>
</Component></Directory></Directory>
<Feature Id='Editor' Title='声刻' Level='1'>$($group -join '')<ComponentRef Id='LaunchShortcut'/><ComponentRef Id='DesktopLauncher'/></Feature></Product></Wix>
"@
[IO.File]::WriteAllText("$build/msi/setup.wxs",$wxs,[Text.UTF8Encoding]::new($false))
$license=[IO.File]::ReadAllText("$root/LICENSE").Replace('\','\\').Replace('{','\{').Replace('}','\}').Replace([string][char]13,'').Replace([string][char]10,"\par "+[Environment]::NewLine)
[IO.File]::WriteAllText("$build/msi/license.rtf","{\rtf1\ansi\deff0{\fonttbl{\f0 Courier New;}}\fs18 "+$license+"}",[Text.Encoding]::ASCII)
& "$tools/wix/candle.exe" -nologo -arch x64 -out "$build/msi/setup.wixobj" "$build/msi/setup.wxs"
if($LASTEXITCODE){throw 'WiX compilation failed'}
& "$tools/wix/light.exe" -nologo -sval -ext WixUIExtension -ext WixUtilExtension -cultures:zh-CN -spdb -out "$pkg/Shengke-0.23.1-Windows-x64.msi" "$build/msi/setup.wixobj"
if($LASTEXITCODE){throw 'MSI linking failed'}
