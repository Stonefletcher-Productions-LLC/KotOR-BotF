# One-click launcher: on first run it finds the games and writes reone.cfg by
# itself, then offers Launch Game or Join. Advanced options live in settings.
# Only reads the game folders; never writes to them.
# Play KotOR Co-op.cmd runs this with a hidden window, so any error is written
# to launcher.log and shown in a message box instead of vanishing.
param(
    [ValidateSet("Home", "Host", "Join", "Settings")][string]$LaunchAction = "Home",
    [string]$Address,
    [string]$RuntimeRoot = (Split-Path -Parent $PSScriptRoot)
)
Add-Type -AssemblyName System.Windows.Forms
$LauncherLog = Join-Path $RuntimeRoot "launcher.log"
function Show-LauncherError($Failure) {
    $text = "$Failure"
    try {
        $detail = "{0}  {1}`r`n{2}`r`n" -f (Get-Date -Format "yyyy-MM-dd HH:mm:ss"), $text, $Failure.ScriptStackTrace
        Add-Content -LiteralPath $LauncherLog -Value $detail -Encoding utf8
    } catch {}
    [System.Windows.Forms.MessageBox]::Show(
        "The co-op launcher stopped because of an error:`r`n`r`n$text`r`n`r`nDetails: $LauncherLog`r`nSetup.cmd, Host.cmd and Join.cmd do the same from a console window.",
        "KotOR: Bonds of the Force", "OK", "Error") | Out-Null
}
trap {
    Show-LauncherError $_
    exit 1
}
. (Join-Path $PSScriptRoot "common.ps1") -RuntimeRoot $RuntimeRoot
try {
    Enter-PlayerInstance
} catch {
    if ($_.Exception.GetBaseException().Message -ne [PlayerInstance]::AlreadyOpen) { throw }
    [void][System.Windows.Forms.MessageBox]::Show([PlayerInstance]::AlreadyOpen, "Bonds of the Force")
    exit 2
}
. (Join-Path $PSScriptRoot "detect.ps1")
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()

# The primary display's modes in real pixels (EnumDisplaySettings is not
# DPI-scaled, unlike Screen.Bounds).
Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public static class KotorDisplay {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct DEVMODE {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
        public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
        public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
        public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
        public short dmLogPixels;
        public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
        public int dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool EnumDisplaySettings(string device, int mode, ref DEVMODE dm);
    public static int[] Current() {
        var dm = new DEVMODE(); dm.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE));
        if (!EnumDisplaySettings(null, -1, ref dm)) return new int[] { 1920, 1080 };
        return new int[] { dm.dmPelsWidth, dm.dmPelsHeight };
    }
    public static List<string> Modes() {
        var seen = new SortedSet<long>();
        var dm = new DEVMODE(); dm.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE));
        for (int i = 0; EnumDisplaySettings(null, i, ref dm); i++) {
            if (dm.dmPelsWidth >= 800 && dm.dmPelsHeight >= 600) seen.Add((long)dm.dmPelsWidth * 100000 + dm.dmPelsHeight);
        }
        var list = new List<string>();
        foreach (var m in seen) list.Insert(0, (m / 100000) + " x " + (m % 100000));
        return list;
    }
}
"@
$desktop = [KotorDisplay]::Current()
$desktopText = "{0} x {1}" -f $desktop[0], $desktop[1]
$modes = @([KotorDisplay]::Modes())
if ($modes -notcontains $desktopText) { $modes = @($desktopText) + $modes }

