# Exercise capture bookkeeping without creating an ETW session or requiring
# administrator rights. Run in Windows PowerShell 5.1 from the repo root.
$ErrorActionPreference = 'Stop'
$source = Join-Path $PSScriptRoot '..\tools\capture_e470_wake.ps1'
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

$OutputRoot = Join-Path (Resolve-Path (Join-Path $PSScriptRoot '..\.storage-test')) (
    'wake-script-test-' + [Guid]::NewGuid().ToString('N')
)
$statePath = Join-Path $OutputRoot 'active.json'
$script:commands = New-Object Collections.Generic.List[string]
$script:failCreate = $false

function Save-Context {
    param([string]$Folder)
    '{}' | Set-Content -LiteralPath (Join-Path $Folder 'context.json')
}
function Invoke-TraceCommand {
    param([string]$File, [string[]]$Arguments, [string]$Log, [switch]$Required)
    $script:commands.Add($File + ' ' + ($Arguments -join ' '))
    'mock command output' | Set-Content -LiteralPath $Log
    if ($File -eq 'logman.exe' -and $Arguments[0] -eq 'query') {
        @(
            'Microsoft-Windows-Kernel-Acpi {c514638f-7723-485b-bcfc-96565d735d4a}',
            'Microsoft-Windows-Kernel-Power {331c3b3a-2005-44c2-ac5e-77220c37d6b4}',
            'Unrelated Provider {11111111-1111-1111-1111-111111111111}'
        ) | Set-Content -LiteralPath $Log
    }
    if ($File -eq 'logman.exe' -and $Arguments[0] -eq 'create') {
        if ($script:failCreate) { throw 'Simulated ETW create failure' }
        $traceIndex = [Array]::IndexOf($Arguments, '-o') + 1
        'mock ETL' | Set-Content -LiteralPath $Arguments[$traceIndex]
    }
    return 0
}
function Get-WinEvent {
    param($FilterHashtable)
    [pscustomobject]@{
        TimeCreated = Get-Date
        ProviderName = 'Microsoft-Windows-Kernel-Power'
        Id = 42
        LevelDisplayName = 'Information'
        Message = 'Mock sleep transition'
    }
}

Start-WakeTrace
$state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
$selected = Get-Content -LiteralPath (Join-Path $state.Folder 'selected-providers.json') -Raw | ConvertFrom-Json
if (@($selected).Count -ne 2) { throw 'Provider selection failed' }
$blocked = $false
try { Start-WakeTrace } catch { $blocked = $true }
if (-not $blocked) { throw 'Second Start was accepted' }
Stop-WakeTrace
if (Test-Path -LiteralPath $statePath) { throw 'Active state survived Stop' }
if (-not (Test-Path -LiteralPath ($state.Folder + '.zip'))) { throw 'Bundle missing' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::OpenRead($state.Folder + '.zip')
try {
    if (-not ($archive.Entries | Where-Object { $_.Name -eq 'wake.etl' })) {
        throw 'ETL missing from bundle'
    }
} finally { $archive.Dispose() }
if (-not ($script:commands | Where-Object { $_ -like "logman.exe stop $($state.Session) -ets" })) {
    throw 'Stop did not use the saved session identity'
}
$script:failCreate = $true
$failed = $false
try { Start-WakeTrace } catch { $failed = $true }
if (-not $failed -or (Test-Path -LiteralPath $statePath)) { throw 'Failed-start cleanup failed' }
$invalid = @{ Session = 'OtherTrace'; Folder = $OutputRoot; StartedUtc = (Get-Date).ToString('o') }
$invalid | ConvertTo-Json | Set-Content -LiteralPath $statePath
$blocked = $false
try { Stop-WakeTrace } catch { $blocked = $true }
if (-not $blocked) { throw 'Invalid session identity was accepted' }
Write-Output 'PASS: Windows PowerShell provider selection, duplicate-start guard, saved-session stop, ZIP contents, start-failure cleanup, and session validation'
