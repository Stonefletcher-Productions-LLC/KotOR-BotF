<#
.SYNOPSIS
  Fast Release build of reone: Ninja + sccache (shared cache) + the existing PCH.
.DESCRIPTION
  Enters the Visual Studio x64 developer environment, configures a separate
  build directory (default <repo>\build-ninja) with the vcpkg toolchain, builds
  and runs shaderpack (the create_shaderpack target does that as part of ALL).
  The MSBuild flow (cmake -S . -B build + cmake --build build --config Release)
  is untouched and still works.

  Default mode is sccache + no PCH (a warm shared cache beats the PCH: a fresh
  worktree rebuilds almost entirely from cache). -NoCache gives Ninja + PCH,
  the fastest mode when only one tree is built and there is no warm cache.

  Binaries land in <BuildDir>\bin  (engine.exe, tests.exe, texgen.exe,
  shaderpack.exe, shaderpack.erf, ...). Probes take --bin <BuildDir>\bin.

  The shared build lock (E:\kotor-coop\eval\tools\buildlock.ps1) is taken for the
  duration of the build and released in a finally block, so two builds never run
  at once. Re-entrant: a caller that already holds the lock under the same
  -LockOwner name (default build-<worktree folder>) is not blocked and does not
  release it. -NoLock skips the lock; a missing lock script is reported and the
  build goes ahead. create_shaderpack is added to -Target whenever engine is
  built (without shaderpack.erf the engine exits with code 3).

.EXAMPLE
  powershell -File tools\dev\build.ps1                       # build everything
  powershell -File tools\dev\build.ps1 -Target tests,engine  # subset
  powershell -File tools\dev\build.ps1 -NoCache -Clean       # cold, uncached
