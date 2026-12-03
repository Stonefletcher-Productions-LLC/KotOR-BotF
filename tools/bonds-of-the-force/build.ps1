param(
    [Parameter(Mandatory)][string]$EngineZip,
    [Parameter(Mandatory)][string]$ApprovedArchives,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$Python = 'python.exe'
)
$ErrorActionPreference = 'Stop'
$source = $PSScriptRoot
$output = [IO.Path]::GetFullPath($OutputDirectory)
$dist = Join-Path $output 'dist'
$work = Join-Path $output 'build'
$engine = (Resolve-Path -LiteralPath $EngineZip).Path
$permitted = Get-Content -LiteralPath (Join-Path $source 'permissions.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$catalog = Get-Content -LiteralPath (Join-Path $source 'archive-catalog.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$inputs = @{}
foreach ($entry in $catalog) { $inputs[$entry.filename] = $entry }
$approved = @{}
foreach ($entry in $permitted.archives) {
    if ($entry.status -ne 'cleared' -or -not $inputs.ContainsKey($entry.filename)) { continue }
    $file = Join-Path $ApprovedArchives $entry.filename
    $actual = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $entry.sha256) { throw "Permission manifest hash mismatch for $($entry.filename)" }
    if ($inputs[$entry.filename].sha256 -and $inputs[$entry.filename].sha256 -ne $actual) {
        throw "Archive catalog hash mismatch for $($entry.filename)"
    }
    if ($inputs[$entry.filename].PSObject.Properties['sha256']) { $inputs[$entry.filename].sha256 = $actual }
    else { $inputs[$entry.filename] | Add-Member -NotePropertyName sha256 -NotePropertyValue $actual }
    $approved[$entry.filename] = $file
}

$program = 'Bonds of the Force Installer'
$package = Join-Path $dist $program
if (Test-Path -LiteralPath $package) { throw "Choose a new output directory. An installer build already exists in $package." }
New-Item -ItemType Directory -Force -Path $dist,$work | Out-Null
$buildArgs = @('-m','PyInstaller','--noconfirm','--windowed','--name',$program,
    '--distpath',$dist,'--workpath',$work,'--specpath',$work,
    '--icon',(Join-Path $source 'installer.ico'),'--version-file',(Join-Path $source 'windows-version.txt'),
    '--add-data',"$(Join-Path $source 'replay-recipe.json');.",(Join-Path $source 'installer.py'))
& $Python @buildArgs
if ($LASTEXITCODE) { throw 'PyInstaller failed.' }

$utf8 = [Text.UTF8Encoding]::new($false)
[IO.File]::WriteAllText((Join-Path $package 'archive-catalog.json'),
    (ConvertTo-Json -InputObject @($catalog) -Depth 16), $utf8)
foreach ($name in 'permissions.json','installer-art.png','verify-mod-stack.py','mod-stack-manifest.json','START-HERE.txt') {
    Copy-Item -LiteralPath (Join-Path $source $name) -Destination $package
}
$pythonBase = & $Python -c 'import sys; print(sys.base_prefix)'
if ($LASTEXITCODE -or -not $pythonBase) { throw 'Could not locate the Python runtime license.' }
Copy-Item -LiteralPath (Join-Path $pythonBase 'LICENSE.txt') -Destination (Join-Path $package 'PYTHON-LICENSE.txt')
Copy-Item -LiteralPath $engine -Destination (Join-Path $package 'engine.zip')
$bundled = Join-Path $package 'bundled-archives'
New-Item -ItemType Directory -Path $bundled | Out-Null
foreach ($file in $approved.Values) { Copy-Item -LiteralPath $file -Destination $bundled }
$engineDigest = (Get-FileHash -LiteralPath $engine -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllLines((Join-Path $package 'ENGINE-SHA256.txt'), @("$engineDigest  engine.zip"), $utf8)

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = Join-Path $output 'Bonds-of-the-Force-Installer-Preview.zip'
[IO.Compression.ZipFile]::CreateFromDirectory($package, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)
Get-FileHash -LiteralPath $zip -Algorithm SHA256
"Bundled $($approved.Count) archives of $($catalog.Count) inputs."
