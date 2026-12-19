#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Vendor = (Join-Path $PSScriptRoot 'vendor'),
    [switch]$RunTests
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression.FileSystem
$utf8 = New-Object System.Text.UTF8Encoding($false)
$root = $PSScriptRoot
$version = '0.3.1'
$name = "RemoteTalk-v$version-win-x64-full"
$upstream = '9c1417a7a6cb0197c762f211fc952ab0fc1c793e'
$hub = '10RemoteHub-1.1.2-win-x64-Setup.exe'
$source = '10RemoteHub-source-1.1.2.zip'
$driver = 'VBCABLE_Driver_Pack45.zip'
$inputs = [ordered]@{
    $hub = '327049d01fb17ad23b26b3d65dbf5a9290bdee10b4cfd3d6ed42c7c8ebc2ba98'
    $source = '5e01750ebf4ed5fca5c8f657acc579f26269b2320930ccfb36fc3ab8574d97fc'
    $driver = 'b950e39f01af1d04ea623c8f6d8eb9b6ea5c477c637295fabf20631c85116bfb'
}
function Assert-PackageHash([string]$Path, [string]$Expected) {
    if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Expected) {
        throw "Unexpected digest for $Path"
    }
}
function New-ReleaseDirectory([string]$Path) {
    if (Test-Path -LiteralPath $Path) { throw "Output already exists: $Path" }
    New-Item -ItemType Directory -Path $Path | Out-Null
}
$dirty = git -C $root status --porcelain
if ($LASTEXITCODE -ne 0 -or $dirty) {throw 'Commit the selected release files first.'}
$revision = git -C $root rev-parse --verify HEAD
if ($LASTEXITCODE -ne 0) {throw 'No Git revision.'}
foreach ($f in $inputs.Keys) { Assert-PackageHash (Join-Path $Vendor $f) $inputs[$f] }

# All outputs are written to a new directory. Build only the archived revision.
$work = Join-Path $root ('build\package-' + [guid]::NewGuid().ToString('N'))
New-ReleaseDirectory $work
$dir = Join-Path $work $name
New-ReleaseDirectory $dir
foreach ($sub in 'source','components','licenses','docs','diagnostics') {
    New-ReleaseDirectory (Join-Path $dir $sub)
}
$srcZip = Join-Path $dir "source\remote-talk-v$version-src.zip"
git -C $root archive --format=zip "--output=$srcZip" $revision -- .gitattributes .gitignore README.md build.cmd package.ps1 docs src tests
if ($LASTEXITCODE -ne 0) {throw 'Failed to create source archive.'}
$clean = Join-Path $work 'clean'
[IO.Compression.ZipFile]::ExtractToDirectory($srcZip,$clean)
Push-Location -LiteralPath $clean
try {
    if ($RunTests) {
        & .\build.cmd test
        if ($LASTEXITCODE -ne 0) {throw 'Tests failed.'}
    }
    & .\build.cmd check
    if ($LASTEXITCODE -ne 0) {throw 'Diagnostic tool build failed.'}
    & .\build.cmd stage
    if ($LASTEXITCODE -ne 0) {throw 'Application build failed.'}
    if ((Get-Item -LiteralPath '.\build\stage\RemoteTalk.exe').VersionInfo.FileVersion -ne $version) {throw 'Version mismatch.'}
    Copy-Item -LiteralPath '.\build\stage\RemoteTalk.exe','.\build\stage\NOTICE.txt' -Destination $dir
    Copy-Item -LiteralPath '.\build\check.exe' -Destination (Join-Path $dir 'diagnostics\RemoteTalkCheck.exe')
    Copy-Item -Path '.\docs\*' -Destination (Join-Path $dir 'docs')
    $manual = [IO.File]::ReadAllText((Join-Path $clean 'README.md'))
    $manual = $manual.Replace('[controls.cpp](src/controls.cpp)','controls.cpp').Replace('build\check.exe','diagnostics\RemoteTalkCheck.exe')
    [IO.File]::WriteAllText((Join-Path $dir 'README.md'),$manual,$utf8)
} finally { Pop-Location }

