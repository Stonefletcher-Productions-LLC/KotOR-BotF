param(
    [Parameter(Mandatory)][string]$Catalog,
    [Parameter(Mandatory)][string]$OutputPath
)
$ErrorActionPreference = 'Stop'
$entries = Get-Content -LiteralPath $Catalog -Raw -Encoding UTF8 | ConvertFrom-Json
$lines = @(
    'BONDS OF THE FORCE DOWNLOAD GUIDE',
    '',
    'Download the complete archive named in each entry, then hand it to the installer intact.',
    'BoTF applies the listed options and compatibility patches in the recorded order.',
    'If a source offers several downloads, match the filename and variant shown here.',
    'If you already imported a file, the installer keeps it in its archive cache.',
    ''
    foreach ($entry in $entries) {
        $entry.filename
        "  BoTF applies $($entry.steps -join '; ')"
        if ($entry.note -and $entry.note -ne 'Match the original filename, version and option on the source page.') {
            "  $($entry.note)"
        }
        if ($entry.source_url) {
            "  Source $($entry.source_url)"
        } else {
            foreach ($candidate in $entry.source_candidates) {
                "  Candidate $($candidate.label) - $($candidate.url)"
            }
            if ($entry.search_url) { "  Search $($entry.search_url)" }
        }
        if ($entry.flexible_format -and $entry.members) {
            "  Expected archive paths $($entry.members -join '; ')"
        }
        ''
    }
)
[IO.File]::WriteAllLines([IO.Path]::GetFullPath($OutputPath), $lines, [Text.UTF8Encoding]::new($false))