#>
param(
    [string]$BuildDir = "build-ninja",
    [string]$Config = "Release",
    [string[]]$Target = @(),
    [int]$Jobs = 0,                 # 0 = ninja default (cores + 2); use e.g. 6 when other worktrees build too
    [switch]$NoCache,               # do not use sccache (PCH then stays on)
    [switch]$NoPch,                 # no precompiled header (default when the cache is on: sccache cannot cache PCH compiles)
    [switch]$Pch,                   # force the PCH on together with the cache (cache then misses)
    [switch]$Clean,                 # delete the build dir first
    [switch]$ConfigureOnly,
    [string]$Root = "E:\kotor-coop",
    [string]$LockOwner = "",        # shared build lock owner; default build-<worktree folder name>
    [switch]$NoLock                 # emergencies only: build without taking the shared build lock
)
$ErrorActionPreference = "Stop"
$Target = @($Target | ForEach-Object { $_ -split "," } | Where-Object { $_ })   # -File passes a,b as one string
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not [System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir = Join-Path $repo $BuildDir }
# -Clean deletes this folder, so it must be a real build folder: not empty, not
# the repo, not a folder that contains the repo and not a drive root.
if ($Clean) {
    $cleanDir = if ($BuildDir.Trim()) { [System.IO.Path]::GetFullPath($BuildDir).TrimEnd('\', '/') } else { "" }
    $repoDir = [System.IO.Path]::GetFullPath($repo).TrimEnd('\', '/')
    if (-not $cleanDir -or $cleanDir -eq [System.IO.Path]::GetPathRoot($repoDir).TrimEnd('\', '/') -or
            "$repoDir\".StartsWith("$cleanDir\", [System.StringComparison]::OrdinalIgnoreCase) -or
            -not [System.IO.Path]::GetFileName($cleanDir)) {
        throw "Refusing -Clean: -BuildDir '$BuildDir' resolves to '$cleanDir', which is not a separate build folder."
    }
}

if ($Target -contains "engine" -and $Target -notcontains "create_shaderpack") { $Target += "create_shaderpack" }

# Shared build lock (one build or tests.exe on the PC at a time); see eval\tools\buildlock.ps1
if (-not $LockOwner) { $LockOwner = "build-" + (Split-Path $repo -Leaf) }
$lockScript = Join-Path $Root "eval\tools\buildlock.ps1"
$lockFile = Join-Path $Root "build.lock"
$tookLock = $false
if ($NoLock) {
    "build lock: skipped (-NoLock)"
} elseif (-not (Test-Path $lockScript)) {
    "build lock: $lockScript not found, building without the lock"
} elseif ((Test-Path $lockFile) -and ((Get-Content $lockFile -Raw) -like "$LockOwner *")) {
    "build lock: already held by $LockOwner, not re-acquiring"
} else {
    & $lockScript -Acquire -Owner $LockOwner
    $tookLock = $true
}

try {
    $vs = "C:\Program Files\Microsoft Visual Studio\18\Community"
    $ninjaDir = "$Root\tools\vcpkg\downloads\tools\ninja-1.13.2-windows"
    $sccacheDir = "$Root\tools\sccache-v0.19.0-x86_64-pc-windows-msvc"
    $toolchain = "$Root/tools/vcpkg/scripts/buildsystems/vcpkg.cmake"

    # VS x64 environment (vcvars64 via the dev shell script; not interactive)
    & "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
    $env:PATH = "$ninjaDir;$env:PATH"

    # shared compile cache for every worktree
    $useCache = -not $NoCache
    if ($useCache) {
        $env:SCCACHE_DIR = "$Root\cache\sccache"
        $env:SCCACHE_CACHE_SIZE = "30G"
        $env:REONE_SCCACHE_DIR = $sccacheDir
        New-Item -ItemType Directory -Force $env:SCCACHE_DIR | Out-Null
    }

    $usePch = if ($Pch) { $true } elseif ($NoPch) { $false } else { -not $useCache }

    if ($Clean -and (Test-Path -LiteralPath $BuildDir)) { Remove-Item -LiteralPath $BuildDir -Recurse -Force }

    $cfg = @("-S", $repo, "-B", $BuildDir, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=$Config",
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DVCPKG_TARGET_TRIPLET=x64-windows",
        "-DVCPKG_MANIFEST_MODE=OFF", "-DVCPKG_INSTALLED_DIR=$Root/tools/vcpkg/installed",
        "-DBUILD_LAUNCHER=OFF", "-DBUILD_TOOLKIT=OFF", "-DBUILD_TESTS=ON", "-DBUILD_TEXGEN=ON",
        "-DENABLE_MOVIE=ON", "-DREONE_NETWORK=ON",
        "-DREONE_PCH=$(if ($usePch) {'ON'} else {'OFF'})",
        "-DREONE_COMPILER_CACHE=$(if ($useCache) {'ON'} else {'OFF'})")
    & cmake @cfg
    if ($LASTEXITCODE -ne 0) { throw "configure failed" }
    if ($ConfigureOnly) { exit 0 }

    # One-time migration per build dir: objects built before tools/dev/sccache_wrap.py existed (or by an older build.ps1)
    # may carry another worktree's header paths in .ninja_deps. Delete them so ninja redoes them (a cache hit, now with
    # this tree's paths). New hits are fixed at compile time by the wrapper (see CMakeLists.txt).
    $marker = Join-Path $BuildDir ".depsfix-v1"
    if ($useCache -and -not (Test-Path $marker) -and (Test-Path (Join-Path $BuildDir ".ninja_deps"))) {
        $sw0 = [Diagnostics.Stopwatch]::StartNew()
        $allowed = @($repo, "$Root/tools", $vs, "C:\Program Files", "C:\Program Files (x86)", "C:\Windows") |
            ForEach-Object { ([System.IO.Path]::GetFullPath($_)).TrimEnd([char]92) + [char]92 }
        $bdFull = [System.IO.Path]::GetFullPath($BuildDir)
        $stale = New-Object System.Collections.Generic.List[string]
        $cur = $null; $curBad = $false; $seen = @{}
        foreach ($line in (& ninja -C $BuildDir -t deps 2>$null)) {
            if ($line.Length -eq 0) { continue }
            if ($line[0] -ne ' ') {
                if ($curBad -and $cur) { $stale.Add($cur) }
                $i = $line.IndexOf(": #deps"); $cur = if ($i -gt 0) { $line.Substring(0, $i) } else { $null }; $curBad = $false
            } elseif ($cur -and -not $curBad) {
                $full = [System.IO.Path]::GetFullPath([System.IO.Path]::Combine($bdFull, $line.Trim()))
                $dir = $full.Substring(0, $full.LastIndexOf([char]92) + 1)
                if (-not $seen.ContainsKey($dir)) {
                    $ok = $false
                    foreach ($a in $allowed) { if ($dir.StartsWith($a, [StringComparison]::OrdinalIgnoreCase)) { $ok = $true; break } }
                    $seen[$dir] = $ok
                }
                if (-not $seen[$dir]) { $curBad = $true }
            }
        }
        if ($curBad -and $cur) { $stale.Add($cur) }
        foreach ($o in $stale) { Remove-Item -Force -ErrorAction SilentlyContinue ([System.IO.Path]::Combine($bdFull, $o)) }
        Set-Content -Path $marker -Value "foreign-path deps purged"
        "foreign-path deps: removed $($stale.Count) object(s) to redo from cache ({0:n1} s)" -f $sw0.Elapsed.TotalSeconds
    }

    $sw = [Diagnostics.Stopwatch]::StartNew()
    $b = @("--build", $BuildDir)
    if ($Target.Count) { $b += @("--target") + $Target }
    if ($Jobs -gt 0) { $b += @("--parallel", $Jobs) } else { $b += "--parallel" }
    & cmake @b
    $code = $LASTEXITCODE
    $sw.Stop()
    if ($useCache) { & "$sccacheDir\sccache.exe" --show-stats | Select-String "Compile requests|Cache hits  |Cache misses  |Non-cacheable" }
    "build $(if($code -eq 0){'OK'}else{'FAILED'}) in {0:n0} s -> {1}\bin" -f $sw.Elapsed.TotalSeconds, $BuildDir
    exit $code
} finally {
    if ($tookLock) { & $lockScript -Release -Owner $LockOwner }
}
