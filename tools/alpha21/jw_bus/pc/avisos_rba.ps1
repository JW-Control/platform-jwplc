# Avisos por voz para la prueba 06 (robustez). Espera el inicio de la medicion en el log y dice cada accion.
param([string]$Log)
Add-Type -AssemblyName System.Speech
$s = New-Object System.Speech.Synthesis.SpeechSynthesizer
$s.SelectVoice("Microsoft Sabina Desktop"); $s.Volume = 100
function Decir($t) { [console]::beep(1200,300); $s.Speak($t); Write-Output ("{0} | {1}" -f (Get-Date -Format HH:mm:ss), $t) }
while (-not ((Test-Path $Log) -and (Select-String -Path $Log -Pattern "empieza la medicion" -Quiet))) { Start-Sleep -Milliseconds 500 }
$t0 = Get-Date; Decir "Empieza la medicion"
$plan = @(
 @(45,"Prepárate. En quince segundos, desconecta el cable Ethernet del JWPLC."),
 @(60,"Desconecta el cable Ethernet ahora."),
 @(75,"Reconecta el cable Ethernet."),
 @(135,"Prepárate. En quince segundos, desconecta otra vez el cable Ethernet, esta vez por un minuto."),
 @(150,"Desconecta el cable Ethernet ahora."),
 @(210,"Reconecta el cable Ethernet."),
 @(270,"Fin de la prueba del cable. Gracias."))
foreach ($p in $plan) { while (((Get-Date) - $t0).TotalSeconds -lt $p[0]) { Start-Sleep -Milliseconds 200 }; Decir $p[1] }
