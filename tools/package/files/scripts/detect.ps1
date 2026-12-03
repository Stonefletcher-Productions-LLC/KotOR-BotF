# Finds the KotOR and KotOR II installs. It only reads the registry and the
# game folders; it never writes to them. Shared by setup.ps1 and launcher.ps1.

$Games = @{
    k1 = @{ Title = "Knights of the Old Republic"; Exe = "swkotor.exe"; SteamApp = "32370"
            GogId = "1207666283"
            Names = @("swkotor", "Star Wars Knights of the Old Republic", "Star Wars - Knights of the Old Republic",
                # Localised store and installer folder names (French, German, Italian, Spanish, Polish).
                "Star Wars Chevaliers de l'Ancienne République", "Star Wars - Chevaliers de l'Ancienne République",
                "Star Wars Cavalieri della Vecchia Repubblica", "Star Wars - Cavalieri della Vecchia Repubblica",
                "Star Wars Caballeros de la Antigua República", "Star Wars - Caballeros de la Antigua República",
                "Star Wars Rycerze Starej Republiki", "Star Wars - Rycerze Starej Republiki") }
    k2 = @{ Title = "Knights of the Old Republic II"; Exe = "swkotor2.exe"; SteamApp = "208580"
            GogId = "1421404581"
            Names = @("Knights of the Old Republic II", "swkotor2", "Star Wars Knights of the Old Republic II",
                "Star Wars Knights of the Old Republic II - The Sith Lords", "Star Wars - Knights of the Old Republic II - The Sith Lords",
                "Star Wars Knights of the Old Republic II Die Sith Lords", "Star Wars - Knights of the Old Republic II - Die Sith Lords",
                "Star Wars Chevaliers de l'Ancienne République II Les Seigneurs Sith", "Star Wars - Chevaliers de l'Ancienne République II - Les Seigneurs Sith",
                "Star Wars Cavalieri della Vecchia Repubblica II I Signori dei Sith", "Star Wars - Cavalieri della Vecchia Repubblica II - I Signori dei Sith",
                "Star Wars Caballeros de la Antigua República II Los Señores Sith", "Star Wars - Caballeros de la Antigua República II - Los Señores Sith",
                "Star Wars Rycerze Starej Republiki II Lordowie Sithów", "Star Wars - Rycerze Starej Republiki II - Lordowie Sithów") }
}

function Test-Install([string]$Path, [string]$Exe) {
    return $Path -and (Test-Path -LiteralPath (Join-Path $Path "chitin.key")) -and (Test-Path -LiteralPath (Join-Path $Path $Exe))
}

function Get-RegValue([string]$Key, [string]$Name) {
    try { return (Get-ItemProperty -LiteralPath $Key -Name $Name -ErrorAction Stop).$Name } catch { return $null }
}

