<#
Build the tester's portable co-op package: a zip with engine.exe, the DLLs
it needs, the launch scripts (Setup, Host, Join, ReportBug) and NO game
files. The zip is made locally only; nothing is uploaded or sent.

    powershell -ExecutionPolicy Bypass -File tools\package\make_tester_package.ps1
        [-Bin build\bin] [-Out build\package] [-Server coop.example.org:27200] [-AutoLevelNpcs]

-Server is the join-code service address baked into coop-defaults.cfg
(Setup copies it into the tester's reone.cfg). Leave it out until the owner
has a public host: the package then plays by ip:port only.
-Release names a release (the folder and zip become KotOR-Coop-<release>).
-AutoLevelNpcs turns the Auto Level Up NPCs game option on by default: it is
written to coop-defaults.cfg as [Game Options] "Auto Level Up NPCs=1", and
Setup / the launcher put it into reone.cfg only when the player's reone.cfg
does not set it yet, so a player who turned it off keeps it off.
#>
param(
    [string]$Bin = "",
    [string]$Out = "",
    [string]$Server = "",
    [string]$Release = "",
    [switch]$AutoLevelNpcs
)
$ErrorActionPreference = "Stop"
$repo = Resolve-Path (Join-Path $PSScriptRoot "..\..")
if (-not $Bin) { $Bin = Join-Path $repo "build\bin" }
if (-not $Out) { $Out = Join-Path $repo "build\package" }
# Zip entry names are cut from full paths below, so -Out must be absolute too.
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$files = Join-Path $PSScriptRoot "files"

# With $ErrorActionPreference = "Stop", any git stderr (no .git folder, "dubious
# ownership", git not installed) would throw before the date fallback below.
$version = try { & git -C $repo describe --always --dirty 2>$null } catch { $null }
if (-not $version) { $version = Get-Date -Format "yyyyMMdd" }
$name = if ($Release) { "KotOR-Coop-$Release" } else { "kotor-coop-tester-$version" }
$stage = Join-Path $Out $name
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null

# The engine and what it loads at run time. Test-only DLLs stay out.
Copy-Item (Join-Path $Bin "engine.exe") $stage
# The shader pack is rebuilt from glsl/ every time so multi-config builds never ship stale shaders.
$shaderpackExe = Join-Path $Bin "shaderpack.exe"
if (-not (Test-Path $shaderpackExe)) { throw "shaderpack.exe not found in $Bin" }
& $shaderpackExe (Join-Path $repo "glsl") $stage
if ($LASTEXITCODE -ne 0 -or -not (Test-Path (Join-Path $stage "shaderpack.erf")) -or (Get-Item (Join-Path $stage "shaderpack.erf")).Length -eq 0) { throw "shaderpack.exe failed" }
Copy-Item (Join-Path $stage "shaderpack.erf") (Join-Path $Bin "shaderpack.erf") -Force
Get-ChildItem $Bin -Filter "*.dll" | Where-Object { $_.Name -notmatch '^(gtest|gmock|wxbase|wxmsw)' } | Copy-Item -Destination $stage
if (-not (Test-Path (Join-Path $stage "GameNetworkingSockets.dll"))) {
    throw "GameNetworkingSockets.dll not found in $Bin (co-op transport requires REONE_HAVE_GNS=ON)"
}

# The NSS compiler is a developer tool, never part of the player package. texgen ships: the launcher's
# "Generate enhanced textures" button runs it, and it only reads the player's own game files.
Get-ChildItem $stage -Recurse -File | Where-Object { $_.Name -match 'nsscomp' } | Remove-Item -Force
$texgenExe = Join-Path $Bin "texgen.exe"
if (-not (Test-Path $texgenExe)) { throw "texgen.exe not found in $Bin (build with BUILD_TEXGEN=ON)" }
Copy-Item $texgenExe $stage

# The Visual C++ runtime, app-local (Microsoft allows redistributing the
# Redist folder's DLLs), so the tester needs no installer.
#
# It must match the toolset the engine was built with. A mismatched app-local
# msvcp140.dll/vcruntime140*.dll shadows the newer system runtime and the
# engine dies on startup (0xC0000005). VS's own folder search is alphabetical,
# not by version: it picked VS2019's VC142 runtime for a VC145 build once.
#
# The engine's imports name the toolset: boost_program_options-vc145-mt-x64...
# says vc145, so ask for that CRT first and fall back to the newest.
$engine = Join-Path $Bin "engine.exe"
$toolset = $null
$crtArch = "x64"
if (Test-Path $engine) {
    $bytes = [System.IO.File]::ReadAllBytes($engine)
    if ($bytes.Length -ge 0x40 -and $bytes[0] -eq 0x4D -and $bytes[1] -eq 0x5A) {
        $peOff = [BitConverter]::ToInt32($bytes, 0x3C)
        if ($peOff -ge 0 -and ($peOff + 6) -le $bytes.Length) {
            $machine = [BitConverter]::ToUInt16($bytes, $peOff + 4)
            if ($machine -eq 0xAA64) { $crtArch = "arm64" }
        }
    }
    $text = [System.Text.Encoding]::ASCII.GetString($bytes)
    $m = [regex]::Match($text, 'boost_program_options-vc(\d{3})-')
    if ($m.Success) { $toolset = "VC$($m.Groups[1].Value)" }
}
$vsRoots = @("$env:ProgramFiles\Microsoft Visual Studio", "${env:ProgramFiles(x86)}\Microsoft Visual Studio")
$candidates = foreach ($root in $vsRoots) {
    if (-not (Test-Path $root)) { continue }
    Get-ChildItem $root -Recurse -Directory -Filter "Microsoft.VC*.CRT" -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match "\\Redist\\MSVC\\[^\\]+\\$crtArch\\" } |
        Select-Object -ExpandProperty FullName
}
$crt = $null
if ($toolset) {
    $crt = $candidates | Where-Object { $_ -match "Microsoft\.$toolset\.CRT$" } | Sort-Object -Descending | Select-Object -First 1
}
if (-not $crt) {
    # No match (or no engine yet): the newest runtime works for older builds,
    # never the other way round.
    $crt = $candidates | Sort-Object -Descending | Select-Object -First 1
    if ($toolset -and $crt) {
        Write-Warning "No $toolset runtime found: using $crt, which may not match the engine's toolset."
    }
}
if ($crt) {
    Get-ChildItem $crt -Filter "*.dll" | Copy-Item -Destination $stage
    Write-Host "C++ runtime from $crt"
} else {
    Write-Warning "No Visual C++ Redist folder found: the tester needs the VC++ 2015-2026 x64 runtime installed."
}
# A CRT DLL copied from Bin (a developer's build folder) would win over the one
# chosen above and can be the wrong version; the redist folder is the source.
$binCrt = Get-ChildItem $Bin -Filter "*.dll" | Where-Object { $_.Name -match '^(msvcp140|vcruntime140|concrt140|vccorlib140)' }
if ($binCrt -and $crt) {
    Write-Host "note: Bin also has CRT DLLs; the redist copies stay authoritative"
    Get-ChildItem $crt -Filter "*.dll" | ForEach-Object { Copy-Item $_.FullName (Join-Path $stage $_.Name) -Force }
}

