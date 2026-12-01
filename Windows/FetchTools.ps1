param([string]$Workspace=(Split-Path (Split-Path $PSScriptRoot)))
$ErrorActionPreference='Stop'
$tools=Join-Path $Workspace tools
New-Item -Force -ItemType Directory $tools | Out-Null
function Get-ToolArchive($name,$url,$digest,$target){
    $zip=Join-Path $tools ($name+'.zip')
    if(!(Test-Path -LiteralPath $zip) -or (Get-FileHash -LiteralPath $zip).Hash -ne $digest){
        $download=$zip+'.download'
        curl.exe -fL --retry 3 --output $download $url
        if($LASTEXITCODE -or (Get-FileHash -LiteralPath $download).Hash -ne $digest){throw "Download or SHA-256 check failed for $name"}
        Move-Item -LiteralPath $download -Destination $zip -Force
    }
    New-Item -Force -ItemType Directory $target | Out-Null
    tar.exe -xf $zip -C $target
    if($LASTEXITCODE){throw "Extraction failed for $name"}
}
Get-ToolArchive 'llvm' 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261117/llvm-mingw-20261117-ucrt-x86_64.zip' '4d002e330a0f703625aa5ccbc37e96f8f824413e163bfc7336774aabd2c3a412' $tools
Get-ToolArchive 'naudio' 'https://api.nuget.org/v3-flatcontainer/naudio/1.10.0/naudio.1.10.0.nupkg' 'e4a80eed41dad794695f9c114432de4667d20bdfa80825aa94d159708cf29217' (Join-Path $tools NAudio)
Get-ToolArchive 'wix' 'https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip' '6ac824e1642d6f7277d0ed7ea09411a508f6116ba6fae0aa5f2c7daa2ff43d31' (Join-Path $tools wix)
Get-ToolArchive 'ffmpeg-pinned' 'https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/autobuild-2026-11-30-12-45/ffmpeg-n8.1.3-1018-g945159fc5b-win64-lgpl-shared-8.1.zip' 'ee25bbe9f737686b2184ff119cada3f3db3371e73d9a5839c63feaee84537d4e' $tools
