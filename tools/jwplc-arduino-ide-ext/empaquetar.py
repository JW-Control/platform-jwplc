#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 JW Control
# SPDX-License-Identifier: GPL-3.0-or-later
"""Arma jwplc-autocompletado.vsix sin npm (mismo formato que genera @vscode/vsce).

Un .vsix es un zip con [Content_Types].xml, extension.vsixmanifest y la extensión en
extension/. Uso: python3 empaquetar.py [salida.vsix]
"""
import json, os, sys, zipfile
from xml.sax.saxutils import escape

AQUI = os.path.dirname(os.path.abspath(__file__))
ARCHIVOS = ["package.json", "extension.js", "lib/autocompletado.js", "lib/catalogo.js", "README.md"]

pkg = json.load(open(os.path.join(AQUI, "package.json"), encoding="utf-8"))
salida = sys.argv[1] if len(sys.argv) > 1 else os.path.join(AQUI, f"{pkg['name']}-{pkg['version']}.vsix")
e = lambda s: escape(str(s), {'"': "&quot;"})

manifiesto = f"""<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011" xmlns:d="http://schemas.microsoft.com/developer/vsx-schema-design/2011">
  <Metadata>
    <Identity Language="en-US" Id="{e(pkg['name'])}" Version="{e(pkg['version'])}" Publisher="{e(pkg['publisher'])}" />
    <DisplayName>{e(pkg['displayName'])}</DisplayName>
    <Description xml:space="preserve">{e(pkg['description'])}</Description>
    <Tags>arduino,jwplc</Tags>
    <Categories>{e(','.join(pkg.get('categories', [])))}</Categories>
    <GalleryFlags>Public</GalleryFlags>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="{e(pkg['engines']['vscode'])}" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionDependencies" Value="" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionPack" Value="" />
      <Property Id="Microsoft.VisualStudio.Code.ExtensionKind" Value="workspace" />
      <Property Id="Microsoft.VisualStudio.Services.Links.Source" Value="{e(pkg['repository']['url'])}" />
    </Properties>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true" />
  </Assets>
</PackageManifest>
"""

tipos = """<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension=".json" ContentType="application/json" />
  <Default Extension=".js" ContentType="application/javascript" />
  <Default Extension=".md" ContentType="text/markdown" />
  <Default Extension=".vsixmanifest" ContentType="text/xml" />
</Types>
"""

with zipfile.ZipFile(salida, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("[Content_Types].xml", tipos)
    z.writestr("extension.vsixmanifest", manifiesto)
    for f in ARCHIVOS:
        z.write(os.path.join(AQUI, f), "extension/" + f)
print(salida, os.path.getsize(salida), "bytes")
