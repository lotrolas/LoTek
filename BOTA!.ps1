# BOTA!.ps1 - Script de compilación y subida para PlatformIO
# Autor: Juan Antonio de la Fuente
# Fecha: 24/02/2026
# Descripción: Script para compilar y subir el firmware a la ESP32 usando PlatformIO
# Uso: & ".\BOTA!.ps1"
# Parámetros:
#   - EnvName: Nombre del entorno de PlatformIO (por defecto: esp32dev)
#   - Baud: Baudios de la conexión serie (por defecto: 115200)

#comandoa terminalean sartu beharrekoa:              & ".\BOTA!.ps1"

param(
    [string]$EnvName = "esp32dev",
    [int]$Baud = 115200
)

function Get-PythonExe {
    $candidates = @(
        "$env:LOCALAPPDATA\Programs\Python\Python313\python.exe",
        "$env:LOCALAPPDATA\Programs\Python\Python312\python.exe",
        "$env:LOCALAPPDATA\Programs\Python\Python311\python.exe",
        "py",
        "python"
    )

    foreach ($candidate in $candidates) {
        $exists = $false

        if ($candidate -eq "python" -or $candidate -eq "py") {
            $cmd = Get-Command $candidate -ErrorAction SilentlyContinue
            $exists = ($null -ne $cmd)
        } else {
            $exists = Test-Path $candidate
        }

        if ($exists) {
            & $candidate --version *> $null
            if ($LASTEXITCODE -eq 0) {
                return $candidate
            }
        }
    }

    return $null
}

$PythonExe = Get-PythonExe
if (-not $PythonExe) {
    Write-Host "No encuentro Python en esta terminal." -ForegroundColor Red
    Write-Host "Instala Python o abre una terminal donde 'python --version' funcione." -ForegroundColor Yellow
    exit 1
}

function Run-Step {
    param(
        [string]$Title,
        [string]$PioArgs
    )

    Write-Host ""
    Write-Host "==== $Title ====" -ForegroundColor Cyan
    $argList = @("-m", "platformio") + ($PioArgs -split " ")
    Write-Host "Comando: $PythonExe $($argList -join ' ')" -ForegroundColor DarkGray
    # Importante: Out-Host evita que la salida del comando contamine el valor booleano de retorno.
    & $PythonExe @argList | Out-Host
    if ($LASTEXITCODE -ne 0) {
        Write-Host ""
        Write-Host "Fallo en: $Title (exit code: $LASTEXITCODE)" -ForegroundColor Red
        return $false
    }
    return $true
}

function Get-SerialPorts {
    $ports = Get-CimInstance Win32_SerialPort -ErrorAction SilentlyContinue |
        Sort-Object DeviceID
    return @($ports)
}

function Select-SerialPort {
    $ports = Get-SerialPorts
    if (-not $ports -or $ports.Count -eq 0) {
        Write-Host "No detecto puertos serie. Se usara autodeteccion de PlatformIO." -ForegroundColor Yellow
        return $null
    }

    Write-Host ""
    Write-Host "Puertos serie detectados:" -ForegroundColor Cyan
    for ($i = 0; $i -lt $ports.Count; $i++) {
        Write-Host "$($i + 1)) $($ports[$i].DeviceID) - $($ports[$i].Name)"
    }
    Write-Host "0) Autodeteccion PlatformIO"

    $sel = Read-Host "Elige puerto (Enter=1)"
    if ([string]::IsNullOrWhiteSpace($sel)) {
        return $ports[0].DeviceID
    }
    if ($sel -eq "0") {
        return $null
    }
    if ($sel -match '^\d+$') {
        $idx = [int]$sel - 1
        if ($idx -ge 0 -and $idx -lt $ports.Count) {
            return $ports[$idx].DeviceID
        }
    }
    if ($sel -match '^(?i)COM\d+$') {
        return $sel.ToUpper()
    }

    Write-Host "Seleccion no valida. Se usara autodeteccion." -ForegroundColor Yellow
    return $null
}

function Show-Menu {
    Write-Host ""
    Write-Host "========== BOTA! ==========" -ForegroundColor Green
    Write-Host "Proyecto: $PSScriptRoot"
    Write-Host "Entorno : $EnvName"
    Write-Host "Baudios : $Baud"
    Write-Host "Python  : $PythonExe"
    Write-Host ""
    Write-Host "1) Compilar"
    Write-Host "2) Subir al microcontrolador"
    Write-Host "3) Monitor serie"
    Write-Host "4) Compilar + Subir + Monitor"
    Write-Host "5) Actualizar IntelliSense (compile_commands.json)"
    Write-Host "6) Salir"
    Write-Host ""
}

Set-Location $PSScriptRoot

$running = $true
while ($running) {
    Show-Menu
    $opt = Read-Host "Elige una opcion (1-6)"

    switch ($opt) {
        "1" {
            [void](Run-Step -Title "Compilando" -PioArgs "run -e $EnvName")
        }
        "2" {
            $port = Select-SerialPort
            $pioArgs = "run -e $EnvName -t upload"
            if ($port) { $pioArgs += " --upload-port $port" }
            [void](Run-Step -Title "Subiendo firmware" -PioArgs $pioArgs)
        }
        "3" {
            $port = Select-SerialPort
            $pioArgs = "device monitor -b $Baud"
            if ($port) { $pioArgs += " -p $port" }
            [void](Run-Step -Title "Monitor serie" -PioArgs $pioArgs)
        }
        "4" {
            $port = Select-SerialPort
            $ok = Run-Step -Title "Compilando" -PioArgs "run -e $EnvName"
            if ($ok) {
                $uploadArgs = "run -e $EnvName -t upload"
                if ($port) { $uploadArgs += " --upload-port $port" }
                $ok = Run-Step -Title "Subiendo firmware" -PioArgs $uploadArgs
            }
            if ($ok) {
                $monitorArgs = "device monitor -b $Baud"
                if ($port) { $monitorArgs += " -p $port" }
                [void](Run-Step -Title "Monitor serie" -PioArgs $monitorArgs)
            }
        }
        "5" {
            [void](Run-Step -Title "Generando compile_commands.json" -PioArgs "run -e $EnvName -t compiledb")
            Write-Host ""
            Write-Host "IntelliSense actualizado. Si no refresca, recarga la ventana de Cursor." -ForegroundColor Green
        }
        "6" {
            Write-Host "Saliendo de BOTA!" -ForegroundColor Yellow
            $running = $false
            continue
        }
        default {
            Write-Host "Opcion no valida." -ForegroundColor Yellow
        }
    }
}
