"""Writes a Chocolatey .nupkg (a zip: the nuspec, tools/, and the OPC parts
NuGet and Chocolatey expect) without nuget.exe or choco.

  make_nupkg.py OUT.nupkg --id ID --version V --title T --summary S
                --description D --project-url U --license-url U --authors A
                --tools DIR
"""
import argparse
import os
import zipfile
from xml.sax.saxutils import escape

p = argparse.ArgumentParser()
p.add_argument("out")
for a in ("id", "version", "title", "summary", "description", "project_url", "license_url", "authors", "tools", "tags"):
    p.add_argument("--" + a.replace("_", "-"), required=a != "tags", default="")
p.add_argument("--store", action="store_true", help="no compression (data that is compressed already, or large)")
o = p.parse_args()

nuspec = f"""<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://schemas.microsoft.com/packaging/2015/06/nuspec.xsd">
  <metadata>
    <id>{escape(o.id)}</id>
    <version>{escape(o.version)}</version>
    <title>{escape(o.title)}</title>
    <authors>{escape(o.authors)}</authors>
    <projectUrl>{escape(o.project_url)}</projectUrl>
    <licenseUrl>{escape(o.license_url)}</licenseUrl>
    <requireLicenseAcceptance>false</requireLicenseAcceptance>
    <summary>{escape(o.summary)}</summary>
    <description>{escape(o.description)}</description>
    <tags>{escape(o.tags)}</tags>
  </metadata>
</package>
"""
# OPC: every extension in the package needs a content type; matching ignores case,
# so one entry per extension (BIK and bik once).
exts = {"rels", "nuspec", "ps1"}
for root, _, files in os.walk(o.tools):
    for f in files:
        if "." in f:
            exts.add(f.rsplit(".", 1)[1].lower())
content_types = ('<?xml version="1.0" encoding="utf-8"?>\n'
                 '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">\n'
                 '  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml" />\n'
                 + "".join(f'  <Default Extension="{escape(e)}" ContentType="application/octet" />\n' for e in sorted(exts - {"rels"}))
                 + "</Types>\n")
rels = f"""<?xml version="1.0" encoding="utf-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Type="http://schemas.microsoft.com/packaging/2010/07/manifest" Target="/{o.id}.nuspec" Id="R1" />
</Relationships>
"""
with zipfile.ZipFile(o.out, "w", zipfile.ZIP_STORED if o.store else zipfile.ZIP_DEFLATED, allowZip64=True) as z:
    z.writestr(f"{o.id}.nuspec", nuspec)
    z.writestr("[Content_Types].xml", content_types)
    z.writestr("_rels/.rels", rels)
    for root, _, files in os.walk(o.tools):
        for f in sorted(files):
            full = os.path.join(root, f)
            z.write(full, "tools/" + os.path.relpath(full, o.tools).replace(os.sep, "/"))
print(o.out)
