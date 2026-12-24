# Avisos por voz para la prueba 06 (robustez). Espera el inicio de la medicion en el log y dice cada accion.
param([string]$Log)
Add-Type -AssemblyName System.Speech
$s = New-Object System.Speech.Synthesis.SpeechSynthesizer
$s.SelectVoice("Microsoft Sabina Desktop"); $s.Volume = 100
function Decir($t) { [console]::beep(1200,300); $s.Speak($t); Write-Output ("{0} | {1}" -f (Get-Date -Format HH:mm:ss), $t) }
while (-not ((Test-Path $Log) -and (Select-String -Path $Log -Pattern "empieza la medicion" -Quiet))) { Start-Sleep -Milliseconds 500 }
$t0 = Get-Date; Decir "Empieza la medicion"
$plan = @(
 @(45,"Prepárate. En quince segundos, desconecta el cable Ethernet."),
 @(60,"Desconecta el cable Ethernet ahora."),
 @(75,"Reconecta el cable Ethernet."),
 @(105,"Prepárate. En quince segundos, desconecta el esclavo JW Bus."),
 @(120,"Desconecta el esclavo JW Bus ahora."),
 @(135,"Reconecta el esclavo JW Bus."),
 @(195,"Prepárate. En quince segundos, corta la alimentación del maestro, veinticuatro voltios y USB."),
 @(210,"Corta la alimentación del maestro ahora."),
 @(215,"Vuelve a dar alimentación al maestro."),
 @(300,"Fin de la prueba. Gracias."))
foreach ($p in $plan) { while (((Get-Date) - $t0).TotalSeconds -lt $p[0]) { Start-Sleep -Milliseconds 200 }; Decir $p[1] }
