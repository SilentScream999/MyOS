# Read a Phase 5D.3 through 17C USB without assigning an EFI partition drive letter.
# Use an elevated PowerShell session for a physical disk, or -Image for a file.
[CmdletBinding(DefaultParameterSetName='USB')]
param(
    [Parameter(ParameterSetName='USB')][int]$DiskNumber = -1,
    [Parameter(ParameterSetName='Image',Mandatory)][string]$Image
)
$ErrorActionPreference = 'Stop'
function Read-WyzarTrace([string]$Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
    try {
        $bytes = [byte[]]::new(16384)
        $null = $stream.Seek((2048 + 289) * 512, [IO.SeekOrigin]::Begin)
        if ($stream.Read($bytes, 0, $bytes.Length) -ne $bytes.Length) { return }
        $report = [Text.Encoding]::ASCII.GetString($bytes)
        if ($report.StartsWith("WyzarOS RTX 5080 Phase 11I trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11J trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11K trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11L trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11M trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11N trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11O trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11P trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12ABC trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12DE trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12D.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12D.2 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12D.3 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12D.4 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12E.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 12E.2 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 13AB trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 13B.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 13CD trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 13CD.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 13E trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 15A trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 15BCD trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 16A trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 16A.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 17A trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 17B trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 17C trace v1")) {
            for ($i = 1; $i -lt 4; ++$i) {
                if ($stream.Read($bytes, 0, $bytes.Length) -ne $bytes.Length) { return }
                $report += [Text.Encoding]::ASCII.GetString($bytes)
            }
            return $report.TrimEnd()
        }
        if ($report.StartsWith("WyzarOS RTX 5080 Phase 6C trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 6D trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7A trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7A.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7B trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7B.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7B.2 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7B.3 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7B.4 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 7C+7D trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 8A trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 8B trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 8C trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 8D+8E+9A trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 9A+9B trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 9B.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 9C trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 9D trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 10A+10B trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 10B.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 10C trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 10C.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 10D trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11ABC trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11D trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11E trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11F trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11G trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11H trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 11H.1 trace v1")) {
            if ($stream.Read($bytes, 0, $bytes.Length) -ne $bytes.Length) { return }
            return ($report + [Text.Encoding]::ASCII.GetString($bytes)).TrimEnd()
        }
        if ($report.StartsWith("WyzarOS RTX 5080 Phase 5D.3 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 5E trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 5F trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 5F.1 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 5F.2 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 5G trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 5H trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 6 trace v1") -or
            $report.StartsWith("WyzarOS RTX 5080 Phase 6B trace v1")) {
            $report.TrimEnd()
        }
    } finally {
        $stream.Dispose()
    }
}
if ($PSCmdlet.ParameterSetName -eq 'Image') {
    $paths = @((Resolve-Path -LiteralPath $Image).Path)
} else {
    $paths = @(Get-Disk | Where-Object {
        $_.BusType -eq 'USB' -and $_.LogicalSectorSize -eq 512 -and
        ($DiskNumber -lt 0 -or $_.Number -eq $DiskNumber)
    } | ForEach-Object { "\\.\PhysicalDrive$($_.Number)" })
}
$found = $false
foreach ($path in $paths) {
    try {
        $report = Read-WyzarTrace $path
        if ($report) {
            $found = $true
            $report
        }
    } catch { Write-Warning $_.Exception.Message }
}
if (-not $found) { throw 'No readable RTX 5080 trace found. For USB access run PowerShell as Administrator.' }
