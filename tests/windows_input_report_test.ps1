# Verify read-only snapshots without accessing or changing the registry.
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot '..\tools\collect_e470_windows.ps1'
$tokens = $null
$errors = $null
$ast = [Management.Automation.Language.Parser]::ParseFile(
    (Resolve-Path $source), [ref]$tokens, [ref]$errors
)
if ($errors.Count) { throw ($errors | Out-String) }
$definitions = $ast.FindAll({
    param($node)
    $node -is [Management.Automation.Language.FunctionDefinitionAst]
}, $false) | ForEach-Object { $_.Extent.Text }
. ([scriptblock]::Create($definitions -join [Environment]::NewLine))

$global:wyzarInputTestKeys = @{
    root = [pscustomobject]@{ KBCNotifyConfig = 0; PseudoSuspendConfig = 0; PSPath = 'provider metadata' }
    'root\device' = [pscustomobject]@{ KBCNotifyConfig = 1; KBCNotificationCommand = 0x97 }
}
function Test-Path {
    param($LiteralPath, $ErrorAction)
    if ($LiteralPath -eq 'denied') { throw 'Access denied' }
    $global:wyzarInputTestKeys.ContainsKey($LiteralPath)
}
function Get-ItemProperty {
    param($LiteralPath, $ErrorAction)
    $global:wyzarInputTestKeys[$LiteralPath]
}
function Get-ChildItem {
    param($LiteralPath, [switch]$Recurse, $ErrorAction)
    if ($LiteralPath -eq 'root') { [pscustomobject]@{ PSPath = 'root\device' } }
    if ($LiteralPath -eq 'large') {
        1..140 | ForEach-Object { [pscustomobject]@{ PSPath = 'root\device' } }
    }
}
$snapshot = Read-InputRegistryTree root
if ($snapshot.Keys.Count -ne 2) { throw 'Per-device override was omitted' }
if ($snapshot.Keys[0].Values.KBCNotifyConfig -ne 0) { throw 'DWORD zero was lost' }
if ($snapshot.Keys[0].Values.Contains('KBCNotificationCommand')) { throw 'Missing command became an assumed default' }
if ($snapshot.Keys[0].Values.Contains('PSPath')) { throw 'Provider metadata leaked into registry values' }
if ($snapshot.Keys[1].Values.KBCNotifyConfig -ne 1) { throw 'Per-device override was flattened' }
$decoded = $snapshot | ConvertTo-Json -Depth 16 | ConvertFrom-Json
if ($decoded.Keys[1].Values.KBCNotificationCommand -ne 0x97) { throw 'JSON lost the command value' }
$missing = Read-InputRegistryKey missing
if ($missing.Exists -or $missing.Error -or $missing.Values.Count) { throw 'Absent key reported incorrectly' }
$denied = Read-InputRegistryKey denied
if (-not $denied.Error) { throw 'Access failure was concealed as an absent key' }
$global:wyzarInputTestKeys.large = [pscustomobject]@{}
$large = Read-InputRegistryTree large
if (-not $large.Truncated -or $large.Keys.Count -ne 129) { throw 'Tree limit failed' }

# Run the complete report with a synthetic E470 and separate global/HKR keys.
$deviceId = 'ACPI\LEN2043\test'
$devicePath = 'HKLM:\SYSTEM\CurrentControlSet\Enum\' + $deviceId
$classKey = '{4d36e96f-e325-11ce-bfc1-08002be10318}\0001'
$softwarePath = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\' + $classKey
$relativePath = $softwarePath + '\System\CurrentControlSet\Services\SynTP\Parameters'
$globalPath = 'HKLM:\SYSTEM\CurrentControlSet\Services\SynTP\Parameters'
$global:wyzarInputTestKeys[$devicePath] = [pscustomobject]@{ Driver = $classKey }
$global:wyzarInputTestKeys[$relativePath] = [pscustomobject]@{ KBCNotifyConfig = 1 }
$global:wyzarInputTestKeys[$globalPath] = [pscustomobject]@{ KBCNotifyConfig = 0 }
function Get-CimInstance {
    param($ClassName)
    if ($ClassName -eq 'Win32_PnPSignedDriver') {
        [pscustomobject]@{ DeviceID = 'ACPI\LEN2043\test'; DeviceClass = 'MOUSE'; DeviceName = 'Synaptics'; DriverVersion = '19.3.4.229' }
    } else {
        [pscustomobject]@{ Manufacturer = 'LENOVO'; Model = 'E470 fixture'; SMBIOSBIOSVersion = 'fixture'; Caption = 'Windows fixture'; BuildNumber = '19045' }
    }
}
$fixturePath = Join-Path $PSScriptRoot '..\.storage-test\input-report-fixture.json'
& $source -OutputPath $fixturePath
$report = Get-Content -LiteralPath $fixturePath -Raw | ConvertFrom-Json
if ($report.ReportVersion -ne 2 -or $report.Computer.Model -ne 'E470 fixture') { throw 'Report fixture failed' }
$relative = @($report.DeviceConfiguration | Where-Object { $_.Root -eq $relativePath })
if ($relative.Count -ne 1 -or $relative[0].Keys[0].Values.KBCNotifyConfig -ne 1) { throw 'HKR-relative settings were omitted' }
if ($report.InputConfiguration[0].Keys[0].Values.KBCNotifyConfig -ne 0) { throw 'Global configuration was overwritten by a device override' }
Write-Output 'PASS: zero/missing values, per-device overrides, JSON, access errors, bounded traversal and full E470 report with separate global/HKR settings'
