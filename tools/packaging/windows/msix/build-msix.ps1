# SPDX-FileCopyrightText: 2026 Paul Woisard
# SPDX-License-Identifier: GPL-3.0-or-later
<#
Builds a TEST MSIX from the deployed Windows payload (the same staging folder as Setup), signed with a throw-away self-signed certificate.

What leaves this script: the .msix, the public certificate (.cer) to trust on the test machine, and a SHA-256 list. The private key is
created in a temporary folder with a random password, used once to sign, and deleted (and removed from the certificate store) before the
script ends, whatever happens. Nothing here is a release: the package is not published, only kept as a build artifact (docs/WINDOWS_MSIX.md).
#>
param(
    [Parameter(Mandatory = $true)][string]$StagingDir,
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    # The last part of the MSIX version. 0 by default: the Microsoft Store reserves it, a Store package keeps 0. The CI test package passes its run
    # number so that each build is a newer version: Windows refuses to install the same version again until the package is uninstalled.
    [ValidateRange(0, 65535)][int]$Revision = 0,
    [string]$OutputDir = 'msix',
    [string]$IdentityName = 'GalleonCore.Test',
    [string]$Publisher = 'CN=GalleonCore Test (not a release)',
    [string]$PublisherDisplayName = 'GalleonCore test build'
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$staging = (Resolve-Path $StagingDir).Path.TrimEnd([char[]]'\/')
New-Item -ItemType Directory -Force $OutputDir | Out-Null
$output = (Resolve-Path $OutputDir).Path

function Find-SdkTool([string]$Name) {
    $found = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\$Name" -ErrorAction SilentlyContinue |
        Sort-Object { [version]($_.FullName -replace '^.*\\bin\\([0-9.]+)\\.*$', '$1') } -Descending | Select-Object -First 1
    if (-not $found) { throw "$Name was not found in the Windows SDK." }
    return $found.FullName
}
$makeappx = Find-SdkTool 'makeappx.exe'
$signtool = Find-SdkTool 'signtool.exe'

foreach ($required in 'bin\galleon-bosun.exe', 'bin\galleond.exe') {
    if (-not (Test-Path (Join-Path $staging $required))) { throw "The payload has no $required." }
}

$work = Join-Path ([System.IO.Path]::GetTempPath()) ("galleon-msix-" + [guid]::NewGuid().ToString('N'))
$layout = Join-Path $work 'layout'
$pfx = Join-Path $work 'test-signing.pfx'
$thumbprint = $null
try {
    New-Item -ItemType Directory -Force $layout | Out-Null
    Copy-Item "$staging\*" $layout -Recurse -Force
    New-Item -ItemType Directory -Force (Join-Path $layout 'Assets') | Out-Null
    Copy-Item "$here\assets\*.png" (Join-Path $layout 'Assets')

    # MSIX versions have four parts; the last one is $Revision (0 unless a test build asks for more).
    $manifest = Get-Content "$here\AppxManifest.xml.in" -Raw -Encoding utf8
    $manifest = $manifest.Replace('@IDENTITY_NAME@', $IdentityName).Replace('@PUBLISHER@', $Publisher).Replace('@VERSION@', "$Version.$Revision").Replace('@PUBLISHER_DISPLAY_NAME@', $PublisherDisplayName)
    if ($manifest -match '@[A-Z_]+@') { throw "A value of the manifest was not replaced: $($Matches[0])" }
    [System.IO.File]::WriteAllText((Join-Path $layout 'AppxManifest.xml'), $manifest, (New-Object System.Text.UTF8Encoding($false)))

    $package = Join-Path $output "GalleonCore-$Version-Windows-x86_64-test.msix"
    if (Test-Path $package) { Remove-Item $package -Force }
    & $makeappx pack /d $layout /p $package /o
    if ($LASTEXITCODE -ne 0) { throw 'makeappx failed.' }

    # The throw-away certificate: code signing only, one year, subject equal to the Publisher of the manifest.
    $certificate = New-SelfSignedCertificate -Type Custom -Subject $Publisher -KeyUsage DigitalSignature -FriendlyName 'GalleonCore test signing' `
        -CertStoreLocation 'Cert:\CurrentUser\My' -NotAfter (Get-Date).AddYears(1) `
        -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
    $thumbprint = $certificate.Thumbprint
    $bytes = New-Object byte[] 24
    [System.Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    $password = [Convert]::ToBase64String($bytes)
    $secure = ConvertTo-SecureString -String $password -AsPlainText -Force
    Export-PfxCertificate -Cert $certificate -FilePath $pfx -Password $secure | Out-Null
    $cer = Join-Path $output 'GalleonCore-test-signing.cer'
    Export-Certificate -Cert $certificate -FilePath $cer | Out-Null

    & $signtool sign /fd SHA256 /f $pfx /p $password $package
    if ($LASTEXITCODE -ne 0) { throw 'signtool failed.' }
    $signature = Get-AuthenticodeSignature $package
    if (-not $signature.SignerCertificate -or $signature.SignerCertificate.Thumbprint -ne $thumbprint) { throw 'The package is not signed by the test certificate.' }

    # Only the package, the public certificate and the sums leave: a private key in the output is a failure.
    $lines = foreach ($file in @($package, $cer)) { (Get-FileHash $file -Algorithm SHA256).Hash.ToLower() + '  ' + [System.IO.Path]::GetFileName($file) }
    $lines | Set-Content (Join-Path $output 'Windows-MSIX-SHA256SUMS') -Encoding ascii
    $leaked = Get-ChildItem $output -Recurse -Include '*.pfx', '*.p12', '*.key', '*.pem'
    if ($leaked) { throw "A private key is in the output: $($leaked.Name -join ', ')" }
}
finally {
    if ($thumbprint -and (Test-Path "Cert:\CurrentUser\My\$thumbprint")) { Remove-Item "Cert:\CurrentUser\My\$thumbprint" -Force }
    if (Test-Path $work) { Remove-Item $work -Recurse -Force }
}
