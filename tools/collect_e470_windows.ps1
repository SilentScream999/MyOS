#requires -Version 5.1
param(
    [string]$OutputPath = (Join-Path $PSScriptRoot 'e470-windows-report.json')
)

$ErrorActionPreference = 'Stop'

function Read-InputRegistryKey {
    param([string]$Path)
    $entry = [ordered]@{ Path = $Path; Exists = $false; Values = [ordered]@{}; Error = $null }
    try {
        if (Test-Path -LiteralPath $Path -ErrorAction Stop) {
            $entry.Exists = $true
            $properties = Get-ItemProperty -LiteralPath $Path -ErrorAction Stop
            foreach ($property in $properties.PSObject.Properties) {
                if ($property.Name -notin @('PSPath', 'PSParentPath', 'PSChildName', 'PSDrive', 'PSProvider')) {
                    $entry.Values[$property.Name] = $property.Value
                }
            }
        }
    } catch { $entry.Error = $_.Exception.Message }
    [pscustomobject]$entry
}

function Read-InputRegistryTree {
    param([string]$Path)
    $root = Read-InputRegistryKey $Path
    $entries = @($root)
    $errorText = $null
    $truncated = $false
    if ($root.Exists -and -not $root.Error) {
        try {
            # Include per-device overrides, but bound malformed or unusually
            # large trees. An absent value remains distinct from DWORD zero.
            $children = @(Get-ChildItem -LiteralPath $Path -Recurse -ErrorAction Stop | Select-Object -First 129)
            $truncated = $children.Count -gt 128
            $entries += @($children | Select-Object -First 128 | ForEach-Object {
                Read-InputRegistryKey $_.PSPath
            })
        } catch { $errorText = $_.Exception.Message }
    }
    [pscustomobject]@{ Root = $Path; Keys = $entries; Truncated = $truncated; Error = $errorText }
}

$computer = Get-CimInstance -ClassName Win32_ComputerSystem
$bios = Get-CimInstance -ClassName Win32_BIOS
$os = Get-CimInstance -ClassName Win32_OperatingSystem
$drivers = Get-CimInstance -ClassName Win32_PnPSignedDriver
$relevantDrivers = $drivers | Where-Object {
    $_.DeviceClass -in @('KEYBOARD', 'MOUSE', 'MEDIA') -or
    $_.DeviceID -match '^ACPI\\(LEN|IBM|PNP0303)' -or
    $_.DeviceName -match 'Lenovo|ThinkPad|Fn and function|Power Management'
} | Select-Object DeviceName, DeviceID, DeviceClass, DriverProviderName,
    DriverVersion, InfName, DriverName

$filterPaths = @(
    'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e96b-e325-11ce-bfc1-08002be10318}',
    'HKLM:\SYSTEM\CurrentControlSet\Services\i8042prt\Parameters'
)
$filters = foreach ($path in $filterPaths) {
    if (Test-Path -LiteralPath $path) {
        $properties = Get-ItemProperty -LiteralPath $path
        [ordered]@{
            Path = $path
            UpperFilters = $properties.UpperFilters
            LowerFilters = $properties.LowerFilters
            KeyboardSubtype = $properties.KeyboardSubtype
            OverrideKeyboardType = $properties.OverrideKeyboardType
            OverrideKeyboardSubtype = $properties.OverrideKeyboardSubtype
            PollStatusIterations = $properties.PollStatusIterations
        }
    }
}

$inputConfiguration = @(
    Read-InputRegistryTree 'HKLM:\SYSTEM\CurrentControlSet\Services\SynTP\Parameters'
    Read-InputRegistryTree 'HKLM:\SOFTWARE\Synaptics\SynTP\Install'
    Read-InputRegistryTree 'HKLM:\SYSTEM\CurrentControlSet\Services\i8042prt\Parameters'
)
$deviceConfiguration = foreach ($driver in $relevantDrivers) {
    if ($driver.DeviceID -match '^ACPI\\(LEN0071|LEN2043|LEN0268)\\') {
        $devicePath = 'HKLM:\SYSTEM\CurrentControlSet\Enum\' + $driver.DeviceID
        $deviceKey = Read-InputRegistryKey $devicePath
        $deviceKey
        Read-InputRegistryTree ($devicePath + '\Device Parameters')
        $softwareKey = $deviceKey.Values['Driver']
        if ($softwareKey -match '^\{[0-9a-fA-F-]{36}\}\\[0-9]{4}$') {
            $softwarePath = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\' + $softwareKey
            Read-InputRegistryKey $softwarePath
            Read-InputRegistryTree ($softwarePath + '\Parameters')
            # The INF also uses HKR-relative service-shaped paths. Preserve
            # these separately instead of assuming they became global keys.
            Read-InputRegistryTree ($softwarePath + '\System\CurrentControlSet\Services\SynTP\Parameters')
        }
    }
}
$driverFiles = foreach ($name in @('i8042prt.sys', 'SynTP.sys', 'kbdclass.sys', 'ibmpmdrv.sys')) {
    $filePath = Join-Path $env:SystemRoot ('System32\drivers\' + $name)
    $file = [ordered]@{ Name = $name; Path = $filePath; Exists = $false; FileVersion = $null; SHA256 = $null; Error = $null }
    try {
        if (Test-Path -LiteralPath $filePath) {
            $file.Exists = $true
            $file.FileVersion = [Diagnostics.FileVersionInfo]::GetVersionInfo($filePath).FileVersion
            $file.SHA256 = (Get-FileHash -LiteralPath $filePath -Algorithm SHA256).Hash
        }
    } catch { $file.Error = $_.Exception.Message }
    [pscustomobject]$file
}

$report = [ordered]@{
    ReportVersion = 2
    CapturedUtc = (Get-Date).ToUniversalTime().ToString('o')
    Computer = [ordered]@{
        Manufacturer = $computer.Manufacturer
        Model = $computer.Model
        BIOSVersion = $bios.SMBIOSBIOSVersion
        BIOSDate = $bios.ReleaseDate
        Windows = $os.Caption
        WindowsBuild = $os.BuildNumber
    }
    Drivers = @($relevantDrivers)
    KeyboardConfiguration = @($filters)
    InputConfiguration = $inputConfiguration
    DeviceConfiguration = @($deviceConfiguration)
    DriverFiles = @($driverFiles)
}
$report | ConvertTo-Json -Depth 16 | Set-Content -LiteralPath $OutputPath -Encoding UTF8
Write-Output "Saved $OutputPath"