# Automatic setup: keep what reone.cfg already has when it is still valid,
# fill in the rest.
$cfg = Read-Config $Config
$sources = @{}
foreach ($pair in @(@("k1", "game"), @("k2", "k2game"))) {
    $which, $key = $pair
    if (Test-Install $cfg[$key] $Games[$which].Exe) { $sources[$which] = "saved"; continue }
    $hit = Find-Install $which
    if ($hit) { $cfg[$key] = $hit.Path; $sources[$which] = $hit.Source } else { $cfg.Remove($key) }
}
if (-not $cfg["coop-name"]) { $cfg["coop-name"] = Get-CleanName $env:USERNAME }
if (-not $cfg["coop-name"]) { $cfg["coop-name"] = "Player" }
# The KotOR look is the default HUD. The KotOR II look needs a KotOR II install
# for its GUI resources, so without one the KotOR look is the only choice.
$k2installed = [bool]($cfg["k2game"] -and (Test-Install $cfg["k2game"] $Games["k2"].Exe))
if ($cfg["hud"] -notin @("k1", "k2")) { $cfg["hud"] = "k1" }
if (-not $k2installed -and $cfg["hud"] -eq "k2") { $cfg["hud"] = "k1" }
# First run: fullscreen windowed at the desktop resolution.
if (-not $cfg.Contains("fullscreen") -and -not $cfg.Contains("borderless")) {
    $cfg["borderless"] = "1"; $cfg["fullscreen"] = "0"
}
if (-not $cfg["width"] -or -not $cfg["height"]) { $cfg["width"] = $desktop[0]; $cfg["height"] = $desktop[1] }
$server = Get-DefaultServer $Root
if ($server) { $cfg["coop-server"] = $server }
Write-Config $Config $cfg
# The package's default game options (coop-defaults.cfg, e.g. Auto Level Up NPCs),
# each only when reone.cfg does not set it yet, so the player's own choice is kept.
$null = Add-ConfigDefaults $Config (Join-Path $Root "coop-defaults.cfg")

# The window.
$form = New-Object System.Windows.Forms.Form
$form.Text = "KotOR: Bonds of the Force"
$form.StartPosition = "CenterScreen"
$form.FormBorderStyle = "FixedDialog"
$form.MaximizeBox = $false
$form.ClientSize = New-Object System.Drawing.Size(720, 350)
$form.Font = New-Object System.Drawing.Font("Segoe UI", 9)
# The installer names its release (v0.2.x) beside the engine; players compare it
# when co-op reports a version mismatch. A package run on its own shows its build.
$version = Join-Path $Root "INSTALLER-RELEASE.txt"
if (-not (Test-Path $version)) { $version = Join-Path $Root "VERSION.txt" }
if (Test-Path $version) { $form.Text += " - " + ((Get-Content $version | Select-Object -First 1) -replace '^(build|release) ', '') }

function Add-Control($control, $x, $y, $w, $h) {
    $control.Location = New-Object System.Drawing.Point($x, $y)
    $control.Size = New-Object System.Drawing.Size($w, $h)
    $controlParent.Controls.Add($control)
    return $control
}

$homePage = New-Object System.Windows.Forms.Panel
$homePage.Dock = "Fill"
$homePage.BackColor = [System.Drawing.ColorTranslator]::FromHtml("#0c1015")
$homePage.ForeColor = [System.Drawing.Color]::WhiteSmoke
$form.Controls.Add($homePage)
$settingsPage = New-Object System.Windows.Forms.Panel
$settingsPage.Dock = "Fill"
$settingsPage.Visible = $false
$form.Controls.Add($settingsPage)
$controlParent = $settingsPage

$rows = @{}
$y = 14
foreach ($pair in @(@("k1", "game"), @("k2", "k2game"))) {
    $which, $key = $pair
    $label = Add-Control (New-Object System.Windows.Forms.Label) 14 $y 440 18
    $label.Font = New-Object System.Drawing.Font("Segoe UI", 9, [System.Drawing.FontStyle]::Bold)
    $label.Text = $Games[$which].Title
    if ($which -eq "k2") { $label.Text += "  (optional)" }
    $path = Add-Control (New-Object System.Windows.Forms.Label) 14 ($y + 19) 440 18
    $change = Add-Control (New-Object System.Windows.Forms.Button) 462 ($y + 6) 84 26
    $change.Text = "Change..."
    $change.Tag = @($which, $key)
    $change.Add_Click({
        $which, $key = $this.Tag
        $dialog = New-Object System.Windows.Forms.FolderBrowserDialog
        $dialog.Description = "Select your $($Games[$which].Title) folder (the one with $($Games[$which].Exe))"
        if ($dialog.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) { return }
        if (Test-Install $dialog.SelectedPath $Games[$which].Exe) {
            $cfg[$key] = $dialog.SelectedPath; $sources[$which] = "chosen"; Write-Config $Config $cfg; Update-Rows
        } else {
            [System.Windows.Forms.MessageBox]::Show("That folder has no chitin.key and $($Games[$which].Exe).", "Not a game folder") | Out-Null
        }
    })
    $rows[$which] = @{ Path = $path; Key = $key }
    $y += 50
}

