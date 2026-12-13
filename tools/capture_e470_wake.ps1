#requires -Version 5.1
param(
    [ValidateSet('Capture', 'Start', 'Stop')]
    [string]$Action = 'Capture',
    [string]$OutputRoot = (Join-Path $env:LOCALAPPDATA 'WyzarWakeTrace')
)

$ErrorActionPreference = 'Stop'
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Open Windows PowerShell using Run as administrator, then run this script again.'
}

$OutputRoot = [IO.Path]::GetFullPath($OutputRoot)
$statePath = Join-Path $OutputRoot 'active.json'

function Invoke-TraceCommand {
    param(
        [string]$File,
        [string[]]$Arguments,
        [string]$Log,
        [switch]$Required
    )
    $code = 1
    try {
        & $File @Arguments *> $Log
        $code = $LASTEXITCODE
    } catch {
        $_ | Out-File -LiteralPath $Log -Append
    }
    if ($Required -and $code -ne 0) {
        throw "$File failed with exit code $code. See $Log"
    }
    return $code
}

function Save-Context {
    param([string]$Folder)
    $computer = Get-CimInstance Win32_ComputerSystem
    $bios = Get-CimInstance Win32_BIOS
    $os = Get-CimInstance Win32_OperatingSystem
    $drivers = Get-CimInstance Win32_PnPSignedDriver | Where-Object {
        $_.DeviceClass -in @('KEYBOARD', 'MOUSE', 'MEDIA') -or
        $_.DeviceID -match '^ACPI\\(LEN|IBM)' -or
        $_.DeviceName -match 'Lenovo|ThinkPad'
    } | Select-Object DeviceName, DeviceClass, DriverVersion, DriverProviderName, InfName
    [ordered]@{
        Manufacturer = $computer.Manufacturer
        Model = $computer.Model
        BIOS = $bios.SMBIOSBIOSVersion
        Windows = $os.Caption
        Build = $os.BuildNumber
        Drivers = @($drivers)
    } | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $Folder 'context.json') -Encoding UTF8
}

function Start-WakeTrace {
    if (Test-Path -LiteralPath $statePath) {
        throw 'A capture state already exists. Run this script with -Action Stop first.'
    }
    New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
    $id = [Guid]::NewGuid().ToString('N')
    $folder = Join-Path $OutputRoot ("E470-Wake-" + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + $id.Substring(0, 8))
    New-Item -ItemType Directory -Path $folder | Out-Null
    $session = 'WyzarWake_' + $id
    $catalog = Join-Path $folder 'provider-catalog.txt'
    $null = Invoke-TraceCommand logman.exe @('query', 'providers') $catalog -Required
    $providers = @(
        foreach ($line in Get-Content -LiteralPath $catalog) {
            if ($line -match '^\s*(.+?)\s+(\{[0-9A-Fa-f-]{36}\})\s*$') {
                $name = $Matches[1].Trim()
                $guid = $Matches[2]
                if ($name -match 'ACPI|i8042|Synapt|SynTP|Lenovo|Kernel-Power|Kernel-PnP|HidClass|DriverFrameworks-KernelMode') {
                    [pscustomobject]@{ Name = $name; Guid = $guid }
                }
            }
        }
    )
    if (-not ($providers | Where-Object { $_.Name -match 'ACPI' })) {
        throw "No ACPI ETW provider was found. Send $catalog for analysis."
    }
    $providers | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $folder 'selected-providers.json') -Encoding UTF8
    $providerFile = Join-Path $folder 'providers.txt'
    $providers | ForEach-Object { $_.Guid + ' 0xffffffffffffffff 5' } |
        Set-Content -LiteralPath $providerFile -Encoding ASCII
    Save-Context $folder
    $null = Invoke-TraceCommand powercfg.exe @('/a') (Join-Path $folder 'sleep-states.txt')
    $start = (Get-Date).ToUniversalTime().ToString('o')
    $state = [ordered]@{ Session = $session; Folder = $folder; StartedUtc = $start }
    # Save the session identity before starting so Stop can recover if this
    # console closes after logman succeeds.
    $state | ConvertTo-Json | Set-Content -LiteralPath $statePath -Encoding UTF8
    try {
        $null = Invoke-TraceCommand logman.exe @(
            'create', 'trace', $session, '-o', (Join-Path $folder 'wake.etl'),
            '-f', 'bincirc', '-max', '256', '-bs', '64', '-nb', '16', '64',
            '-pf', $providerFile, '-ft', '1', '-ets'
        ) (Join-Path $folder 'trace-start.txt') -Required
    } catch {
        $null = Invoke-TraceCommand logman.exe @('stop', $session, '-ets') (Join-Path $folder 'start-cleanup.txt')
        Remove-Item -LiteralPath $statePath
        throw
    }
    "Capture started UTC $start" | Set-Content -LiteralPath (Join-Path $folder 'timeline.txt') -Encoding UTF8
    Write-Host "Recording to $folder"
    Write-Host 'The trace is circular and limited to 256 MB. Finish within a few minutes.'
}

