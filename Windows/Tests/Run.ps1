param([string]$Plugin,[switch]$UIOnly)
$ErrorActionPreference='Stop'
Set-Location (Split-Path (Split-Path $PSScriptRoot))
$root=(Resolve-Path '..').Path
$test=Join-Path $root 'build/test'
New-Item -Force -ItemType Directory $test | Out-Null
$refs=@('/r:System.Web.Extensions.dll','/r:System.Windows.Forms.dll','/r:Accessibility.dll','/r:System.Drawing.dll','/r:System.Core.dll','/r:System.Xml.dll',"/r:$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/Microsoft.VisualBasic.dll",'/r:../build/app/NAudio.dll')
& "$env:WINDIR/Microsoft.NET/Framework64/v4.0.30319/csc.exe" /nologo /win32manifest:Windows/app.manifest /codepage:65001 /target:exe /main:Shengke.Verify /platform:x64 /out:../build/app/Checks.exe @refs (Get-ChildItem Windows/*.cs,Windows/Tests/*.cs).FullName
if($LASTEXITCODE){throw 'Test compile failed'}
$argsList='"'+$test+'"'
if($UIOnly){$argsList+=' --ui'}
if($Plugin){$argsList+=' "'+(Resolve-Path -LiteralPath $Plugin).Path+'"'}
$p=Start-Process ../build/app/Checks.exe -ArgumentList $argsList -RedirectStandardOutput "$test/stdout.log" -RedirectStandardError "$test/stderr.log" -WindowStyle Hidden -PassThru
if(!$p.WaitForExit(300000)){throw "Test timeout (PID $($p.Id))"}
Get-Content "$test/stdout.log","$test/stderr.log"
if($p.ExitCode){throw "Test failed: $($p.ExitCode)"}
