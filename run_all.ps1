param(
    [string]$Port = ""
)

$LogFile = "$PSScriptRoot\run_all_log.txt"
$ErrorActionPreference = "Continue"

function Log($msg) {
    $ts = Get-Date -Format "HH:mm:ss"
    $line = "[$ts] $msg"
    Write-Host $line
    Add-Content -Path $LogFile -Value $line
}

function Step($title) {
    $sep = "=" * 50
    Write-Host ""
    Write-Host $sep -ForegroundColor Cyan
    Write-Host "  $title" -ForegroundColor Cyan
    Write-Host $sep -ForegroundColor Cyan
    Add-Content -Path $LogFile -Value "`n$sep`n  $title`n$sep"
}

"" | Set-Content $LogFile
$portLabel = if ($Port) { $Port } else { "auto" }
Log "ZeroSensorBLE Full Pipeline  Port=$portLabel"

# Remove MSys env vars to prevent ESP-IDF detection error
[System.Environment]::SetEnvironmentVariable('MSYSTEM', $null, 'Process')
[System.Environment]::SetEnvironmentVariable('MSYS', $null, 'Process')
[System.Environment]::SetEnvironmentVariable('MSYS2_PATH_TYPE', $null, 'Process')

# Activate ESP-IDF
Step "Activating ESP-IDF"
$env:IDF_PATH = "$env:USERPROFILE\esp\v5.4\esp-idf"
if (-not (Test-Path "$env:IDF_PATH\export.ps1")) {
    Log "ERROR: ESP-IDF not found at $env:IDF_PATH"
    exit 1
}
. "$env:IDF_PATH\export.ps1"

$idfPy = (Get-Command idf.py -ErrorAction SilentlyContinue)
if (-not $idfPy) {
    Log "ERROR: idf.py not found in PATH"
    exit 1
}
Log "idf.py OK: $($idfPy.Source)"

Set-Location $PSScriptRoot

# STEP 1: fullclean
Step "[1/5] fullclean"
idf.py fullclean 2>&1 | Tee-Object -Append $LogFile
Log "fullclean done"

# STEP 2: update-dependencies
Step "[2/5] update-dependencies"
idf.py update-dependencies 2>&1 | Tee-Object -Append $LogFile
if ($LASTEXITCODE -ne 0) { Log "ERROR: update-dependencies failed"; exit 1 }

# STEP 3: build
Step "[3/5] build"
idf.py set-target esp32c3 2>&1 | Tee-Object -Append $LogFile
idf.py build 2>&1 | Tee-Object -Append $LogFile
if ($LASTEXITCODE -ne 0) { Log "ERROR: Build FAILED"; exit 1 }
Log "Build OK"

# STEP 4: flash
if ($Port) {
    Step "[4/5] flash -> $Port"
    idf.py -p $Port flash 2>&1 | Tee-Object -Append $LogFile
} else {
    Step "[4/5] flash -> auto-detect"
    idf.py flash 2>&1 | Tee-Object -Append $LogFile
}
if ($LASTEXITCODE -ne 0) { Log "ERROR: Flash FAILED"; exit 1 }
Log "Flash OK"

# STEP 5: tests
Step "[5/5] Run tests"

Log "--- CLI test ---"
if ($Port) {
    python "$PSScriptRoot\test_cli.py" --port $Port 2>&1 | Tee-Object -Append $LogFile
} else {
    python "$PSScriptRoot\test_cli.py" 2>&1 | Tee-Object -Append $LogFile
}
$cliResult = $LASTEXITCODE
Log "CLI test exit=$cliResult"

Log "--- BLE advertising test ---"
# bleak is installed in system Python 3.11; detect it automatically
$bleakPy = Get-Command python3.11 -ErrorAction SilentlyContinue
if (-not $bleakPy) {
    $bleakPy311 = "C:\Users\$env:USERNAME\AppData\Local\Programs\Python\Python311\python.exe"
    if (Test-Path $bleakPy311) { $bleakPy = $bleakPy311 } else { $bleakPy = "python" }
} else {
    $bleakPy = $bleakPy.Source
}
Log "BLE test python: $bleakPy"
& $bleakPy "$PSScriptRoot\test_ble.py" 2>&1 | Tee-Object -Append $LogFile
$bleResult = $LASTEXITCODE
Log "BLE test exit=$bleResult"

# Summary
Step "RESULT SUMMARY"
if ($cliResult -eq 0) { Log "CLI : PASS" } else { Log "CLI : FAIL" }
if ($bleResult -eq 0) { Log "BLE : PASS" } else { Log "BLE : FAIL" }

if ($cliResult -eq 0 -and $bleResult -eq 0) {
    Log "ALL PASS"
    exit 0
} else {
    Log "SOME TESTS FAILED"
    exit 1
}