function Stop-WakeTrace {
    if (-not (Test-Path -LiteralPath $statePath)) {
        throw 'No capture state was found. Use -Action Start or run without an Action.'
    }
    $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
    if ($state.Session -notmatch '^WyzarWake_[0-9a-f]{32}$') {
        throw 'The saved trace session name is invalid.'
    }
    $folder = [IO.Path]::GetFullPath($state.Folder)
    if (-not $folder.StartsWith($OutputRoot.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
        throw 'The saved trace folder is outside OutputRoot.'
    }
    $stopCode = Invoke-TraceCommand logman.exe @('stop', $state.Session, '-ets') (Join-Path $folder 'trace-stop.txt')
    if ($stopCode -ne 0) {
        $queryCode = Invoke-TraceCommand logman.exe @('query', $state.Session, '-ets') (Join-Path $folder 'trace-stop-check.txt')
        if ($queryCode -eq 0) {
            throw 'The trace session is still running. Run -Action Stop again; its saved state has been retained.'
        }
        Write-Warning 'The session stop failed. Its output is included in the bundle; a reboot may have ended the session.'
    }
    "Capture stopped UTC $((Get-Date).ToUniversalTime().ToString('o'))" |
        Add-Content -LiteralPath (Join-Path $folder 'timeline.txt') -Encoding UTF8
    $null = Invoke-TraceCommand powercfg.exe @('/lastwake') (Join-Path $folder 'last-wake.txt')
    $null = Invoke-TraceCommand powercfg.exe @('/waketimers') (Join-Path $folder 'wake-timers.txt')
    $selected = Get-Content -LiteralPath (Join-Path $folder 'selected-providers.json') -Raw | ConvertFrom-Json
    $index = 0
    foreach ($provider in $selected) {
        $index++
        $null = Invoke-TraceCommand wevtutil.exe @('gp', $provider.Name, '/ge:true', '/gm:true') (
            Join-Path $folder ("provider-metadata-$index.txt")
        )
    }
    try {
        Get-WinEvent -FilterHashtable @{
            LogName = 'System'
            StartTime = [DateTime]::Parse($state.StartedUtc).ToLocalTime()
        } | Where-Object { $_.ProviderName -match 'Power|ACPI|Kernel-PnP' } |
            Select-Object TimeCreated, ProviderName, Id, LevelDisplayName, Message |
            ConvertTo-Json -Depth 4 |
            Set-Content -LiteralPath (Join-Path $folder 'system-events.json') -Encoding UTF8
    } catch {
        $_ | Out-File -LiteralPath (Join-Path $folder 'system-events-error.txt')
    }
    $zip = $folder + '.zip'
    Compress-Archive -Path (Join-Path $folder '*') -DestinationPath $zip -Force
    Remove-Item -LiteralPath $statePath
    Write-Host "Saved capture bundle: $zip"
    Write-Host 'Send the ZIP. It includes the ETL, provider metadata, driver context, and timing notes.'
    Write-Host 'ETW availability varies; private driver events may require additional decoding symbols.'
}

if ($Action -eq 'Start') {
    Start-WakeTrace
} elseif ($Action -eq 'Stop') {
    Stop-WakeTrace
} else {
    Start-WakeTrace
    try {
        Write-Host 'Press the BUILT-IN mute, volume down, and volume up keys once each.'
        $null = Read-Host 'Then press Enter here'
        $state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
        "Pre-sleep keys complete UTC $((Get-Date).ToUniversalTime().ToString('o'))" |
            Add-Content -LiteralPath (Join-Path $state.Folder 'timeline.txt') -Encoding UTF8
        Write-Host 'Use Windows Start > Power > Sleep. Wait about 10 seconds, then wake using the power button.'
        Write-Host 'After wake, press the SAME built-in mute, volume down, and volume up keys once each.'
        Write-Host 'Wait 10 seconds after those keys.'
        $null = Read-Host 'Then press Enter here to stop and package the trace'
    } finally {
        Stop-WakeTrace
    }
}
