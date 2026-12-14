<#
.SYNOPSIS
    Sign the Windows DLL of a TheiaMCR_C draft release with the EV code-signing certificate (YubiKey) and publish the release.

.DESCRIPTION
    The release workflow (.github/workflows/release.yml) builds and tests the library, records build attestations,
    and creates a DRAFT release with an unsigned Windows package.  This script finishes the release on the
    maintainer's PC, where the YubiKey with the EV certificate is plugged in:

      1. Download the draft release packages.
      2. Verify the build attestations (the packages were built by this repository's release workflow and not changed).
      3. Sign lib\TheiaMCR_C.dll with signtool (SHA-256, RFC 3161 timestamp) and verify the signature.
      4. Repackage the Windows zip without "-unsigned".
      5. Write SHA256SUMS.txt for all packages.
      6. Upload the signed zip and SHA256SUMS.txt, remove the unsigned zip, set the release notes from release-notes/vX.Y.Z.md (or history.txt).
      7. Publish the release (after a confirmation prompt) - this starts the CRA security evidence report workflow.

    Requirements: GitHub CLI (gh, logged in with access to the repository), Windows SDK signtool.exe,
    YubiKey minidriver with the EV certificate in the CurrentUser\My store.  You will be asked for the YubiKey PIN
    (and to touch the key if touch is required).

.PARAMETER Version
    Release version without the leading v, for example 3.5.2 (the tag is v3.5.2).

.PARAMETER CertThumbprint
    Thumbprint of the code-signing certificate.  Default: the valid "Theia Technologies" code-signing certificate
    in CurrentUser\My that expires last.

.PARAMETER TimestampUrl
    RFC 3161 timestamp server of the certificate authority (Sectigo).

.PARAMETER Publish
    Publish without the confirmation prompt.

.PARAMETER WorkDir
    Folder for the downloaded and signed files (default: a new folder in %TEMP%).

.EXAMPLE
    .\scripts\sign_release.ps1 -Version 3.5.2
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^\d+\.\d+\.\d+$')]
    [string]$Version,
    [string]$Repo = 'cliquot22/TheiaMCR_C',
    [string]$CertThumbprint = '',
    [string]$TimestampUrl = 'http://timestamp.sectigo.com',
    [switch]$Publish,
    [string]$WorkDir = ''
)

$ErrorActionPreference = 'Stop'
$Tag = "v$Version"
$PackageName = "theiaMCR_C-v$Version-windows-x64"
$UnsignedZip = "$PackageName-unsigned.zip"
$SignedZip = "$PackageName.zip"

function Write-Step([string]$Text) { Write-Host "`n=== $Text" -ForegroundColor Cyan }

function Invoke-Checked {
    # run a native command and stop if it fails
    param([string]$FilePath, [string[]]$Arguments)
    & $FilePath @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$([IO.Path]::GetFileName($FilePath)) failed (exit code $LASTEXITCODE)" }
}

# ---------------------------------------------------------------------------------------------- tools
Write-Step 'Checking tools'
$gh = (Get-Command gh -ErrorAction SilentlyContinue)
if (-not $gh) { throw 'GitHub CLI (gh) not found. Install it from https://cli.github.com and run "gh auth login".' }
$gh = $gh.Source
$signtool = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\signtool.exe" -ErrorAction SilentlyContinue |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $signtool) { throw 'signtool.exe not found. Install the Windows SDK signing tools.' }
$signtool = $signtool.FullName
Write-Host "gh:       $gh"
Write-Host "signtool: $signtool"

# ---------------------------------------------------------------------------------------------- certificate
if (-not $CertThumbprint) {
    $cert = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert |
        Where-Object { $_.Subject -like '*Theia Technologies*' -and $_.NotAfter -gt (Get-Date) -and $_.NotBefore -lt (Get-Date) } |
        Sort-Object NotAfter -Descending | Select-Object -First 1
    if (-not $cert) { throw 'No valid Theia Technologies code-signing certificate found in CurrentUser\My. Is the YubiKey plugged in?' }
} else {
    $cert = Get-Item "Cert:\CurrentUser\My\$CertThumbprint" -ErrorAction SilentlyContinue
    if (-not $cert) { throw "Certificate $CertThumbprint not found in CurrentUser\My." }
}
Write-Host "Certificate: $($cert.Subject.Split(',')[0])  issuer $($cert.Issuer.Split(',')[0])  expires $($cert.NotAfter.ToString('yyyy-MM-dd'))  thumbprint $($cert.Thumbprint)"

