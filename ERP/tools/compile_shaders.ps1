param([string]$ProjectRoot=(Split-Path $PSScriptRoot -Parent))
$ErrorActionPreference='Stop'
$candidates=@()
if($env:WindowsSdkDir){$candidates+=Join-Path $env:WindowsSdkDir "bin\$env:WindowsSDKVersion\x86\fxc.exe"}
if($env:DXSDK_DIR){$candidates+=Join-Path $env:DXSDK_DIR 'Utilities\bin\x86\fxc.exe'}
$sdkBins=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin'
if(Test-Path -LiteralPath $sdkBins) {
    $candidates+=Get-ChildItem -LiteralPath $sdkBins -Directory |
        Where-Object {$_.Name -match '^10\.0\.\d+\.\d+$'} |
        Sort-Object {[version]$_.Name} -Descending |
        ForEach-Object {Join-Path $_.FullName 'x86\fxc.exe'}
}
$candidates+='C:\Program Files (x86)\Microsoft DirectX SDK (June 2010)\Utilities\bin\x86\fxc.exe'
$fxc=$candidates | Where-Object {Test-Path -LiteralPath $_} | Select-Object -First 1
if(-not $fxc){throw 'fxc.exe was not found. Install Windows SDK or set DXSDK_DIR.'}
$out=Join-Path $ProjectRoot 'source\generated'
New-Item -ItemType Directory -Path $out -Force | Out-Null
foreach($entry in @('SoftParticle','Shard','Solid','Mask','Blur','Composite')) {
    & $fxc /nologo /T ps_3_0 /E $entry /O3 /WX /Fh (Join-Path $out "$entry.h") /Vn "AK_$entry" (Join-Path $ProjectRoot 'shaders\Effects.hlsl')
    if($LASTEXITCODE -ne 0){throw "Shader compilation failed: $entry"}
}
