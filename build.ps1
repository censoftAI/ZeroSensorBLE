# ZeroSensorBLE 빌드 스크립트 (PowerShell)
# 사용법: .\build.ps1 [build|flash|monitor|clean|fullclean|menuconfig]

param(
    [string]$Action = "build",
    [string]$Port = ""
)

$ProjectTarget = "esp32c3"

# VSCode / Git Bash 환경에서 호출 시 MSys 감지 오류 방지
# ESP-IDF idf_tools.py 가 MSYSTEM 환경변수를 보고 MSys 환경으로 판단하므로 제거
foreach ($v in @('MSYSTEM','MSYS','MSYS2_PATH_TYPE','MSYSTEM_CARCH',
                 'MSYSTEM_CHOST','MSYSTEM_PREFIX','MINGW_PREFIX','MINGW_CHOST')) {
    Remove-Item "Env:\$v" -ErrorAction SilentlyContinue
}

# ESP-IDF 경로 설정
$env:IDF_PATH = "$env:USERPROFILE\esp\v5.4\esp-idf"

if (-not (Test-Path "$env:IDF_PATH\tools\idf.py")) {
    Write-Error "ESP-IDF not found at $env:IDF_PATH"
    exit 1
}

# ESP-IDF 환경 활성화
Write-Host "Activating ESP-IDF environment..." -ForegroundColor Cyan
. "$env:IDF_PATH\export.ps1"

# 프로젝트 디렉터리로 이동
Set-Location $PSScriptRoot

function Get-ConfiguredTarget {
    $sdkconfigPath = Join-Path $PSScriptRoot "sdkconfig"
    if (-not (Test-Path $sdkconfigPath)) {
        return $null
    }

    $match = Select-String -Path $sdkconfigPath -Pattern '^CONFIG_IDF_TARGET="([^"]+)"$' |
        Select-Object -First 1

    if ($match -and $match.Matches.Count -gt 0) {
        return $match.Matches[0].Groups[1].Value
    }

    return $null
}

function Ensure-IdfTarget {
    $currentTarget = Get-ConfiguredTarget
    if ($currentTarget -eq $ProjectTarget) {
        return
    }

    Write-Host "`n>>> Setting target to $ProjectTarget..." -ForegroundColor Yellow
    idf.py set-target $ProjectTarget
}

switch ($Action) {
    "build" {
        Write-Host "`n>>> Building..." -ForegroundColor Green
        Ensure-IdfTarget
        idf.py build
    }
    "flash" {
        Ensure-IdfTarget
        if ($Port -eq "") {
            Write-Host "`n>>> Flashing (auto-detect port)..." -ForegroundColor Green
            idf.py flash
        } else {
            Write-Host "`n>>> Flashing to $Port..." -ForegroundColor Green
            idf.py -p $Port flash
        }
    }
    "monitor" {
        if ($Port -eq "") {
            idf.py monitor
        } else {
            idf.py -p $Port monitor
        }
    }
    "fm" {
        # flash + monitor
        Ensure-IdfTarget
        if ($Port -eq "") {
            idf.py flash monitor
        } else {
            idf.py -p $Port flash monitor
        }
    }
    "clean" {
        idf.py clean
    }
    "fullclean" {
        idf.py fullclean
    }
    "menuconfig" {
        Ensure-IdfTarget
        idf.py menuconfig
    }
    default {
        Write-Host "Unknown action: $Action" -ForegroundColor Red
        Write-Host "Available: build, flash, monitor, fm, clean, fullclean, menuconfig"
    }
}