# ---------------------------------------------------------------------------------------------- draft release
Write-Step "Checking release $Tag"
$releaseJson = & $gh release view $Tag --repo $Repo --json isDraft,assets,tagName
if ($LASTEXITCODE -ne 0) { throw "Release $Tag not found in $Repo. Push the tag and wait for the release workflow to finish." }
$release = $releaseJson | ConvertFrom-Json
if (-not $release.isDraft) { throw "Release $Tag is already published. This script only finishes draft releases." }
$assetNames = @($release.assets | ForEach-Object { $_.name })
Write-Host "Assets: $($assetNames -join ', ')"
if ($assetNames -notcontains $UnsignedZip) { throw "$UnsignedZip is not attached to the draft release." }

if (-not $WorkDir) { $WorkDir = Join-Path $env:TEMP "TheiaMCR_C-sign-$Version-$(Get-Date -Format yyyyMMdd-HHmmss)" }
New-Item -ItemType Directory -Path $WorkDir -Force | Out-Null
Write-Host "Work folder: $WorkDir"

Write-Step 'Downloading packages'
Invoke-Checked $gh @('release', 'download', $Tag, '--repo', $Repo, '--dir', $WorkDir, '--pattern', '*.zip', '--clobber')
$zips = Get-ChildItem $WorkDir -Filter '*.zip'
$zips | ForEach-Object { Write-Host "  $($_.Name)" }

# ---------------------------------------------------------------------------------------------- provenance
Write-Step 'Verifying build attestations (built by the release workflow, not changed since)'
foreach ($zip in $zips) {
    Invoke-Checked $gh @('attestation', 'verify', $zip.FullName, '--repo', $Repo)
}

# ---------------------------------------------------------------------------------------------- sign
Write-Step 'Signing TheiaMCR_C.dll (enter the YubiKey PIN / touch the key when asked)'
$extractDir = Join-Path $WorkDir 'package'
Expand-Archive -Path (Join-Path $WorkDir $UnsignedZip) -DestinationPath $extractDir -Force
$packageDir = Join-Path $extractDir $PackageName
$dll = Join-Path $packageDir 'lib\TheiaMCR_C.dll'
if (-not (Test-Path $dll)) { throw "lib\TheiaMCR_C.dll not found in $UnsignedZip." }

$unsignedHash = (Get-FileHash $dll -Algorithm SHA256).Hash
Invoke-Checked $gh @('attestation', 'verify', $dll, '--repo', $Repo)      # the DLL itself was also attested by the workflow
Invoke-Checked $signtool @('sign', '/sha1', $cert.Thumbprint, '/fd', 'sha256', '/tr', $TimestampUrl, '/td', 'sha256',
                           '/d', 'TheiaMCR_C motor control library', '/du', "https://github.com/$Repo", $dll)
Invoke-Checked $signtool @('verify', '/pa', '/v', $dll)
$sig = Get-AuthenticodeSignature $dll
if ($sig.Status -ne 'Valid') { throw "Signature check failed: $($sig.Status) $($sig.StatusMessage)" }
Write-Host "Signed by: $($sig.SignerCertificate.Subject.Split(',')[0]); timestamp: $($sig.TimeStamperCertificate.Subject.Split(',')[0])"
Write-Host "DLL SHA-256 before signing (attested): $unsignedHash"
Write-Host "DLL SHA-256 after signing:             $((Get-FileHash $dll -Algorithm SHA256).Hash)"

Write-Step "Repackaging as $SignedZip"
$signedZipPath = Join-Path $WorkDir $SignedZip
if (Test-Path $signedZipPath) { Remove-Item $signedZipPath }
Compress-Archive -Path $packageDir -DestinationPath $signedZipPath