Copy-Item (Join-Path $files "*") $stage -Recurse
Copy-Item -LiteralPath (Join-Path $repo "COPYING"), (Join-Path $repo "CONTRIBUTORS"), (Join-Path $repo "AUTHORS.md") -Destination $stage
$licensesDir = Join-Path $stage "licenses"
New-Item -ItemType Directory -Force $licensesDir | Out-Null
$thirdPartyLicenses = @{
    "dearimgui-LICENSE.txt" = "extern\dearimgui\LICENSE.txt"
    "glm-copying.txt"       = "extern\glm\copying.txt"
    "bcenc-LICENSE.txt"     = "extern\bcenc\LICENSE"
    "miniupnpc-LICENSE.txt" = "tools\package\miniupnpc-LICENSE.txt"
}
foreach ($entry in $thirdPartyLicenses.GetEnumerator()) {
    $src = Join-Path $repo $entry.Value
    if (Test-Path $src) { Copy-Item -LiteralPath $src -Destination (Join-Path $licensesDir $entry.Key) }
}
$defaults = @("# Written by make_tester_package.ps1. Setup copies coop-server into reone.cfg;",
    "# a [Section] key below is copied only when reone.cfg does not set it yet.")
# Top-level keys first: a key after a [Section] header belongs to that section.
if ($Server) { $defaults += "coop-server=$Server" }
if ($AutoLevelNpcs) { $defaults += @("", "[Game Options]", "Auto Level Up NPCs=1") }
Set-Content -Path (Join-Path $stage "coop-defaults.cfg") -Value $defaults -Encoding ascii
$versionLines = @()
if ($Release) { $versionLines += "release $Release" }
Set-Content -Path (Join-Path $stage "VERSION.txt") -Value ($versionLines + @("build $version", "made $(Get-Date -Format s)",
    ("engine.exe sha256 " + (Get-FileHash (Join-Path $stage "engine.exe") -Algorithm SHA256).Hash))) -Encoding ascii

# Guard: no game file may be in the package. Game data types by extension,
# and anything named like an install's key files.
$gameTypes = '\.(bif|key|tlk|rim|mod|erf|sav|tpc|tga|dds|txi|2da|mdl|mdx|wok|pwk|dwk|lyt|vis|git|are|ifo|dlg|ncs|nss|utc|utd|utp|uti|utm|ute|uts|utt|utw|jrl|fac|gui|ssf|wav|mp3|bik|lip)$'
$bad = Get-ChildItem $stage -Recurse -File | Where-Object {
    ($_.Name -match $gameTypes -and $_.Name -ne "shaderpack.erf") -or $_.Name -in @("chitin.key", "dialog.tlk", "swkotor.exe", "swkotor2.exe")
}
if ($bad) {
    $bad | ForEach-Object { Write-Error "game file in the package: $($_.FullName)" }
    throw "package refused: it would contain game files"
}
# shaderpack.erf is reone's own shader archive, built from glsl/ in this repo.
$foreign = Get-ChildItem $stage -Recurse -File | Where-Object { $_.Length -gt 200MB }
if ($foreign) { throw "unexpectedly large file in the package: $($foreign.Name)" }

$zip = Join-Path $Out "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
# Entries are named with forward slashes by hand: Windows PowerShell's
# Compress-Archive and ZipFile both write backslashes, which unzip tools mangle.
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in Get-ChildItem $stage -Recurse -File) {
        $entry = $name + "/" + ($file.FullName.Substring($stage.Length + 1) -replace '\\', '/')
        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $entry, [System.IO.Compression.CompressionLevel]::Optimal)
    }
} finally { $archive.Dispose() }
$size = [math]::Round((Get-Item $zip).Length / 1MB, 1)
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash
Write-Host "Package: $zip ($size MB, sha256 $hash)"
Get-ChildItem $stage -Recurse -File | ForEach-Object { $_.FullName.Substring($stage.Length + 1) }
