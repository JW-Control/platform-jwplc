# Muestra lo que dice el maestro 0001 y lo guarda en resultados\. Teclas: S empieza con las placas que respondan, R repite todo.
param([string]$Puerto)
$carpeta = Join-Path (Split-Path $PSScriptRoot -Parent) 'resultados'
New-Item -ItemType Directory -Force $carpeta | Out-Null
$archivo = Join-Path $carpeta ('red10_' + (Get-Date -Format 'yyyyMMdd_HHmmss') + '.txt')
Write-Host "Guardando en $archivo   (S = empezar con las que respondan, R = repetir, Ctrl+C = salir)"
$sp = $null
$ultimo = Get-Date
while ($true) {
    try {
        if ($null -eq $sp) {
            $sp = New-Object System.IO.Ports.SerialPort $Puerto, 115200
            $sp.DtrEnable = $false
            $sp.RtsEnable = $false
            $sp.ReadTimeout = 500
            $sp.Open()
            $ultimo = Get-Date
        }
        $t = $sp.ReadExisting()
        if ($t) { $ultimo = Get-Date; Write-Host -NoNewline $t; [System.IO.File]::AppendAllText($archivo, $t) }
        # Medido el 02/01: al reiniciarse el maestro el puerto puede quedar muerto sin dar error. Se reabre tras 10 s callado.
        if (((Get-Date) - $ultimo).TotalSeconds -gt 10) { throw 'puerto callado' }
        if ([Console]::KeyAvailable) {
            $k = [Console]::ReadKey($true).KeyChar.ToString().ToUpper()
            if ($k -eq 'S' -or $k -eq 'R') { $sp.Write($k) }
        }
        Start-Sleep -Milliseconds 50
    } catch {
        # El maestro se reinicia entre caso y caso: se vuelve a abrir el puerto.
        if ($null -ne $sp) { try { $sp.Dispose() } catch { } }
        $sp = $null
        Start-Sleep -Milliseconds 500
    }
}