$nameLabel = Add-Control (New-Object System.Windows.Forms.Label) 14 ($y + 4) 150 18
$nameLabel.Text = "Your name in co-op:"
$nameBox = Add-Control (New-Object System.Windows.Forms.TextBox) 170 $y 180 22
$nameBox.MaxLength = 24
$nameBox.Text = $cfg["coop-name"]
$hudLabel = Add-Control (New-Object System.Windows.Forms.Label) 364 ($y + 4) 40 18
$hudLabel.Text = "HUD:"
$hudBox = Add-Control (New-Object System.Windows.Forms.ComboBox) 404 $y 142 22
$hudBox.DropDownStyle = "DropDownList"
[void]$hudBox.Items.AddRange(@("KotOR II look", "KotOR look"))
$hudBox.SelectedIndex = $(if ($cfg["hud"] -eq "k1") { 1 } else { 0 })
# The KotOR II look needs a KotOR II install; without one only the KotOR look works.
if (-not $k2installed) { $hudBox.SelectedIndex = 1; $hudBox.Enabled = $false; $hudLabel.Text = "HUD:" }
$y += 36

$displayLabel = Add-Control (New-Object System.Windows.Forms.Label) 14 ($y + 4) 150 18
$displayLabel.Text = "Display:"
$displayBox = Add-Control (New-Object System.Windows.Forms.ComboBox) 170 $y 180 22
$displayBox.DropDownStyle = "DropDownList"
[void]$displayBox.Items.AddRange(@("Fullscreen windowed", "Fullscreen", "Windowed"))
$displayBox.SelectedIndex = $(if ($cfg["borderless"] -eq "1") { 0 } elseif ($cfg["fullscreen"] -eq "1") { 1 } else { 2 })
$resLabel = Add-Control (New-Object System.Windows.Forms.Label) 364 ($y + 4) 40 18
$resLabel.Text = "Size:"
$resBox = Add-Control (New-Object System.Windows.Forms.ComboBox) 404 $y 142 22
$resBox.DropDownStyle = "DropDownList"
[void]$resBox.Items.AddRange([object[]]$modes)
$saved = "{0} x {1}" -f $cfg["width"], $cfg["height"]
$resBox.SelectedIndex = [Math]::Max(0, $(if ($modes -contains $saved) { [array]::IndexOf($modes, $saved) } else { [array]::IndexOf($modes, $desktopText) }))
$displayBox.Add_SelectedIndexChanged({
    # Fullscreen windowed always covers the desktop at its own resolution.
    $resBox.Enabled = $displayBox.SelectedIndex -ne 0
    if ($displayBox.SelectedIndex -eq 0) { $resBox.SelectedIndex = [array]::IndexOf($modes, $desktopText) }
})
$resBox.Enabled = $displayBox.SelectedIndex -ne 0
$y += 40

