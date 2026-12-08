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

  Tools are found on the machine rather than assumed:
  - Visual Studio: -VsPath, else vswhere (any edition, including Build Tools).
  - Dependencies: the -Root layout (<Root>\tools\vcpkg with installed ports,
    ninja and sccache) when it exists. Otherwise a prebuilt dependency folder
    (-DepsDir, else $env:REONE_DEPS_DIR, else <main checkout>\build-paired\deps)
    holding vcpkg_installed, local-openal, local-sdl, local-gns and
    boost-stacktrace, configured through Visual Studio's bundled vcpkg toolchain.
    Its runtime DLLs are copied into <BuildDir>\bin so tests.exe and engine.exe
    start without PATH changes.
  - sccache is used when found (-Root tools or PATH); otherwise the build falls
    back to Ninja + PCH. Movie playback is built only when FFmpeg is installed.

  The shared build lock is taken for the duration of the build, so two builds
  never run at once: the -Root lock script (<Root>\eval\tools\buildlock.ps1)
  when present, otherwise a machine-wide named mutex. Re-entrant: a caller that
  already holds the lock under the same -LockOwner name (default
  build-<worktree folder>) is not blocked and does not release it. -NoLock skips
  the lock. create_shaderpack is added to -Target whenever engine is built
  (without shaderpack.erf the engine exits with code 3).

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
    [string]$Root = $(if ($env:REONE_DEV_ROOT) { $env:REONE_DEV_ROOT } else { "E:\kotor-coop" }),
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",
    [string]$VsPath = "",           # Visual Studio install; default: vswhere's latest with the C++ tools for -Arch
    [string]$DepsDir = "",          # prebuilt deps when <Root>\tools\vcpkg is absent; see .DESCRIPTION
    [string]$LockOwner = "",        # shared build lock owner; default build-<worktree folder name>
    [switch]$NoLock                 # emergencies only: build without taking the shared build lock
)
$ErrorActionPreference = "Stop"
$Target = @($Target | ForEach-Object { $_ -split "," } | Where-Object { $_ })   # -File passes a,b as one string
$repo = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$triplet = "$Arch-windows"
$vsComponent = if ($Arch -eq "arm64") { "Microsoft.VisualStudio.Component.VC.Tools.ARM64" } else { "Microsoft.VisualStudio.Component.VC.Tools.x86.x64" }
$rootQual = Split-Path -Path $Root -Qualifier -ErrorAction SilentlyContinue
$rootDriveExists = [bool]($rootQual -and (Test-Path -LiteralPath "$rootQual\"))
$rootExists = $rootDriveExists -and (Test-Path -LiteralPath $Root)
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
$lockScript = if ($rootDriveExists) { Join-Path $Root "eval\tools\buildlock.ps1" } else { $null }
$lockFile = if ($rootDriveExists) { Join-Path $Root "build.lock" } else { $null }
$tookLock = $false
$mutex = $null
if ($NoLock) {
    "build lock: skipped (-NoLock)"
} elseif ($env:REONE_BUILD_LOCK_OWNER -eq $LockOwner) {
    "build lock: already held by $LockOwner, not re-acquiring"
} elseif ($lockScript -and (Test-Path $lockScript)) {
    if ((Test-Path $lockFile) -and ((Get-Content $lockFile -Raw) -like "$LockOwner *")) {
        "build lock: already held by $LockOwner, not re-acquiring"
    } else {
        & $lockScript -Acquire -Owner $LockOwner
        $tookLock = $true
    }
} else {
    # No lock script on this machine: a named mutex serialises builds across
    # processes and is released by Windows if this process dies.
    $mutex = New-Object System.Threading.Mutex($false, "Global\reone-build-lock")
    $waited = $false
    try {
        while (-not $mutex.WaitOne([TimeSpan]::FromSeconds(30))) {
            if (-not $waited) { "build lock: another build is running, waiting..."; $waited = $true }
        }
    } catch [System.Threading.AbandonedMutexException] { }   # previous holder died; the lock is ours now
    "build lock: taken by $LockOwner (machine mutex)"
    $tookLock = $true
}
if ($tookLock) { $env:REONE_BUILD_LOCK_OWNER = $LockOwner }   # child build.ps1 calls see it as held

try {
    # Visual Studio (any edition with the C++ tools for -Arch)
    $vs = $VsPath
    if (-not $vs) {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path $vswhere) {
            $vs = & $vswhere -latest -prerelease -products * -requires $vsComponent -property installationPath |
                Select-Object -First 1
        }
    }
    if (-not $vs -or -not (Test-Path "$vs\Common7\Tools\Launch-VsDevShell.ps1")) {
        throw "Visual Studio with the C++ $Arch tools ($vsComponent) was not found; pass -VsPath <install folder>"
    }
    "Visual Studio: $vs ($Arch)"

    # Dependencies: explicit -DepsDir takes precedence, else -Root\tools\vcpkg (with installed ports), else prebuilt deps folder
    $rootVcpkg = if ($rootDriveExists) { Join-Path $Root "tools\vcpkg" } else { $null }
    $useRoot = (-not $DepsDir) -and $rootVcpkg -and (Test-Path "$rootVcpkg\scripts\buildsystems\vcpkg.cmake") -and (Test-Path "$rootVcpkg\installed\$triplet")
    $useToolchain = $true
    $toolchain = $null
    $installed = $null
    $prefixDir = $null
    $depArgs = @()
    $dllDirs = @()
    $ninjaDir = $null
    if ($useRoot) {
        $toolchain = "$rootVcpkg/scripts/buildsystems/vcpkg.cmake"
        $installed = "$Root/tools/vcpkg/installed"
        $prefixDir = "$Root\tools\vcpkg\installed\$triplet"
        $ninjaDir = "$Root\tools\vcpkg\downloads\tools\ninja-1.13.2-windows"
    } else {
        if (-not $DepsDir) { $DepsDir = $env:REONE_DEPS_DIR }
        if (-not $DepsDir) {
            # the main checkout (shared by every worktree) keeps the prebuilt deps
            $common = (& git -C $repo rev-parse --path-format=absolute --git-common-dir 2>$null)
            if ($common) { $DepsDir = Join-Path (Split-Path $common -Parent) "build-paired\deps" }
        }
        if (-not $DepsDir -or -not (Test-Path -LiteralPath $DepsDir)) {
            throw "No dependencies found: neither $rootVcpkg\installed\$triplet nor a deps folder ('$DepsDir'). Pass -Root or -DepsDir, or set REONE_DEPS_DIR."
        }
        $DepsDir = (Resolve-Path -LiteralPath $DepsDir).Path
        $d = $DepsDir -replace '\\', '/'
        if (Test-Path -LiteralPath "$DepsDir\vcpkg_installed") {
            # Legacy build-paired\deps layout (vcpkg_installed + local-openal/sdl/gns + boost-stacktrace)
            $toolchain = "$($vs -replace '\\', '/')/VC/vcpkg/scripts/buildsystems/vcpkg.cmake"
            $installed = "$d/vcpkg_installed"
            $prefixDir = "$DepsDir\vcpkg_installed\$triplet"
            $sdlDir = Get-ChildItem "$DepsDir\local-sdl" -Directory -Filter "SDL3-*" -ErrorAction SilentlyContinue |
                Sort-Object Name -Descending | Select-Object -First 1 | ForEach-Object { $_.FullName }
            foreach ($p in @("$DepsDir\local-openal", "$DepsDir\local-gns", $sdlDir)) {
                if (-not $p -or -not (Test-Path $p)) { throw "Deps folder $DepsDir is missing $p" }
            }
            $s = $sdlDir -replace '\\', '/'
            $depArgs = @("-DOpenAL_DIR=$d/local-openal", "-DSDL3_DIR=$s/cmake", "-DGameNetworkingSockets_DIR=$d/local-gns",
                "-DCMAKE_CXX_FLAGS=/DWIN32 /D_WINDOWS /GR /EHsc /I$d/boost-stacktrace/include /I$installed/$triplet/include/AL")
            $dllDirs = @("$DepsDir\vcpkg_installed\$triplet\bin", "$DepsDir\local-openal", "$DepsDir\local-gns", "$sdlDir\lib\$Arch")
            "Dependencies (legacy deps): $DepsDir"
        } elseif ((Test-Path -LiteralPath "$DepsDir\installed\$triplet") -or ((Test-Path -LiteralPath "$DepsDir\include") -and (Test-Path -LiteralPath "$DepsDir\share"))) {
            # Bare prebuilt vcpkg root or installed\<triplet> prefix (e.g. C:\vcpkg or C:\DevWork\tools\rig-vcpkg)
            $prefixDir = if (Test-Path -LiteralPath "$DepsDir\installed\$triplet") { "$DepsDir\installed\$triplet" } else { $DepsDir }
            if ((Test-Path -LiteralPath "$DepsDir\scripts\buildsystems\vcpkg.cmake") -and (Test-Path -LiteralPath "$DepsDir\installed\$triplet")) {
                $toolchain = "$d/scripts/buildsystems/vcpkg.cmake"
                $installed = "$d/installed"
            } else {
                $useToolchain = $false
                $pSlash = $prefixDir -replace '\\', '/'
                $depArgs = @("-DCMAKE_PREFIX_PATH=$pSlash")
                if (Test-Path -LiteralPath "$prefixDir\share\ffmpeg\FindFFMPEG.cmake") {
                    $depArgs += "-DCMAKE_MODULE_PATH=$pSlash/share/ffmpeg"
                }
            }
            if (Test-Path -LiteralPath "$prefixDir\bin") { $dllDirs = @("$prefixDir\bin") }
            "Dependencies (vcpkg prefix): $prefixDir"
        } else {
            throw "No dependencies found in '$DepsDir' for triplet '$triplet' (expected vcpkg_installed, installed\$triplet, or a direct prefix with include/ and share/)."
        }
    }
    $haveFfmpeg = [bool]($prefixDir -and (Test-Path -LiteralPath "$prefixDir\include\libavcodec"))
    if (-not $haveFfmpeg) { "FFmpeg not installed: building without movie playback" }

    # VS developer environment (not interactive). Prepend VS Installer to PATH so Launch-VsDevShell finds vswhere cleanly.
    $vsInstallerDir = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer"
    if ((Test-Path -LiteralPath $vsInstallerDir) -and ($env:PATH -notlike "*$vsInstallerDir*")) {
        $env:PATH = "$vsInstallerDir;$env:PATH"
    }
    if ($Arch -eq "arm64") {
        # Launch-VsDevShell.ps1's -HostArch ValidateSet only accepts x86/amd64; omitting it selects HostARM64 natively on ARM64 Windows.
        & "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch arm64 -SkipAutomaticLocation | Out-Null
    } else {
        & "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
    }
    if ($ninjaDir -and (Test-Path $ninjaDir)) { $env:PATH = "$ninjaDir;$env:PATH" }

    # shared compile cache for every worktree, when sccache is available
    $useCache = -not $NoCache
    $sccacheExe = $null
    if ($useCache) {
        $sccacheDir = if ($rootDriveExists) { "$Root\tools\sccache-v0.19.0-x86_64-pc-windows-msvc" } else { $null }
        if ($sccacheDir -and (Test-Path "$sccacheDir\sccache.exe")) { $sccacheExe = "$sccacheDir\sccache.exe" }
        else { $cmd = Get-Command sccache -ErrorAction SilentlyContinue; if ($cmd) { $sccacheExe = $cmd.Source; $sccacheDir = Split-Path $sccacheExe } }
        if (-not $sccacheExe) {
            "sccache not found: building without the compile cache (Ninja + PCH)"
            $useCache = $false
        } else {
            if (-not $env:SCCACHE_DIR) {
                $env:SCCACHE_DIR = if ($rootExists) { "$Root\cache\sccache" } else { Join-Path $env:LOCALAPPDATA "reone\sccache" }
            }
            $env:SCCACHE_CACHE_SIZE = "30G"
            $env:REONE_SCCACHE_DIR = $sccacheDir
            New-Item -ItemType Directory -Force $env:SCCACHE_DIR | Out-Null
        }
    }

    $usePch = if ($Pch) { $true } elseif ($NoPch) { $false } else { -not $useCache }

    if ($Clean -and (Test-Path -LiteralPath $BuildDir)) { Remove-Item -LiteralPath $BuildDir -Recurse -Force }

    $cfg = @("-S", $repo, "-B", $BuildDir, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=$Config")
    if ($useToolchain) {
        $cfg += @("-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DVCPKG_TARGET_TRIPLET=$triplet",
            "-DVCPKG_MANIFEST_MODE=OFF", "-DVCPKG_INSTALLED_DIR=$installed")
    }
    $cfg += @("-DBUILD_LAUNCHER=OFF", "-DBUILD_TOOLKIT=OFF", "-DBUILD_TESTS=ON", "-DBUILD_TEXGEN=ON",
        "-DENABLE_MOVIE=$(if ($haveFfmpeg) {'ON'} else {'OFF'})", "-DREONE_NETWORK=ON",
        "-DREONE_PCH=$(if ($usePch) {'ON'} else {'OFF'})",
        "-DREONE_COMPILER_CACHE=$(if ($useCache) {'ON'} else {'OFF'})") + $depArgs
    & cmake @cfg
    if ($LASTEXITCODE -ne 0) { throw "configure failed" }
    if ($ConfigureOnly) { exit 0 }

    # One-time migration per build dir: objects built before tools/dev/sccache_wrap.py existed (or by an older build.ps1)
    # may carry another worktree's header paths in .ninja_deps. Delete them so ninja redoes them (a cache hit, now with
    # this tree's paths). New hits are fixed at compile time by the wrapper (see CMakeLists.txt).
    $marker = Join-Path $BuildDir ".depsfix-v1"
    if ($useCache -and -not (Test-Path $marker) -and (Test-Path (Join-Path $BuildDir ".ninja_deps"))) {
        $sw0 = [Diagnostics.Stopwatch]::StartNew()
        $allowed = @($repo, $vs, "C:\Program Files", "C:\Program Files (x86)", "C:\Windows") +
            @(if ($rootDriveExists) { "$Root/tools" }) +
            @($DepsDir | Where-Object { $_ }) |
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
    # runtime DLLs from a deps folder, so the binaries start without PATH changes
    if ($code -eq 0 -and $dllDirs.Count) {
        $bin = Join-Path $BuildDir "bin"
        New-Item -ItemType Directory -Force $bin | Out-Null
        foreach ($dir in $dllDirs) {
            foreach ($dll in (Get-ChildItem -LiteralPath $dir -Filter *.dll -File -ErrorAction SilentlyContinue)) {
                $dst = Join-Path $bin $dll.Name
                if (-not (Test-Path -LiteralPath $dst) -or (Get-Item -LiteralPath $dst).LastWriteTimeUtc -ne $dll.LastWriteTimeUtc) {
                    Copy-Item -LiteralPath $dll.FullName -Destination $dst -Force
                }
            }
        }
    }
    if ($useCache) { & $sccacheExe --show-stats | Select-String "Compile requests|Cache hits  |Cache misses  |Non-cacheable" }
    "build $(if($code -eq 0){'OK'}else{'FAILED'}) in {0:n0} s -> {1}\bin" -f $sw.Elapsed.TotalSeconds, $BuildDir
    exit $code
} finally {
    if ($tookLock) {
        Remove-Item Env:\REONE_BUILD_LOCK_OWNER -ErrorAction SilentlyContinue
        if ($mutex) { $mutex.ReleaseMutex(); $mutex.Dispose() } else { & $lockScript -Release -Owner $LockOwner }
    }
}
