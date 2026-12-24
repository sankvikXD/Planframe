param([switch]$SmokeTest,[switch]$UpdaterTest)
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot -Parent)
$root = (Get-Location).Path
$out = Join-Path $root 'build'
New-Item $out -ItemType Directory -Force | Out-Null
$sdk = '1.0.2903.40'
$nuget = Get-Command nuget.exe -ErrorAction Stop
& $nuget.Source install Microsoft.Web.WebView2 -Version $sdk -OutputDirectory (Join-Path $out 'packages') -NonInteractive -Source 'https://api.nuget.org/v3/index.json'
if ($LASTEXITCODE -ne 0) { throw 'NuGet restore failed.' }
$native = Join-Path $out "packages/Microsoft.Web.WebView2.$sdk/build/native"
$include = Join-Path $native 'include'
$static = Join-Path $native 'x64/WebView2LoaderStatic.lib'
if (!(Test-Path $static)) { throw "Static loader not found: $static" }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio C++ Build Tools not found.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$assetNames = @('index.html','style.css','app.js','export.js')
$rc = @()
for ($i=0; $i -lt $assetNames.Count; $i++) {
    $file = (Join-Path $root ("docs/" + $assetNames[$i])).Replace('\','\\')
    $rc += ('{0} RCDATA "{1}"' -f (101+$i),$file)
}
# Small 32x32 application icon, generated deterministically without external artwork.
$icon = Join-Path $out 'planframe.ico'
$fs = [System.IO.File]::Create($icon); $bw = [System.IO.BinaryWriter]::new($fs)
try {
    $bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]1)
    $bw.Write([byte]32); $bw.Write([byte]32); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32](40+4096+128)); $bw.Write([uint32]22)
    $bw.Write([uint32]40); $bw.Write([int32]32); $bw.Write([int32]64); $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]0); $bw.Write([uint32]4096); $bw.Write([int32]0); $bw.Write([int32]0); $bw.Write([uint32]0); $bw.Write([uint32]0)
    for ($y=31; $y -ge 0; $y--) { for ($x=0; $x -lt 32; $x++) {
        $tile = (($x -ge 5 -and $x -le 14) -or ($x -ge 17 -and $x -le 26)) -and (($y -ge 5 -and $y -le 14) -or ($y -ge 17 -and $y -le 26))
        if ($tile) { $bw.Write([byte]223); $bw.Write([byte]180); $bw.Write([byte]117); $bw.Write([byte]255) }
        else { $bw.Write([byte]37); $bw.Write([byte]20); $bw.Write([byte]11); $bw.Write([byte]255) }
    }}
    $bw.Write([byte[]]::new(128))
} finally { $bw.Dispose(); $fs.Dispose() }
$rc += ('201 ICON "{0}"' -f $icon.Replace('\','\\'))
$rc += @'
1 VERSIONINFO
FILEVERSION 1,2,0,0
PRODUCTVERSION 1,2,0,0
FILEFLAGSMASK 0x3fL
FILEFLAGS 0
FILEOS 0x40004L
FILETYPE 0x1L
FILESUBTYPE 0
BEGIN
 BLOCK "StringFileInfo"
 BEGIN
  BLOCK "040904b0"
  BEGIN
   VALUE "FileDescription", "Planframe"
   VALUE "FileVersion", "1.2.0"
   VALUE "InternalName", "Planframe"
   VALUE "OriginalFilename", "Planframe.exe"
   VALUE "ProductName", "Planframe"
   VALUE "ProductVersion", "1.2.0"
  END
 END
 BLOCK "VarFileInfo"
 BEGIN
  VALUE "Translation", 0x409, 1200
 END
END
'@
$rcPath = Join-Path $out 'assets.rc'
$rc | Set-Content -Encoding ascii $rcPath
$buildCmd = Join-Path $out 'compile.cmd'
@"
@echo off
call "$vcvars"
if errorlevel 1 exit /b 1
rc /nologo /fo "$out\assets.res" "$rcPath"
if errorlevel 1 exit /b 1
cl /nologo /W4 /EHsc /std:c++17 /MT /O2 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /c /Fo"$out\updater.obj" "$root\desktop\updater.cpp"
if errorlevel 1 exit /b 1
cl /nologo /W4 /EHsc /std:c++17 /MT /O2 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0A00 /I"$include" /Fo"$out\main.obj" "$root\desktop\main.cpp" "$out\updater.obj" "$out\assets.res" "$static" /link /SUBSYSTEM:WINDOWS /OUT:"$out\Planframe.exe" /OPT:REF /OPT:ICF user32.lib gdi32.lib ole32.lib oleaut32.lib shell32.lib shlwapi.lib advapi32.lib version.lib dwmapi.lib winhttp.lib bcrypt.lib
if errorlevel 1 exit /b 1
dumpbin /dependents "$out\Planframe.exe"
"@ | Set-Content -Encoding ascii $buildCmd
& cmd.exe /d /c $buildCmd
if ($LASTEXITCODE -ne 0 -or !(Test-Path "$out\Planframe.exe")) { throw 'Windows compilation failed.' }
$hash = (Get-FileHash "$out\Planframe.exe" -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  Planframe.exe" | Set-Content -Encoding ascii "$out\SHA256SUMS.txt"
Write-Host "Single EXE: $((Get-Item "$out\Planframe.exe").Length) bytes; SHA256 $hash"
if ($SmokeTest) {
    $test = Start-Process "$out\Planframe.exe" -ArgumentList '--smoke-test' -PassThru
    if (!$test.WaitForExit(60000)) { $test.Kill(); throw 'WebView2 smoke test timed out.' }
    if ($test.ExitCode -ne 0) { throw "WebView2 smoke test failed: $($test.ExitCode)" }
    Write-Host 'Windows WebView2 smoke test passed.'
}

if ($UpdaterTest) {
    $test = Start-Process "$out\Planframe.exe" -ArgumentList '--updater-self-test' -PassThru
    if (!$test.WaitForExit(120000)) { $test.Kill(); throw 'GitHub updater self-test timed out.' }
    if (Test-Path "$out\updater-test.log") { Get-Content "$out\updater-test.log" }
    if ($test.ExitCode -ne 0) { throw "GitHub updater self-test failed: $($test.ExitCode)" }
    Write-Host 'GitHub update download, verification and isolated replacement self-test passed.'
}
