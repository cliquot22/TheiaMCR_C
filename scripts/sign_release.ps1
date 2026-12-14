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

    If a release for the tag was already published (for example created on the GitHub website, which also creates
    the tag and starts the release workflow, so the packages end up in a second, draft release), the script signs
    the draft's packages, uploads all packages and SHA256SUMS.txt to the published release, and deletes the draft
    (after a confirmation prompt).  The published release keeps its notes and its CRA evidence files.

    The releases are found by their ID (GitHub API), so two releases with the same tag are handled.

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
    Publish (or, with an already published release, delete the draft) without the confirmation prompt.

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

# ---------------------------------------------------------------------------------------------- releases
function Get-GitHubToken {
    $token = (& $gh auth token).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $token) { throw 'No GitHub token: run "gh auth login".' }
    return $token
}

function Remove-Asset([object]$Asset) {
    Invoke-Checked $gh @('api', '-X', 'DELETE', "repos/$Repo/releases/assets/$($Asset.id)", '--silent')
}

function Send-Asset([object]$Release, [string]$Path) {
    # upload a file to a release (by release ID); an asset with the same name is replaced
    $name = [IO.Path]::GetFileName($Path)
    $existing = @($Release.assets | Where-Object { $_.name -eq $name })
    foreach ($a in $existing) { Remove-Asset $a }
    $uri = "https://uploads.github.com/repos/$Repo/releases/$($Release.id)/assets?name=$([Uri]::EscapeDataString($name))"
    $contentType = if ($name -like '*.zip') { 'application/zip' } else { 'text/plain' }
    Invoke-RestMethod -Method Post -Uri $uri -InFile $Path -ContentType $contentType `
        -Headers @{ Authorization = "Bearer $token"; Accept = 'application/vnd.github+json' } | Out-Null
    Write-Host "  uploaded $name"
}

Write-Step "Checking releases for $Tag"
$token = Get-GitHubToken
$releasesText = (& $gh api "repos/$Repo/releases?per_page=100") -join "`n"
if ($LASTEXITCODE -ne 0) { throw "Could not list the releases of $Repo." }
# Windows PowerShell 5.1 returns a JSON array as one object: ForEach-Object enumerates it into separate releases
$allReleases = @(($releasesText | ConvertFrom-Json) | ForEach-Object { $_ })
$tagReleases = @($allReleases | Where-Object { $_.tag_name -eq $Tag })
$draft = @($tagReleases | Where-Object { $_.draft -and ($_.assets.name -contains $UnsignedZip) }) | Select-Object -First 1
$published = @($tagReleases | Where-Object { -not $_.draft }) | Select-Object -First 1
if (-not $draft) {
    if ($published -and ($published.assets.name -contains $SignedZip)) {
        throw "Release $Tag is already published with the signed package. Nothing to do."
    }
    throw "No draft release for $Tag with $UnsignedZip in $Repo. Push the tag and wait for the release workflow to finish."
}
Write-Host "Draft release (id $($draft.id)): $(@($draft.assets.name) -join ', ')"
if ($published) {
    Write-Host "Published release (id $($published.id)): $(@($published.assets.name) -join ', ')"
    Write-Host 'The packages will be added to the published release and the draft deleted.' -ForegroundColor Yellow
}

if (-not $WorkDir) { $WorkDir = Join-Path $env:TEMP "TheiaMCR_C-sign-$Version-$(Get-Date -Format yyyyMMdd-HHmmss)" }
New-Item -ItemType Directory -Path $WorkDir -Force | Out-Null
Write-Host "Work folder: $WorkDir"

Write-Step 'Downloading packages from the draft release'
foreach ($asset in @($draft.assets | Where-Object { $_.name -like '*.zip' })) {
    Invoke-WebRequest -UseBasicParsing -Uri $asset.url -OutFile (Join-Path $WorkDir $asset.name) `
        -Headers @{ Authorization = "Bearer $token"; Accept = 'application/octet-stream' }
}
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
# Zip with "/" as the folder separator (the zip standard).  Compress-Archive in Windows PowerShell 5.1 writes "\",
# which Linux unzip warns about and some zip tools extract as file names containing backslashes.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zipFile = [IO.Compression.ZipFile]::Open($signedZipPath, [IO.Compression.ZipArchiveMode]::Create)
try {
    $baseLength = $extractDir.TrimEnd('\').Length + 1
    foreach ($file in (Get-ChildItem $packageDir -Recurse -File)) {
        $entryName = $file.FullName.Substring($baseLength).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zipFile, $file.FullName, $entryName,
            [IO.Compression.CompressionLevel]::Optimal)
    }
} finally {
    $zipFile.Dispose()
}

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
- Build provenance (Linux and source packages): ``gh attestation verify <zip> --repo $Repo``
- Windows: ``lib\TheiaMCR_C.dll`` is signed by Theia Technologies LLC (EV code-signing certificate)

Report security issues as described in [SECURITY.md](https://github.com/$Repo/blob/main/SECURITY.md).
"@
}
[IO.File]::WriteAllText($notesPath, $notes, (New-Object Text.UTF8Encoding $false))

# ---------------------------------------------------------------------------------------------- upload and publish
if ($published) {
    Write-Step "Uploading the packages and checksums to the published release $Tag"
    $otherZips = @($zips | Where-Object { $_.Name -ne $UnsignedZip } | ForEach-Object { $_.FullName })
    foreach ($f in (@($signedZipPath) + $otherZips + @($sumsPath))) { Send-Asset $published $f }
    if (-not $published.body) {
        Invoke-Checked $gh @('api', '-X', 'PATCH', "repos/$Repo/releases/$($published.id)", '-F', "body=@$notesPath", '--silent')
        Write-Host '  release notes set (the published release had none)'
    }
    Write-Step 'Delete the draft release'
    if (-not $Publish) {
        $answer = Read-Host "Delete the draft release $Tag (id $($draft.id))? Its packages are now in the published release (y/N)"
        if ($answer -notmatch '^(y|yes)$') {
            Write-Host "Draft kept. Delete it later on the GitHub releases page."
            exit 0
        }
    }
    Invoke-Checked $gh @('api', '-X', 'DELETE', "repos/$Repo/releases/$($draft.id)", '--silent')
    Write-Host "`nRelease $Tag complete: https://github.com/$Repo/releases/tag/$Tag" -ForegroundColor Green
    Write-Host "Files kept in $WorkDir"
    exit 0
}

Write-Step 'Uploading signed package and checksums to the draft release'
foreach ($f in @($signedZipPath, $sumsPath)) { Send-Asset $draft $f }
Remove-Asset (@($draft.assets | Where-Object { $_.name -eq $UnsignedZip })[0])
Invoke-Checked $gh @('api', '-X', 'PATCH', "repos/$Repo/releases/$($draft.id)", '-F', "body=@$notesPath", '--silent')

Write-Step 'Publish'
if (-not $Publish) {
    $answer = Read-Host "Publish release $Tag now? This makes it public and starts the CRA evidence report workflow (y/N)"
    if ($answer -notmatch '^(y|yes)$') {
        Write-Host "Not published. The signed draft is ready: publish it on the GitHub releases page."
        exit 0
    }
}
Invoke-Checked $gh @('api', '-X', 'PATCH', "repos/$Repo/releases/$($draft.id)", '-F', 'draft=false', '-f', 'make_latest=true', '--silent')
Write-Host "`nRelease $Tag published: https://github.com/$Repo/releases/tag/$Tag" -ForegroundColor Green
Write-Host "Files kept in $WorkDir"
