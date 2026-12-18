#Requires -Version 7.4
[CmdletBinding()]
param([switch]$Initialize, [string]$SigningBin = '/usr/bin',
      [ValidatePattern('^wyzar-signed[-a-zA-Z0-9]*\.img$')][string]$Image = 'wyzar-signed.img')
$ErrorActionPreference = 'Stop'
$vault = Join-Path $env:LOCALAPPDATA 'WyzarOS\SecureBoot'
$secret = Join-Path $vault 'usb-v1.dpapi'
$public = Join-Path $vault 'usb-v1.cer'
$scope = [Security.Cryptography.DataProtectionScope]::CurrentUser
$rsa = [Security.Cryptography.RSA]::Create(2048)
Push-Location (Split-Path $PSScriptRoot)
try {
    if (Test-Path -LiteralPath $Image) { throw 'Choose a new image name with -Image.' }
    if ($Initialize) {
        if (Test-Path -LiteralPath $vault) { throw 'Signing directory exists. Refusing to replace it.' }
        $req = [Security.Cryptography.X509Certificates.CertificateRequest]::new(
            'CN=WyzarOS USB Signing v1', $rsa, [Security.Cryptography.HashAlgorithmName]::SHA256,
            [Security.Cryptography.RSASignaturePadding]::Pkcs1)
        $req.CertificateExtensions.Add([Security.Cryptography.X509Certificates.X509KeyUsageExtension]::new(
            [Security.Cryptography.X509Certificates.X509KeyUsageFlags]::DigitalSignature, $true))
        $usage = [Security.Cryptography.OidCollection]::new()
        [void]$usage.Add([Security.Cryptography.Oid]::new('1.3.6.1.5.5.7.3.3'))
        $req.CertificateExtensions.Add([Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension]::new($usage,$false))
        $now = [DateTimeOffset]::UtcNow
        $cert = $req.CreateSelfSigned($now.AddDays(-1),$now.AddYears(5))
        $key = $rsa.ExportPkcs8PrivateKey()
        $sealed = [Security.Cryptography.ProtectedData]::Protect($key,$null,$scope)
        New-Item -ItemType Directory -Path $vault | Out-Null
        [IO.File]::WriteAllBytes($secret,$sealed)
        [IO.File]::WriteAllBytes($public,$cert.RawData)
    } else {
        $key = [Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($secret),$null,$scope)
        $read = 0
        $rsa.ImportPkcs8PrivateKey($key,[ref]$read)
        $cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new($public)
    }
    if ($rsa.ToXmlString($false) -ne $cert.PublicKey.Key.ToXmlString($false)) { throw 'Key mismatch' }
    $out = New-Item -ItemType Directory -Force -Path 'build/secure-boot'
    Copy-Item -LiteralPath $public -Destination $out.FullName
    [IO.File]::WriteAllText((Join-Path $out.FullName 'usb-v1.pem'),$cert.ExportCertificatePem())
    Write-Host 'Certificate SHA-256' (Get-FileHash -LiteralPath $public).Hash
    $rsa.ExportPkcs8PrivateKeyPem() | wsl --exec /usr/bin/env "PATH=/usr/bin:/bin:/usr/sbin:/sbin:$SigningBin" /usr/bin/python3 tools/make_usb_image.py --sign-key - --sign-cert build/secure-boot/usb-v1.pem --output $Image
    if ($LASTEXITCODE) { throw 'Signed USB build failed' }
} finally {
    if ($key) { [Array]::Clear($key) }
    $rsa.Dispose()
    Pop-Location
}
