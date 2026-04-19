# ZeroSensorBLE 버전 관리 스크립트
# 사용 예:
#   .\version.ps1
#   .\version.ps1 show
#   .\version.ps1 set 1.2.3
#   .\version.ps1 bump patch
#   .\version.ps1 bump minor

param(
    [ValidateSet("show", "set", "bump")]
    [string]$Action = "show",
    [string]$Arg = ""
)

$VersionFile = Join-Path $PSScriptRoot "VERSION"
$SemVerRegex = '^[0-9]+\.[0-9]+\.[0-9]+$'

function Read-Version {
    param([string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        return "0.1.0"
    }
    return (Get-Content -LiteralPath $Path -Raw).Trim()
}

function Assert-SemVer {
    param([string]$Version)
    if ($Version -notmatch $SemVerRegex) {
        throw "Invalid version format '$Version'. Use MAJOR.MINOR.PATCH (e.g. 1.2.3)"
    }
}

function Write-Version {
    param(
        [string]$Path,
        [string]$Version
    )
    Set-Content -LiteralPath $Path -Value $Version -Encoding ascii
}

try {
    switch ($Action) {
        "show" {
            $current = Read-Version -Path $VersionFile
            Assert-SemVer -Version $current
            Write-Host $current
        }

        "set" {
            if ([string]::IsNullOrWhiteSpace($Arg)) {
                throw "Usage: .\version.ps1 set <MAJOR.MINOR.PATCH>"
            }
            Assert-SemVer -Version $Arg
            Write-Version -Path $VersionFile -Version $Arg
            Write-Host "Version set to $Arg"
        }

        "bump" {
            $part = if ([string]::IsNullOrWhiteSpace($Arg)) { "patch" } else { $Arg.ToLowerInvariant() }
            if ($part -notin @("major", "minor", "patch")) {
                throw "Usage: .\version.ps1 bump [major|minor|patch]"
            }

            $current = Read-Version -Path $VersionFile
            Assert-SemVer -Version $current

            $m = [regex]::Match($current, '^(?<major>\d+)\.(?<minor>\d+)\.(?<patch>\d+)$')
            [int]$major = $m.Groups["major"].Value
            [int]$minor = $m.Groups["minor"].Value
            [int]$patch = $m.Groups["patch"].Value

            switch ($part) {
                "major" { $major += 1; $minor = 0; $patch = 0 }
                "minor" { $minor += 1; $patch = 0 }
                "patch" { $patch += 1 }
            }

            $next = "$major.$minor.$patch"
            Write-Version -Path $VersionFile -Version $next
            Write-Host "Version bumped ($part): $current -> $next"
        }
    }
}
catch {
    Write-Error $_
    exit 1
}