$soloButton = Add-Control (New-Object System.Windows.Forms.Button) 14 $y 170 30
$soloButton.Text = "Play solo"
$reportButton = Add-Control (New-Object System.Windows.Forms.Button) 376 $y 170 30
$reportButton.Text = "Report a bug"
$texgenButton = Add-Control (New-Object System.Windows.Forms.Button) 192 $y 176 30
$texgenButton.Text = "Generate enhanced textures"
$doneButton = Add-Control (New-Object System.Windows.Forms.Button) 610 14 90 30
$doneButton.Text = "Back"
$controlParent = $homePage
$banner = Add-Control (New-Object System.Windows.Forms.PictureBox) 0 0 720 195
$banner.AccessibleName = "Stonefletcher Productions. Star Wars: Knights of the Old Republic. Bonds of the Force."
$banner.SizeMode = "StretchImage"
$sourceImage = [System.Drawing.Image]::FromFile((Join-Path $PSScriptRoot "orbital-dock.jpg"))
try { $banner.Image = [System.Drawing.Bitmap]::new($sourceImage) }
finally { $sourceImage.Dispose() }
$rule = Add-Control (New-Object System.Windows.Forms.Panel) 0 195 720 1
$rule.BackColor = [System.Drawing.Color]::Coral
$hostButton = Add-Control (New-Object System.Windows.Forms.Button) 20 225 210 39
$hostButton.Text = "Launch Game"
$hostButton.FlatStyle = "Flat"
$hostButton.FlatAppearance.BorderSize = 0
$hostButton.BackColor = [System.Drawing.ColorTranslator]::FromHtml("#ff743b")
$hostButton.ForeColor = [System.Drawing.Color]::Black
$hostButton.Font = New-Object System.Drawing.Font("Segoe UI", 11, [System.Drawing.FontStyle]::Bold)
$codeLabel = Add-Control (New-Object System.Windows.Forms.Label) 252 202 330 20
$codeLabel.Text = "Join a friend - host IP or invite"
$codeBox = Add-Control (New-Object System.Windows.Forms.TextBox) 252 231 350 26
$codeBox.AccessibleName = $codeLabel.Text
$joinButton = Add-Control (New-Object System.Windows.Forms.Button) 612 225 88 39
$joinButton.Text = "Join"
$joinButton.FlatStyle = "Flat"
$settingsButton = Add-Control (New-Object System.Windows.Forms.Button) 20 279 145 29
$settingsButton.Text = "Settings and support"
$settingsButton.FlatStyle = "Flat"
$settingsButton.Add_Click({
    $homePage.Hide()
    $settingsPage.Show()
    [void]$doneButton.Focus()
})
$doneButton.Add_Click({
    try { if (-not (Save-PlayerOptions)) { return } } catch { Show-LauncherError $_; return }
    if ($LaunchAction -eq "Settings") { $form.Close(); return }
    $settingsPage.Hide()
    $homePage.Show()
    [void]$settingsButton.Focus()
})
function Add-WebLink($caption, $url, $x, $width) {
    $link = Add-Control (New-Object System.Windows.Forms.LinkLabel) $x 285 $width 22
    $link.Text = $caption
    $link.Tag = $url
    $link.LinkColor = [System.Drawing.Color]::LightSteelBlue
    $link.ActiveLinkColor = [System.Drawing.Color]::Coral
    $link.Add_LinkClicked({
        try { Start-Process -FilePath $this.Tag -ErrorAction Stop }
        catch { $status.Text = "Could not open $($this.Tag)" }
    })
}
Add-WebLink "stonefletcher.com" "https://stonefletcher.com" 520 120
Add-WebLink "GitHub" "https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF" 650 60
$controlParent = $form
$status = Add-Control (New-Object System.Windows.Forms.Label) 0 313 720 37
$status.Padding = New-Object System.Windows.Forms.Padding(18, 4, 12, 0)
$status.BackColor = $homePage.BackColor
$status.ForeColor = [System.Drawing.Color]::LightSteelBlue
$status.BringToFront()

$TexgenExe = Join-Path $Root "texgen.exe"
$TexgenOut = Join-Path $Root "enhanced_textures"
$script:texgenProcess = $null
$script:texgenLog = $null

function Get-LastProgress([string]$Path) {
    # texgen prints "progress <done>/<total> <name> <outcome>" per texture; read the log while it is written.
    try {
        $stream = [System.IO.File]::Open($Path, "Open", "Read", "ReadWrite")
        $reader = New-Object System.IO.StreamReader($stream)
        $text = $reader.ReadToEnd(); $reader.Close()
    } catch { return $null }
    $lines = $text -split "`r?`n" | Where-Object { $_ }
    return $lines
}

function Format-TexgenState([string]$Path, [bool]$Finished, [int]$ExitCode) {
    $lines = @(Get-LastProgress $Path)
    $last = $lines | Where-Object { $_ -match '^progress (\d+)/(\d+) ' } | Select-Object -Last 1
    if (-not $Finished) {
        if ($last -match '^progress (\d+)/(\d+) ') { return "Generating enhanced textures: $($Matches[1]) of $($Matches[2])..." }
        return "Generating enhanced textures: reading your game files..."
    }
    if ($ExitCode -eq 0) { return "Done. Enhanced textures are in $TexgenOut. Surface Detail will use them next time you play." }
    $err = $lines | Where-Object { $_ -match 'FAILED|error|cannot' } | Select-Object -First 1
    return "Failed (exit code $ExitCode)." + $(if ($err) { " $err" } else { "" })
}

