param(
    [Parameter(Mandatory)][string]$EngineZip,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{40}$')][string]$EngineCommit,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$EngineExeSha256,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$EngineZipSha256,
    [Parameter(Mandatory)][string]$ApprovedArchives,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$Python = 'python.exe',
    [scriptblock]$SignFile,
    [switch]$RequireSigned,
    [ValidatePattern('^[a-zA-Z0-9][a-zA-Z0-9.-]+\.zip$')]
    [string]$ZipName = 'Bonds-of-the-Force-Installer-Preview.zip'
)
$ErrorActionPreference = 'Stop'
$source = $PSScriptRoot
$output = [IO.Path]::GetFullPath($OutputDirectory)
$dist = Join-Path $output 'dist'
$work = Join-Path $output 'build'
$engine = (Resolve-Path -LiteralPath $EngineZip).Path
$engineDigest = (Get-FileHash -LiteralPath $engine -Algorithm SHA256).Hash.ToLowerInvariant()
if ($engineDigest -ne $EngineZipSha256) { throw "Engine ZIP SHA-256 mismatch: $engineDigest" }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$engineArchive = [IO.Compression.ZipFile]::OpenRead($engine)
try {
    $engineEntries = @($engineArchive.Entries | Where-Object FullName -Match '^[^/]+/engine\.exe$')
    if ($engineEntries.Count -ne 1) { throw 'Expected exactly one engine.exe in the engine package root.' }
    if ($RequireSigned -or $SignFile) {
        foreach ($name in 'engine.exe','texgen.exe') {
            $entry = @($engineArchive.Entries | Where-Object FullName -Match ('^[^/]+/' + [regex]::Escape($name) + '$'))
            if ($entry.Count -ne 1) { throw "Missing or ambiguous $name" }
            $check = Join-Path $output ("check-" + [guid]::NewGuid() + ".exe")
            [IO.Directory]::CreateDirectory($output) | Out-Null
            try {
                [IO.Compression.ZipFileExtensions]::ExtractToFile($entry[0], $check)
                if ((Get-AuthenticodeSignature -LiteralPath $check).Status -ne 'Valid') {
                    throw "Provide a signed and tested engine ZIP. Invalid signature on $name."
                }
            } finally { if (Test-Path -LiteralPath $check) { Remove-Item -LiteralPath $check } }
        }
    }
    $engineStream = $engineEntries[0].Open()
    try { $actualEngineHash = (Get-FileHash -InputStream $engineStream -Algorithm SHA256).Hash }
    finally { $engineStream.Dispose() }
    if ($actualEngineHash -ne $EngineExeSha256) { throw "engine.exe SHA-256 mismatch: $actualEngineHash" }
}
finally { $engineArchive.Dispose() }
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
$buildArgs = @('-m','PyInstaller','--noconfirm','--windowed','--onefile','--name',$program,
    '--distpath',$package,'--workpath',$work,'--specpath',$work,
    '--icon',(Join-Path $source 'installer.ico'),'--version-file',(Join-Path $source 'windows-version.txt'),
    '--add-data',"$(Join-Path $source 'replay-recipe.json');.",
    # The window and taskbar icon (installer.set_window_icon); --icon only sets the program file's.
    '--add-data',"$(Join-Path $source 'installer.ico');.",(Join-Path $source 'installer.py'))
& $Python @buildArgs
if ($LASTEXITCODE) { throw 'PyInstaller failed.' }

# Boot the packaged Tk runtime with no external Python or loose Tcl scripts.
$check = Start-Process -FilePath (Join-Path $package "$program.exe") -ArgumentList '--tk-check' -WindowStyle Hidden -PassThru
if (-not $check.WaitForExit(60000)) {
    $check.Kill()
    throw 'Packaged Tk startup timed out.'
}
if ($check.ExitCode -ne 0) { throw 'Packaged Tk startup failed.' }

$utf8 = [Text.UTF8Encoding]::new($false)
$launcherSource = Join-Path $source '..\package\files\scripts'
$launcherDestination = New-Item -ItemType Directory -Path (Join-Path $package 'launcher')
$launcherExe = Join-Path $launcherDestination.FullName 'BotFLauncher.exe'
$compiler = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $compiler /nologo /target:winexe /platform:x64 /optimize+ "/win32icon:$source\installer.ico" "/out:$launcherExe" /r:System.Runtime.Serialization.dll,System.IO.Compression.dll,System.IO.Compression.FileSystem.dll "$source\Updates.cs" "$source\Launcher.cs" "$launcherSource\PlayerInstance.cs"
if ($LASTEXITCODE) { throw 'Launcher compilation failed.' }
if ($RequireSigned -or $SignFile) {
    foreach ($exe in $launcherExe, (Join-Path $package "$program.exe")) {
        if ($SignFile) { & $SignFile $exe }
        if ((Get-AuthenticodeSignature -LiteralPath $exe).Status -ne 'Valid') {
            throw "Missing or invalid signature on $exe"
        }
    }
} else {
    Write-Warning 'Unsigned preview build. Do not describe this package as signed.'
}
foreach ($name in 'launcher.ps1','common.ps1','detect.ps1','PlayerInstance.cs','orbital-dock.jpg') {
    Copy-Item -LiteralPath (Join-Path $launcherSource $name) -Destination $launcherDestination.FullName
}
[IO.File]::WriteAllText((Join-Path $package 'archive-catalog.json'),
    (ConvertTo-Json -InputObject @($catalog) -Depth 16), $utf8)
& (Join-Path $source 'write-download-guide.ps1') -Catalog (Join-Path $package 'archive-catalog.json') -OutputPath (Join-Path $package 'DOWNLOAD-GUIDE.txt')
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
[IO.File]::WriteAllLines((Join-Path $package 'ENGINE-SHA256.txt'), @("$engineDigest  engine.zip"), $utf8)
@{
    commit = $EngineCommit.ToLowerInvariant()
    engine_sha256 = $actualEngineHash.ToLowerInvariant()
    package_sha256 = $engineDigest
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $package 'engine-provenance.json') -Encoding ASCII
$start = Join-Path $package 'START-HERE.txt'
$instructions = [IO.File]::ReadAllText($start).Replace('@ENGINE_COMMIT@', $EngineCommit.ToLowerInvariant())
[IO.File]::WriteAllText($start, $instructions, $utf8)

$zip = Join-Path $output $ZipName
[IO.Compression.ZipFile]::CreateFromDirectory($package, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)
$zipDigest = Get-FileHash -LiteralPath $zip -Algorithm SHA256
[IO.File]::WriteAllLines("$zip.sha256", @("$($zipDigest.Hash.ToLowerInvariant())  $ZipName"), $utf8)
$zipDigest
"Bundled $($approved.Count) archives of $($catalog.Count) inputs."