# Every Steam root: the registry's install path (wherever Steam lives), then
# the default folders.
function Get-SteamRoots {
    $roots = @(
        (Get-RegValue "HKCU:\Software\Valve\Steam" "SteamPath"),
        (Get-RegValue "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam" "InstallPath"),
        (Get-RegValue "HKLM:\SOFTWARE\Valve\Steam" "InstallPath"),
        "${env:ProgramFiles(x86)}\Steam",
        "$env:ProgramFiles\Steam"
    )
    return $roots | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | ForEach-Object { ($_ -replace '/', '\').TrimEnd('\') } | Sort-Object -Unique
}

# Every Steam library's steamapps folder (libraryfolders.vdf lists the ones
# on other drives).
function Get-SteamApps {
    $apps = @()
    foreach ($steam in Get-SteamRoots) {
        $apps += (Join-Path $steam "steamapps")
        $vdf = Join-Path $steam "steamapps\libraryfolders.vdf"
        if (Test-Path -LiteralPath $vdf) {
            foreach ($m in [regex]::Matches((Get-Content -LiteralPath $vdf -Raw), '"path"\s+"([^"]+)"')) {
                $apps += (Join-Path ($m.Groups[1].Value -replace '\\\\', '\') "steamapps")
            }
        }
    }
    return $apps | Where-Object { Test-Path -LiteralPath $_ } | Sort-Object -Unique
}

# Candidate folders for one game, most reliable first. Each has a Source for
# the launcher to show.
function Get-Candidates([hashtable]$Game) {
    $found = @()
    foreach ($apps in Get-SteamApps) {
        # The app manifest names the real install folder, even a renamed one.
        $acf = Join-Path $apps ("appmanifest_{0}.acf" -f $Game.SteamApp)
        if (Test-Path -LiteralPath $acf) {
            $m = [regex]::Match((Get-Content -LiteralPath $acf -Raw), '"installdir"\s+"([^"]+)"')
            if ($m.Success) { $found += @{ Path = (Join-Path $apps ("common\" + $m.Groups[1].Value)); Source = "Steam" } }
        }
        foreach ($name in $Game.Names) { $found += @{ Path = (Join-Path $apps "common\$name"); Source = "Steam" } }
        # Any other folder of the library: a localised install can have any name; the chitin.key
        # and exe check in Find-Install is what decides.
        $common = Join-Path $apps "common"
        if (Test-Path -LiteralPath $common) {
            foreach ($dir in Get-ChildItem -LiteralPath $common -Directory -ErrorAction SilentlyContinue) { $found += @{ Path = $dir.FullName; Source = "Steam" } }
        }
    }
    # Steam's uninstall entry.
    foreach ($hive in @("HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall", "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall")) {
        $loc = Get-RegValue ("$hive\Steam App " + $Game.SteamApp) "InstallLocation"
        if ($loc) { $found += @{ Path = $loc; Source = "Steam" } }
    }
    # GOG Galaxy and the GOG offline installers register each game here.
    foreach ($gog in @("HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games", "HKLM:\SOFTWARE\GOG.com\Games")) {
        if (-not (Test-Path $gog)) { continue }
        foreach ($key in Get-ChildItem $gog -ErrorAction SilentlyContinue) {
            $gameName = Get-RegValue $key.PSPath "gameName"
            $path = Get-RegValue $key.PSPath "path"
            # By GOG's product id (the same in every language), or by a game name in any of the
            # store's languages.
            $byId = $key.PSChildName -eq $Game.GogId
            $byName = $gameName -match 'Knights of the Old Republic|Chevaliers de l.Ancienne|Cavalieri della Vecchia|Caballeros de la Antigua|Rycerze Starej'
            if ($path -and ($byId -or ($gameName -and $byName))) { $found += @{ Path = $path; Source = "GOG" } }
        }
    }
    # GOG's default folders, and any game folder in them.
    foreach ($root in @("C:\GOG Games", "${env:ProgramFiles(x86)}\GOG Galaxy\Games", "$env:ProgramFiles\GOG Galaxy\Games", "${env:ProgramFiles(x86)}\LucasArts", "$env:ProgramFiles\LucasArts")) {
        if (-not (Test-Path -LiteralPath $root)) { continue }
        foreach ($dir in Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue) { $found += @{ Path = $dir.FullName; Source = "GOG" } }
    }
    return $found
}

# The first candidate that is a real install (chitin.key plus the exe), or null.
function Find-Install([string]$Which) {
    $game = $Games[$Which]
    foreach ($c in Get-Candidates $game) {
        if (Test-Install $c.Path $game.Exe) { return @{ Path = (Resolve-Path -LiteralPath $c.Path).Path; Source = $c.Source } }
    }
    return $null
}

# reone.cfg holds the launch options at its top level (key=value lines before
# the first [Section]) and the game's own options in sections the engine writes
# itself, such as [Game Options] with spaced keys like "Auto Level Up NPCs".
# These scripts own top-level keys only: every other line (sections, their
# keys, comments, blank lines) is written back unchanged. A top-level key must
# stay above the first section, or the engine reads it as part of that section.
# The file is read and written in the system ANSI code page, as the engine
# reads it, with no byte-order mark.
$script:ConfigKeysRead = @{}

function Read-ConfigLines([string]$Path) {
    if (-not (Test-Path -LiteralPath $Path)) { return @() }
    $text = [System.IO.File]::ReadAllText((Resolve-Path -LiteralPath $Path).Path, [System.Text.Encoding]::Default)
    if ($text -eq "") { return @() }
    $lines = @($text -split '\r?\n')
    # A final line break ends the last line; it does not start an empty one.
    if ($text.EndsWith("`n")) { $lines = @($lines | Select-Object -SkipLast 1) }
    return $lines
}

# A line's section header name, or $null when it is not a header.
function Get-ConfigHeader([string]$Line) {
    $t = $Line.Trim()
    if (-not $t.StartsWith("[")) { return $null }
    $t = $t.Substring(1)
    if ($t.EndsWith("]")) { $t = $t.Substring(0, $t.Length - 1) }
    return $t
}

# A line's key (the trimmed text before the first =), or $null for a comment
# or a line that sets nothing.
function Get-ConfigKey([string]$Line) {
    $t = $Line.Trim()
    if ($t -eq "" -or $t.StartsWith("#") -or $t.StartsWith(";")) { return $null }
    $i = $Line.IndexOf("=")
    if ($i -lt 0) { return $null }
    $k = $Line.Substring(0, $i).Trim()
    if ($k) { return $k } else { return $null }
}

# The top-level keys as an ordered key -> value map (the last setting wins).
function Read-Config([string]$Path) {
    $cfg = [ordered]@{}
    foreach ($line in Read-ConfigLines $Path) {
        if ($null -ne (Get-ConfigHeader $line)) { break }
        $key = Get-ConfigKey $line
        if ($key) { $cfg[$key] = $line.Substring($line.IndexOf("=") + 1).Trim() }
    }
    $script:ConfigKeysRead[[System.IO.Path]::GetFullPath($Path)] = @($cfg.Keys)
    return $cfg
}

# The keys set inside sections, as @{ Section; Key; Value } in file order.
function Read-ConfigSections([string]$Path) {
    $section = $null
    foreach ($line in Read-ConfigLines $Path) {
        $header = Get-ConfigHeader $line
        if ($null -ne $header) { $section = $header; continue }
        $key = Get-ConfigKey $line
        if ($section -and $key) { @{ Section = $section; Key = $key; Value = $line.Substring($line.IndexOf("=") + 1).Trim() } }
    }
}

# Lines are written back with the file's own line breaks: the engine writes
# bare LF, Windows tools CR LF.
function Write-ConfigLines([string]$Path, [string[]]$Lines) {
    $full = [System.IO.Path]::GetFullPath($Path)
    $nl = "`r`n"
    if (Test-Path -LiteralPath $full) {
        $old = [System.IO.File]::ReadAllText($full, [System.Text.Encoding]::Default)
        if ($old.Contains("`n") -and -not $old.Contains("`r`n")) { $nl = "`n" }
    }
    $text = ""
    if ($Lines.Count) { $text = ($Lines -join $nl) + $nl }
    [System.IO.File]::WriteAllText($full, $text, [System.Text.Encoding]::Default)
}

# Write the top-level keys of $Cfg into the file as it is now (the engine may
# have changed it since Read-Config): each key replaces its line in place, a
# new key goes at the end of the top level, a key removed from $Cfg since
# Read-Config is dropped, and every other line is kept as it is.
function Write-Config([string]$Path, $Cfg) {
    $full = [System.IO.Path]::GetFullPath($Path)
    $removed = @($script:ConfigKeysRead[$full] | Where-Object { $_ -and -not $Cfg.Contains($_) })
    $written = @{}
    $out = New-Object System.Collections.Generic.List[string]
    $inTop = $true
    $flush = {
        foreach ($k in $Cfg.Keys) { if (-not $written[$k]) { $out.Add("$k=$($Cfg[$k])"); $written[$k] = $true } }
    }
    foreach ($line in Read-ConfigLines $Path) {
        if ($inTop -and $null -ne (Get-ConfigHeader $line)) {
            # New keys go above the first section, before any blank lines that lead into it.
            $blanks = 0
            while ($out.Count -gt $blanks -and $out[$out.Count - 1 - $blanks].Trim() -eq "") { $blanks++ }
            $tail = @(); if ($blanks) { $tail = $out.GetRange($out.Count - $blanks, $blanks).ToArray(); $out.RemoveRange($out.Count - $blanks, $blanks) }
            & $flush
            foreach ($b in $tail) { $out.Add($b) }
            $inTop = $false
        }
        if ($inTop) {
            $key = Get-ConfigKey $line
            if ($key -and $Cfg.Contains($key)) {
                if (-not $written[$key]) { $out.Add("$key=$($Cfg[$key])"); $written[$key] = $true }
                continue
            }
            if ($key -and $removed -contains $key) { continue }
        }
        $out.Add($line)
    }
    if ($inTop) { & $flush }
    Write-ConfigLines $Path $out.ToArray()
    $script:ConfigKeysRead[$full] = @($Cfg.Keys)
}

# Apply the package's default game options (the [Section] keys of
# coop-defaults.cfg) to reone.cfg, each only when reone.cfg does not set that
# key in that section yet, so a player's own choice is kept. Returns the
# "Section/Key" names it added.
function Add-ConfigDefaults([string]$Path, [string]$DefaultsPath) {
    if (-not (Test-Path -LiteralPath $DefaultsPath)) { return }
    $defaults = @(Read-ConfigSections $DefaultsPath)
    if (-not $defaults) { return }
    $have = @{}
    foreach ($e in Read-ConfigSections $Path) { $have["$($e.Section)`n$($e.Key)"] = $true }
    $lines = New-Object System.Collections.Generic.List[string]
    foreach ($l in Read-ConfigLines $Path) { $lines.Add($l) }
    $added = @()
    foreach ($d in $defaults) {
        if ($have["$($d.Section)`n$($d.Key)"]) { continue }
        $entry = "$($d.Key)=$($d.Value)"
        $at = -1
        for ($i = 0; $i -lt $lines.Count; $i++) { if ((Get-ConfigHeader $lines[$i]) -eq $d.Section) { $at = $i; break } }
        if ($at -ge 0) {
            $lines.Insert($at + 1, $entry)
        } else {
            if ($lines.Count -and $lines[$lines.Count - 1].Trim() -ne "") { $lines.Add("") }
            $lines.Add("[$($d.Section)]"); $lines.Add($entry)
        }
        $have["$($d.Section)`n$($d.Key)"] = $true
        $added += "$($d.Section)/$($d.Key)"
    }
    if ($added) { Write-ConfigLines $Path $lines.ToArray() }
    return $added
}

# The co-op service address the developer baked into this build.
function Get-DefaultServer([string]$Root) {
    $defaults = Join-Path $Root "coop-defaults.cfg"
    if (-not (Test-Path -LiteralPath $defaults)) { return $null }
    return (Read-Config $defaults)["coop-server"]
}

function Get-CleanName([string]$Name) {
    $Name = ($Name -replace '[^\w \-\.]', '').Trim()
    if ($Name.Length -gt 24) { $Name = $Name.Substring(0, 24) }
    return $Name
}