# ---------------------------------------------------------------------------------------------- checksums
Write-Step 'Writing SHA256SUMS.txt'
$sumFiles = @($signedZipPath) + @(Get-ChildItem $WorkDir -Filter '*.zip' |
    Where-Object { $_.Name -ne $UnsignedZip -and $_.Name -ne $SignedZip } | ForEach-Object { $_.FullName })
$sumsPath = Join-Path $WorkDir 'SHA256SUMS.txt'
$lines = foreach ($f in ($sumFiles | Sort-Object)) {
    '{0}  {1}' -f (Get-FileHash $f -Algorithm SHA256).Hash.ToLower(), [IO.Path]::GetFileName($f)
}
# LF line endings and no BOM so "sha256sum -c SHA256SUMS.txt" works on Linux
[IO.File]::WriteAllText($sumsPath, (($lines -join "`n") + "`n"), (New-Object Text.UTF8Encoding $false))
Get-Content $sumsPath | ForEach-Object { Write-Host "  $_" }

# ---------------------------------------------------------------------------------------------- release notes
$notesPath = Join-Path $WorkDir 'release-notes.md'
$repoRoot = Split-Path $PSScriptRoot -Parent
$customNotes = Join-Path $repoRoot "release-notes\$Tag.md"
$historyPath = Join-Path $repoRoot 'history.txt'
if (Test-Path $customNotes) {
    # written release notes for this version (release-notes/vX.Y.Z.md); they include the download check section
    Write-Host "Release notes: release-notes\$Tag.md"
    $notes = [IO.File]::ReadAllText($customNotes)
} else {
    $notes = "TheiaMCR_C $Tag`n"
    if (Test-Path $historyPath) {
        # the history.txt entry for this version (from its "v.X.Y.Z" line to the next version line)
        $history = Get-Content $historyPath
        $start = ($history | Select-String -Pattern ("^v\.{0}\s" -f [regex]::Escape($Version)) | Select-Object -First 1)
        if ($start) {
            $entry = @($history[($start.LineNumber - 1)])
            for ($i = $start.LineNumber; $i -lt $history.Count -and $history[$i] -notmatch '^v\.\d'; $i++) { $entry += $history[$i] }
            $notes += "`n``````text`n$($entry -join "`n")`n```````n"
        } else {
            Write-Warning "No release-notes\$Tag.md and no v.$Version entry in history.txt; the release notes only contain the title."
        }
    }
    $notes += @"

### Verify the download
- ``SHA256SUMS.txt``: ``sha256sum -c SHA256SUMS.txt`` (Linux) or ``Get-FileHash <file> -Algorithm SHA256`` (Windows)
- Build provenance: ``gh attestation verify <zip> --repo $Repo``
- Windows: ``lib\TheiaMCR_C.dll`` is signed by Theia Technologies LLC (EV code-signing certificate)

Report security issues as described in [SECURITY.md](https://github.com/$Repo/blob/main/SECURITY.md).
"@
}
[IO.File]::WriteAllText($notesPath, $notes, (New-Object Text.UTF8Encoding $false))

# ---------------------------------------------------------------------------------------------- upload
Write-Step 'Uploading signed package and checksums to the draft release'
Invoke-Checked $gh @('release', 'upload', $Tag, $signedZipPath, $sumsPath, '--repo', $Repo, '--clobber')
Invoke-Checked $gh @('release', 'delete-asset', $Tag, $UnsignedZip, '--repo', $Repo, '--yes')
Invoke-Checked $gh @('release', 'edit', $Tag, '--repo', $Repo, '--notes-file', $notesPath)

# ---------------------------------------------------------------------------------------------- publish
Write-Step 'Publish'
if (-not $Publish) {
    $answer = Read-Host "Publish release $Tag now? This makes it public and starts the CRA evidence report workflow (y/N)"
    if ($answer -notmatch '^(y|yes)$') {
        Write-Host "Not published. The signed draft is ready: gh release edit $Tag --repo $Repo --draft=false"
        exit 0
    }
}
Invoke-Checked $gh @('release', 'edit', $Tag, '--repo', $Repo, '--draft=false', '--latest')
Write-Host "`nRelease $Tag published: https://github.com/$Repo/releases/tag/$Tag" -ForegroundColor Green
Write-Host "Files kept in $WorkDir"