$deps = Join-Path $dir 'components'
foreach ($f in $inputs.Keys) {
    $dst = if ($f -eq $source) { Join-Path $dir "source\$f" } else { Join-Path $deps $f }
    Copy-Item -LiteralPath (Join-Path $Vendor $f) -Destination $dst
    Assert-PackageHash $dst $inputs[$f]
}
# Keep the original VB-Audio archive intact alongside its unmodified contents.
$vb = Join-Path $deps 'VB-CABLE'
[IO.Compression.ZipFile]::ExtractToDirectory((Join-Path $deps $driver),$vb)
Assert-PackageHash (Join-Path $vb 'VBCABLE_Setup_x64.exe') '734c35dfa6d98f48782a451633ceb471166ec70d60482fd89a1123d0ee3c4f41'
foreach ($f in 'VBCABLE_Setup_x64.exe','vbaudio_cable64_win10.cat') {
    $signature = Get-AuthenticodeSignature -LiteralPath (Join-Path $vb $f)
    if ($signature.Status -ne 'Valid') {throw "Driver signature not validated: $f"}
}
Copy-Item -LiteralPath (Join-Path $clean 'docs\COMPONENTS.md') -Destination (Join-Path $deps 'README.md')
Copy-Item -LiteralPath (Join-Path $vb 'readme.txt') -Destination (Join-Path $dir 'licenses\VB-CABLE-readme.txt')
$z = [IO.Compression.ZipFile]::OpenRead((Join-Path $dir "source\$source"))
try {
    $prefix = "10RemoteHub-$upstream/"
    foreach ($f in 'LICENSE','v1/apps/desktop/src-tauri/resources/AUTHORS-pinyin-simp.txt',
        'v1/apps/desktop/src-tauri/resources/LICENSE-pinyin-simp.txt','v1/apps/desktop/src-tauri/resources/COPYING.LGPLv2.1',
        'v1/apps/desktop/src-tauri/resources/NOTICE-bt-dongle-firmware.txt','v1/apps/desktop/src-tauri/resources/NOTICE-codec-g7221.md',
        'v1/apps/desktop/src-tauri/resources/NOTICE-codec-msbc.md','v1/apps/desktop/src-tauri/resources/NOTICE-vb-cable.txt',
        'v1/apps/desktop/src-tauri/resources/THIRD_PARTY_NOTICES.txt') {
        $e = $z.GetEntry($prefix+$f)
        if (!$e) {throw "Upstream notice missing: $f"}
        [IO.Compression.ZipFileExtensions]::ExtractToFile($e,(Join-Path $dir ('licenses\10RemoteHub-'+$e.Name)))
    }
} finally { $z.Dispose() }
[IO.File]::WriteAllText((Join-Path $dir 'REVISION.txt'),($revision+[Environment]::NewLine),$utf8)

$manifest = Get-ChildItem -LiteralPath $dir -File -Recurse | Sort-Object FullName | ForEach-Object {
    $relative = $_.FullName.Substring($dir.Length+1).Replace('\','/')
    (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + $relative
}
[IO.File]::WriteAllLines((Join-Path $dir 'SHA256SUMS.txt'),[string[]]$manifest,$utf8)
$zip = Join-Path $work "$name.zip"
[IO.Compression.ZipFile]::CreateFromDirectory($dir,$zip,[IO.Compression.CompressionLevel]::Optimal,$true)
$verify = Join-Path $work 'verified'
[IO.Compression.ZipFile]::ExtractToDirectory($zip,$verify)
foreach ($record in $manifest) {
    Assert-PackageHash (Join-Path $verify ($name+'\'+$record.Substring(66))) $record.Substring(0,64)
}
$sha = (Get-FileHash -LiteralPath $zip).Hash.ToLowerInvariant()
[IO.File]::WriteAllText((Join-Path $work 'SHA256SUMS.txt'),($sha + '  ' + "$name.zip" + [Environment]::NewLine),$utf8)
Write-Output "Verified $($manifest.Count) payload files."
Write-Output "Release archive: $zip"
Write-Output "SHA256: $sha"
