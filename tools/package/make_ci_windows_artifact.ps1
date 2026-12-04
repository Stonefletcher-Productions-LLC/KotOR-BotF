param(
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{40}$')][string]$Commit,
    [Parameter(Mandatory)][string]$Out,
    [string]$Bin = ""
)

$ErrorActionPreference = "Stop"
$repo = Resolve-Path (Join-Path $PSScriptRoot "../..")
$head = git -C $repo rev-parse HEAD
if ($LASTEXITCODE -ne 0 -or $head -cne $Commit) {
    throw "Expected source commit $Commit but found $head"
}
if (-not $Bin) { $Bin = Join-Path $repo "build/bin" }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
$cache = Get-Content -LiteralPath (Join-Path (Split-Path -Parent $Bin) "CMakeCache.txt")
foreach ($setting in "CMAKE_BUILD_TYPE:STRING=Release", "VCPKG_TARGET_TRIPLET:STRING=x64-windows", "REONE_NETWORK:BOOL=ON") {
    if ($setting -cnotin $cache) { throw "Expected CMake setting $setting" }
}
$Out = (New-Item -ItemType Directory -Force -Path $Out).FullName
$smokeRoot = Join-Path $Out "smoke"
if (Test-Path -LiteralPath $smokeRoot) { throw "Choose a fresh output directory for the runtime smoke test" }
$release = "BoTF-Windows-$Commit"
$packageName = "KotOR-Coop-$release"
$testedEngineHash = (Get-FileHash -LiteralPath (Join-Path $Bin "engine.exe")).Hash
& (Join-Path $PSScriptRoot "make_tester_package.ps1") -Bin $Bin -Out $Out -Release $release

$zip = Join-Path $Out "$packageName.zip"
Expand-Archive -LiteralPath $zip -DestinationPath $smokeRoot
$runtime = Join-Path $smokeRoot $packageName
$engine = Join-Path $runtime "engine.exe"
if ((Get-FileHash -LiteralPath $engine).Hash -ne $testedEngineHash) {
    throw "Packaged engine differs from the tested engine"
}
$process = Start-Process -FilePath $engine -ArgumentList "--help" -WorkingDirectory $runtime -WindowStyle Hidden -PassThru
if (-not $process.WaitForExit(30000)) {
    $process.Kill()
    throw "Packaged engine did not exit after --help"
}
if ($process.ExitCode -ne 0) {
    throw "Packaged engine --help failed with exit code $($process.ExitCode)"
}

$zipHash = (Get-FileHash -LiteralPath $zip).Hash
Set-Content -LiteralPath "$zip.sha256" -Value "$zipHash  $packageName.zip" -Encoding ascii
[ordered]@{
    commit = $Commit
    configuration = "Release"
    triplet = "x64-windows"
    package = "$packageName.zip"
    package_sha256 = $zipHash
    engine_sha256 = $testedEngineHash
    workflow_run_id = $env:GITHUB_RUN_ID
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Out "runtime-manifest.json") -Encoding ascii
