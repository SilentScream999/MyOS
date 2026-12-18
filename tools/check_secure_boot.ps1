# Read-only. Run in elevated Windows PowerShell on the target laptop.
[CmdletBinding()]
param([string]$Certificate = (Join-Path $PSScriptRoot 'usb-v1.cer'))
$ErrorActionPreference = 'Stop'

function Get-DatabaseCertificates([byte[]]$Bytes) {
    $offset = 0
    while ($offset -lt $Bytes.Length) {
        $remaining = $Bytes.Length - $offset
        if ($remaining -lt 28) { throw 'Incomplete EFI signature list' }
        $type = [Guid]::new([byte[]]$Bytes[$offset..($offset+15)])
        $length = [BitConverter]::ToUInt32($Bytes,$offset+16)
        $header = [BitConverter]::ToUInt32($Bytes,$offset+20)
        $size = [BitConverter]::ToUInt32($Bytes,$offset+24)
        if ($length -lt 28 -or $length -gt $remaining -or $header -gt ($length-28) -or
            $size -le 16 -or (($length-28-$header) % $size)) { throw 'Invalid EFI signature list' }
        if ($type -eq [Guid]'a5c059a1-94e4-4aa7-87b5-ab155c2bf072') {
            for ($i=$offset+28+$header; $i -lt $offset+$length; $i+=$size) {
                [Security.Cryptography.X509Certificates.X509Certificate2]::new([byte[]]$Bytes[($i+16)..($i+$size-1)])
            }
        }
        $offset += $length
    }
}

$public = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Certificate).Path)
$db = @(Get-DatabaseCertificates (Get-SecureBootUEFI -Name db).Bytes)
$exact = [Convert]::ToBase64String($public)
[pscustomobject]@{
    SecureBoot = Confirm-SecureBootUEFI
    SetupMode = (Get-SecureBootUEFI -Name SetupMode).Bytes[0]
    PlatformKeyPresent = (Get-SecureBootUEFI -Name PK).Bytes.Length -gt 0
    KeyExchangeKeysPresent = (Get-SecureBootUEFI -Name KEK).Bytes.Length -gt 0
    RevocationDatabasePresent = (Get-SecureBootUEFI -Name dbx).Bytes.Length -gt 0
    WindowsCertificateNames = ($db | Where-Object { $_.Subject -match 'Microsoft|Windows' } |
        ForEach-Object { $_.GetNameInfo('SimpleName',$false) }) -join ', '
    WyzarCertificateInDb = @($db | Where-Object { [Convert]::ToBase64String($_.RawData) -ceq $exact }).Count -gt 0
    WyzarCertificateSHA256 = (Get-FileHash -LiteralPath $Certificate -Algorithm SHA256).Hash
}
