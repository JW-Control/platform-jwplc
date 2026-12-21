# SPDX-FileCopyrightText: 2026 JW Control
# SPDX-License-Identifier: GPL-3.0-or-later
# Arma jwplc-autocompletado-<versión>.vsix sin npm ni Python (lo usa el Setup del
# HMI Designer, que lo instala en %USERPROFILE%\.arduinoIDE\plugins). Mismo contenido
# que empaquetar.py.
param(
    [string]$OutputDirectory = ''
)

$ErrorActionPreference = 'Stop'
$source = $PSScriptRoot
if (-not $OutputDirectory) { $OutputDirectory = $source }

$archivos = @('package.json', 'extension.js', 'lib\autocompletado.js', 'lib\catalogo.js', 'README.md')
foreach ($f in $archivos) {
    if (-not (Test-Path -LiteralPath (Join-Path $source $f) -PathType Leaf)) {
        throw "Falta un archivo de la extensión JWPLC Autocompletado: $f"
    }
}

$package = Get-Content -LiteralPath (Join-Path $source 'package.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$name = [string]$package.name
$version = [string]$package.version
$publisher = [string]$package.publisher
$engine = [string]$package.engines.vscode
$display = [Security.SecurityElement]::Escape([string]$package.displayName)
$description = [Security.SecurityElement]::Escape([string]$package.description)

New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$output = Join-Path $OutputDirectory "$name-$version.vsix"
$tempRoot = Join-Path ([IO.Path]::GetTempPath()) ('jwplc-autocompletado-vsix-' + [guid]::NewGuid().ToString('N'))

try {
    foreach ($f in $archivos) {
        $destino = Join-Path (Join-Path $tempRoot 'extension') $f
        New-Item -ItemType Directory -Force -Path (Split-Path $destino -Parent) | Out-Null
        Copy-Item -LiteralPath (Join-Path $source $f) -Destination $destino -Force
    }

    $manifest = @"
<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="en-US" Id="$name" Version="$version" Publisher="$publisher" />
    <DisplayName>$display</DisplayName>
    <Description xml:space="preserve">$description</Description>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="$engine" />
    </Properties>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
  </Assets>
</PackageManifest>
"@
    Set-Content -LiteralPath (Join-Path $tempRoot 'extension.vsixmanifest') -Value $manifest -Encoding UTF8

    $contentTypes = @"
<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="json" ContentType="application/json" />
  <Default Extension="js" ContentType="application/javascript" />
  <Default Extension="md" ContentType="text/markdown" />
  <Override PartName="/extension.vsixmanifest" ContentType="text/xml" />
</Types>
"@
    Set-Content -LiteralPath (Join-Path $tempRoot '[Content_Types].xml') -Value $contentTypes -Encoding UTF8

    $zip = [IO.Path]::ChangeExtension($output, '.zip')
    Remove-Item -LiteralPath $zip -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $output -Force -ErrorAction SilentlyContinue
    Compress-Archive -Path (Join-Path $tempRoot '*') -DestinationPath $zip -Force
    Move-Item -LiteralPath $zip -Destination $output -Force

    Write-Host 'VSIX JWPLC Autocompletado generado.' -ForegroundColor Green
    Write-Host "  $output"
    Write-Output $output
}
finally {
    Remove-Item -LiteralPath $tempRoot -Recurse -Force -ErrorAction SilentlyContinue
}
