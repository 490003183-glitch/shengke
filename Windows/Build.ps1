param([string]$Workspace = (Split-Path (Split-Path $PSScriptRoot)))
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$toolRoot=Join-Path $Workspace tools
$buildRoot=Join-Path $Workspace build
$out=Join-Path $buildRoot app
$obj=Join-Path $buildRoot obj
New-Item -Force -ItemType Directory $out,$obj,(Join-Path $buildRoot temp) | Out-Null
$env:TEMP=Join-Path $buildRoot temp
$env:TMP=$env:TEMP
$llvm=(Get-ChildItem "$toolRoot/llvm-mingw-*/bin/clang++.exe" | Select-Object -First 1).DirectoryName
$includes=@('-ICpp','-IWindows/compat','-IThirdParty/qm-dsp','-IThirdParty/qm-dsp/ext/kissfft','-IThirdParty/qm-dsp/ext/kissfft/tools','-IThirdParty/signalsmith','-IThirdParty/vst3','-Dkiss_fft_scalar=double','-DNOMINMAX','-D_USE_MATH_DEFINES')
$files=@('Cpp/Core.cpp','ThirdParty/libebur128/ebur128.c','Cpp/EncryptedAudio.cpp','Cpp/VorbisAudio.cpp','Cpp/KeyAnalysis.cpp','Cpp/PitchShift.cpp','Cpp/PeakProtection.cpp','Cpp/BranchGraph.cpp','Cpp/PluginHost.mm','Windows/Engine.cpp','ThirdParty/vst3/pluginterfaces/base/funknown.cpp','ThirdParty/vst3/pluginterfaces/base/ustring.cpp')
$files+=(Get-ChildItem ThirdParty/qm-dsp -Recurse -File -Include *.cpp,*.c).FullName
$headers=(Get-ChildItem Cpp,Windows,ThirdParty -Recurse -File -Include *.h,*.hpp,*.inc | Measure-Object LastWriteTimeUtc -Maximum).Maximum
$objects=foreach($f in $files) {
    $o=Join-Path $obj ((Split-Path $f -Leaf)+'.o')
    if (!(Test-Path $o) -or (Get-Item $f).LastWriteTimeUtc -gt (Get-Item $o).LastWriteTimeUtc -or $headers -gt (Get-Item $o).LastWriteTimeUtc) {
        if ($f.EndsWith('.c')) { & "$llvm/clang.exe" @includes -O2 -c $f -o $o }
        else { & "$llvm/clang++.exe" @includes -std=c++17 -x c++ -O2 -c $f -o $o }
        if ($LASTEXITCODE) { throw "Compile failed: $f" }
    }
    $o
}
& "$llvm/clang++.exe" -shared -static @objects -lbcrypt -lcrypt32 -luser32 -lole32 -luuid -o "$out/ShengkeEngine.dll"
if($LASTEXITCODE){throw 'Link failed'}
Copy-Item "$toolRoot/NAudio/lib/net35/NAudio.dll" $out -Force
$media=(Get-ChildItem "$toolRoot/ffmpeg-*/bin/ffmpeg.exe" | Select-Object -First 1).DirectoryName
$mediaOut=Join-Path $out media
New-Item -Force -ItemType Directory $mediaOut | Out-Null
Copy-Item "$media/*.dll","$media/ffmpeg.exe","$media/ffprobe.exe" $mediaOut -Force
$ui=Get-ChildItem "$PSScriptRoot/*.cs" -ErrorAction SilentlyContinue
if($ui) {
    & "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ "/win32icon:$PSScriptRoot/Shengke.ico" "/win32manifest:$PSScriptRoot/app.manifest" "/out:$out/Shengke.exe" "/r:$out/NAudio.dll" /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:Accessibility.dll /r:System.Drawing.dll /r:System.Core.dll /r:System.Xml.dll "/r:$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/Microsoft.VisualBasic.dll" $ui.FullName
    if($LASTEXITCODE){throw 'UI build failed'}
}