function Start-Texgen {
    $gamePath = $cfg["game"]
    if (-not (Test-Path $TexgenExe)) { $status.Text = "texgen.exe is missing from this folder."; return $null }
    if (-not ($gamePath -and (Test-Install $gamePath $Games["k1"].Exe))) { $status.Text = "Pick your KotOR folder first."; return $null }
    $script:texgenLog = Join-Path ([System.IO.Path]::GetTempPath()) ("kotor-texgen-" + [guid]::NewGuid().ToString("N") + ".log")
    $script:texgenProcess = Start-Process -FilePath $TexgenExe -WindowStyle Hidden -PassThru -WorkingDirectory $Root `
        -RedirectStandardOutput $script:texgenLog -RedirectStandardError ($script:texgenLog + ".err") `
        -ArgumentList @("--game", "`"$gamePath`"", "--out", "`"$TexgenOut`"")
    # Windows PowerShell only keeps the exit code of a -PassThru process with
    # redirected output if its handle is opened before it exits; otherwise
    # ExitCode is empty and a failed run would be reported as done.
    if ($script:texgenProcess) { $null = $script:texgenProcess.Handle }
    return $script:texgenProcess
}

function Update-Rows {
    # KotOR is required; KotOR II is optional. Without it the engine plays K1
    # with the K1 HUD (--hud k1, no --k2game) — fully supported.
    $k1 = $rows["k1"]; $k2 = $rows["k2"]
    $ready = $false
    $p = $cfg[$k1.Key]
    if ($p -and (Test-Install $p $Games["k1"].Exe)) {
        $k1.Path.Text = "$p  ($($sources['k1']))"
        $k1.Path.ForeColor = [System.Drawing.Color]::DarkGreen
        $ready = $true
    } else {
        $k1.Path.Text = "Not found. Click Change... and pick the install folder."
        $k1.Path.ForeColor = [System.Drawing.Color]::Firebrick
    }
    $p2 = $cfg[$k2.Key]
    if ($p2 -and (Test-Install $p2 $Games["k2"].Exe)) {
        $k2.Path.Text = "$p2  ($($sources['k2']))"
        $k2.Path.ForeColor = [System.Drawing.Color]::DarkGreen
    } else {
        $k2.Path.Text = "None found. Optional: adds the KotOR II look and its feats, powers and classes."
        $k2.Path.ForeColor = [System.Drawing.Color]::DimGray
    }
    foreach ($b in @($hostButton, $joinButton, $soloButton)) { $b.Enabled = $ready }
    # Surface Detail needs only KotOR 1's textures; texgen.exe ships beside engine.exe.
    $texgenButton.Enabled = ($null -eq $script:texgenProcess) -and (Test-Path $TexgenExe) -and
        [bool]($cfg["game"] -and (Test-Install $cfg["game"] $Games["k1"].Exe))
    if (-not $ready) { $status.Text = "Open Settings and support to choose the KotOR folder containing swkotor.exe." }
    else { $status.Text = "" }
}

function Save-PlayerOptions {
    $name = Get-CleanName $nameBox.Text
    if (-not $name) {
        $homePage.Hide()
        $settingsPage.Show()
        [void]$nameBox.Focus()
        $status.Text = "Enter a name for co-op."
        if ($LaunchAction -in @("Host", "Join")) { throw "Enter a name in game settings." }
        return $false
    }
    $cfg["coop-name"] = $name
    $cfg["hud"] = $(if ($hudBox.SelectedIndex -eq 1) { "k1" } else { "k2" })
    $size = $(if ($displayBox.SelectedIndex -eq 0) { $desktop } else { $resBox.SelectedItem -split ' x ' })
    $cfg["width"] = $size[0]; $cfg["height"] = $size[1]
    $cfg["borderless"] = $(if ($displayBox.SelectedIndex -eq 0) { "1" } else { "0" })
    $cfg["fullscreen"] = $(if ($displayBox.SelectedIndex -eq 1) { "1" } else { "0" })
    Write-Config $Config $cfg
    return $true
}

function Start-Game([string]$Role, [string[]]$EngineArgs, [string]$Mode = "paired") {
    # A click handler's error does not reach the script's trap: report it here.
    try {
        if (-not (Save-PlayerOptions)) { return }
        Start-Engine ($EngineArgs + @("--coop-record", (Get-RecordPath $Role))) $Mode
    } catch {
        if ($LaunchAction -in @("Host", "Join")) { throw }
        Show-LauncherError $_
        return
    }
    $form.Close()
}

$hostButton.Add_Click({ Start-Game "host" @("--host") "paired" })
$joinButton.Add_Click({
    $code = ($codeBox.Text -replace '[^A-Za-z0-9,\-\.:\[\]]', '').Trim()
    if (-not $code) { $status.Text = "Enter a host IP or paste an invite to join."; [void]$codeBox.Focus(); return }
    Start-Game "join" @("--join", $code)
})
$codeBox.Add_KeyDown({ if ($_.KeyCode -eq "Enter" -and $joinButton.Enabled) { $_.SuppressKeyPress = $true; $joinButton.PerformClick() } })
$soloButton.Add_Click({ Start-Game "solo" @() })
$reportButton.Add_Click({
    Start-Process -FilePath (Join-Path $PSHOME "powershell.exe") -ArgumentList @("-NoProfile", "-ExecutionPolicy", "RemoteSigned", "-File", "`"$(Join-Path $Root 'scripts/report.ps1')`"") -WorkingDirectory $Root
})

$texgenTimer = New-Object System.Windows.Forms.Timer
$texgenTimer.Interval = 500
$texgenTimer.Add_Tick({
    $p = $script:texgenProcess
    if (-not $p) { $texgenTimer.Stop(); return }
    if ($p.HasExited) {
        $texgenTimer.Stop()
        $code = $p.ExitCode
        $status.Text = Format-TexgenState $script:texgenLog $true $code
        $status.ForeColor = $(if ($code -eq 0) { [System.Drawing.Color]::LightGreen } else { [System.Drawing.Color]::LightCoral })
        Remove-Item $script:texgenLog, ($script:texgenLog + ".err") -Force -ErrorAction SilentlyContinue
        $script:texgenProcess = $null
        $texgenButton.Enabled = $true
    } else {
        $status.Text = Format-TexgenState $script:texgenLog $false 0
    }
})
$texgenButton.Add_Click({
    if (Start-Texgen) {
        $texgenButton.Enabled = $false
        $status.ForeColor = [System.Drawing.Color]::LightSteelBlue
        $status.Text = "Generating enhanced textures: reading your game files..."
        $texgenTimer.Start()
    }
})
$form.Add_FormClosing({ if ($script:texgenProcess -and -not $script:texgenProcess.HasExited) { try { $script:texgenProcess.Kill() } catch {} } })

Update-Rows
if ($env:KOTOR_LAUNCHER_SELFTEST) { $rows.Values | ForEach-Object { $_.Path.Text }; $status.Text; "host enabled: $($hostButton.Enabled)"; "host buttons: $($hostButton.Text)"; "texgen button: $($texgenButton.Text) enabled=$($texgenButton.Enabled) exe=$(Test-Path $TexgenExe)"; "display: $($displayBox.SelectedItem) / $($resBox.SelectedItem) (desktop $desktopText; $($modes.Count) modes)"; return }
try {
    if ($LaunchAction -in @("Host", "Join")) {
        if (-not $hostButton.Enabled) { throw "Choose a valid KotOR folder in game settings." }
        if ($LaunchAction -eq "Host") {
            Start-Game "host" @("--host") "paired"
        } else {
            if ($Address -notmatch '^[A-Za-z0-9][A-Za-z0-9,.:\[\]-]*$|^\[[0-9a-fA-F:]+\](:\d+)?$') { throw "Invalid host address or invite." }
            Start-Game "join" @("--join", $Address)
        }
    } else {
        if ($LaunchAction -eq "Settings") {
            $doneButton.Text = "Save and return"
            $doneButton.Width = 108
            $homePage.Hide()
            $settingsPage.Show()
        }
        [void]$form.ShowDialog()
    }
} finally { $banner.Image.Dispose(); $form.Dispose(); $script:PlayerInstance.Dispose() }
