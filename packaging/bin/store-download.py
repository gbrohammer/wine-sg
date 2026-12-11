#!/usr/bin/env python3
"""Download a free Microsoft Store app's packages from Microsoft's delivery service.

Usage: store-download.py PRODUCT_ID OUTPUT_DIR [--arch x64] [--list]

Looks the product up in the display catalogue, asks the Windows Update (FE3)
service the Store uses for the files of its category, and downloads the app's
package plus its framework dependencies for the architecture. No account is
needed for free apps. Nothing is installed.
"""
import argparse
import base64
import hashlib
import datetime
import json
import os
import re
import ssl
import sys
import urllib.request
import uuid
import xml.etree.ElementTree as ET
from html import unescape
from xml.sax.saxutils import escape

# fe3 chains to Microsoft Root Certificate Authority 2011, which Windows trusts but
# Linux trust stores lack. Exported from the Windows reference guest's root store;
# SHA-256 847DF6A78497943F27FC72EB93F9A637320A02B561D0A91B09E87A7807ED7C61.
# STORE_ROOT_CA names it; otherwise it is looked for where wine-sg installs it
# (share/wine-sg beside lib/wine-sg), beside this script, and in the source tree.
_HERE = os.path.dirname(os.path.abspath(__file__))
MICROSOFT_ROOT = os.environ.get("STORE_ROOT_CA") or next(
    (p for p in (os.path.join(_HERE, "..", "..", "share", "wine-sg", "MicRooCerAut2011.pem"),
                 os.path.join(_HERE, "MicRooCerAut2011.pem"),
                 os.path.join(_HERE, "..", "certs", "MicRooCerAut2011.pem"))
     if os.path.exists(p)), "MicRooCerAut2011.pem")
FE3_TLS = ssl.create_default_context()
FE3_TLS.load_verify_locations(MICROSOFT_ROOT)

FE3 = "https://fe3.delivery.mp.microsoft.com/ClientWebService/client.asmx"
NS_WU = "http://www.microsoft.com/SoftwareDistribution/Server/ClientWebService"

DEVICE_ATTRIBUTES = "&".join([
    "E:BranchReadinessLevel=CB", "CurrentBranch=ge_release", "OEMModel=Virtual Machine",
    "FlightRing=Retail", "AttrDataVer=21", "SystemManufacturer=Microsoft Corporation",
    "InstallLanguage=en-US", "OSUILocale=en-US", "InstallationType=Client",
    "FlightingBranchName=", "App=WU", "OSArchitecture=AMD64", "UpdateManagementGroup=2",
    "IsFlightingEnabled=0", "IsDeviceRetailDemo=0", "TelemetryLevel=1",
    "OSVersion=10.0.26100.1", "DeviceFamily=Windows.Desktop",
])


def post(url, body, action):
    now = datetime.datetime.now(datetime.timezone.utc)
    stamp = lambda t: t.strftime("%Y-%m-%dT%H:%M:%S.000Z")
    envelope = f"""<s:Envelope xmlns:a="http://www.w3.org/2005/08/addressing" xmlns:s="http://www.w3.org/2003/05/soap-envelope">
<s:Header>
<a:Action s:mustUnderstand="1">http://www.microsoft.com/SoftwareDistribution/Server/ClientWebService/{action}</a:Action>
<a:MessageID>urn:uuid:{uuid.uuid4()}</a:MessageID>
<a:To s:mustUnderstand="1">{url}</a:To>
<o:Security s:mustUnderstand="1" xmlns:o="http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-secext-1.0.xsd">
<Timestamp xmlns="http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd">
<Created>{stamp(now)}</Created><Expires>{stamp(now + datetime.timedelta(minutes=5))}</Expires>
</Timestamp>
<wuws:WindowsUpdateTicketsToken wsu:id="ClientMSA" xmlns:wsu="http://docs.oasis-open.org/wss/2004/01/oasis-200401-wss-wssecurity-utility-1.0.xsd" xmlns:wuws="http://schemas.microsoft.com/msus/2014/10/WindowsUpdateAuthorization">
<TicketType Name="AAD" Version="1.0" Policy="MBI_SSL"></TicketType>
</wuws:WindowsUpdateTicketsToken>
</o:Security>
</s:Header>
<s:Body>{body}</s:Body>
</s:Envelope>"""
    request = urllib.request.Request(url, envelope.encode(), {
        "Content-Type": "application/soap+xml; charset=utf-8",
        "User-Agent": "Windows-Update-Agent/10.0.10011.16384 Client-Protocol/2.50",
    })
    with urllib.request.urlopen(request, timeout=60, context=FE3_TLS) as response:
        return response.read().decode()


def catalogue(product):
    url = (f"https://displaycatalog.mp.microsoft.com/v7.0/products/{product}"
           "?market=US&languages=en-US&fieldsTemplate=Details")
    with urllib.request.urlopen(url, timeout=60) as response:
        data = json.load(response)["Product"]
    sku = data["DisplaySkuAvailabilities"][0]["Sku"]["Properties"]
    return sku["FulfillmentData"]


def get_cookie():
    body = f"""<GetCookie xmlns="{NS_WU}"><oldCookie></oldCookie>
<lastChange>2015-10-21T17:01:07.1472913Z</lastChange>
<currentTime>{datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%S.000Z')}</currentTime>
<protocolVersion>1.40</protocolVersion></GetCookie>"""
    text = post(FE3, body, "GetCookie")
    return re.search(r"<EncryptedData>(.*?)</EncryptedData>", text).group(1)


def sync_updates(cookie, category):
    body = f"""<SyncUpdates xmlns="{NS_WU}">
<cookie><Expiration>2045-03-11T02:02:48Z</Expiration><EncryptedData>{cookie}</EncryptedData></cookie>
<parameters>
<ExpressQuery>false</ExpressQuery>
<InstalledNonLeafUpdateIDs>{''.join(f'<int>{i}</int>' for i in (1, 2, 3, 11, 19, 544, 549, 2359974, 2359977, 5169044, 8788830, 23110993, 23110994, 54341900, 54343656, 59830006, 59830007, 59830008, 60484010, 62450018, 62450019, 62450020, 66027979, 66053150, 97657898, 98822896, 98959022, 98959023, 98959024, 98959025, 98959026, 104433538, 104900364, 105489019, 117765322, 129905029, 130040031, 132387090, 132393049, 133399034, 138537048, 140377312, 143747671, 158941041, 158941042, 158941043, 158941044, 159123858, 159130928, 164836897, 164847386, 164848327, 164852241, 164852246, 164852252, 164852253))}</InstalledNonLeafUpdateIDs>
<OtherCachedUpdateIDs></OtherCachedUpdateIDs>
<SkipSoftwareSync>false</SkipSoftwareSync>
<NeedTwoGroupOutOfScopeUpdates>true</NeedTwoGroupOutOfScopeUpdates>
<FilterAppCategoryIds><CategoryIdentifier><Id>{category}</Id></CategoryIdentifier></FilterAppCategoryIds>
<TreatAppCategoryIdsAsInstalled>true</TreatAppCategoryIdsAsInstalled>
<AlsoPerformRegularSync>false</AlsoPerformRegularSync>
<ComputerSpec/>
<ExtendedUpdateInfoParameters><XmlUpdateFragmentTypes><XmlUpdateFragmentType>Extended</XmlUpdateFragmentType></XmlUpdateFragmentTypes>
<Locales><string>en-US</string><string>en</string></Locales></ExtendedUpdateInfoParameters>
<ClientPreferredLanguages><string>en-US</string></ClientPreferredLanguages>
<ProductsParameters><SyncCurrentVersionOnly>false</SyncCurrentVersionOnly>
<DeviceAttributes>{escape(DEVICE_ATTRIBUTES)}</DeviceAttributes>
<CallerAttributes>Interactive=1;IsSeeker=0;</CallerAttributes><Products/></ProductsParameters>
</parameters></SyncUpdates>"""
    return post(FE3, body, "SyncUpdates")


def file_url(update_id, revision):
    body = f"""<GetExtendedUpdateInfo2 xmlns="{NS_WU}">
<updateIDs><UpdateIdentity><UpdateID>{update_id}</UpdateID><RevisionNumber>{revision}</RevisionNumber></UpdateIdentity></updateIDs>
<infoTypes><XmlUpdateFragmentType>FileUrl</XmlUpdateFragmentType><XmlUpdateFragmentType>FileDecryption</XmlUpdateFragmentType></infoTypes>
<deviceAttributes>{escape(DEVICE_ATTRIBUTES)}</deviceAttributes>
</GetExtendedUpdateInfo2>"""
    text = post(FE3 + "/secured", body, "GetExtendedUpdateInfo2")
    return {digest: unescape(url) for digest, url in re.findall(
        r"<FileDigest>(.*?)</FileDigest><Url>(.*?)</Url>", text)}


def packages(sync_text):
    """Yield (package file name, update id, revision) for each package in the sync answer."""
    root = ET.fromstring(sync_text)
    files, identities = {}, {}
    infos = list(root.iter(f"{{{NS_WU}}}UpdateInfo")) + list(root.iter(f"{{{NS_WU}}}Update"))
    for info in infos:
        local_id = info.findtext(f"{{{NS_WU}}}ID")
        xml = info.findtext(f"{{{NS_WU}}}Xml") or ""
        fragment = ET.fromstring(f"<x>{xml}</x>")
        for f in fragment.iter("File"):
            name = f.get("FileName", "")
            moniker = f.get("InstallerSpecificIdentifier")
            if moniker and not name.endswith((".cab", ".xml")):
                files[local_id] = (moniker + os.path.splitext(name)[1], f.get("Digest"))
        ident = fragment.find("UpdateIdentity")
        if ident is not None and fragment.find(".//SecuredFragment") is not None:
            identities[local_id] = (ident.get("UpdateID"), ident.get("RevisionNumber"))
    for local_id, (update_id, revision) in identities.items():
        if local_id in files:
            yield files[local_id][0], update_id, revision, files[local_id][1]


def wanted(name, family, arch):
    """The newest app package for arch, and the frameworks for arch."""
    parts = os.path.splitext(name)[0].split("_")
    if len(parts) < 5:
        return False
    name_part, _, package_arch = parts[0], parts[1], parts[2]
    if name_part == family.split("_")[0]:
        return package_arch in (arch, "neutral")
    return package_arch == arch


def sha1_of(path):
    """The file's SHA-1 in base64, as the service gives its digests."""
    sha1 = hashlib.sha1()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            sha1.update(block)
    return base64.b64encode(sha1.digest()).decode()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("product")
    parser.add_argument("output")
    parser.add_argument("--arch", default="x64")
    parser.add_argument("--list", action="store_true")
    args = parser.parse_args()

    data = catalogue(args.product)
    family = data["PackageFamilyName"]
    found = list(packages(sync_updates(get_cookie(), data["WuCategoryId"])))
    # Keep only the newest version of each package name (the Store offers older
    # builds for older Windows releases next to the current one).
    newest = {}
    for entry in found:
        parts = entry[0].split("_")
        key = (parts[0], parts[2])
        version = tuple(int(v) for v in parts[1].split("."))
        if key not in newest or version > newest[key][0]:
            newest[key] = (version, entry)
    found = sorted(e for _, e in newest.values())
    for name, update_id, revision, digest in found:
        print(f"{'*' if wanted(name, family, args.arch) else ' '} {name}")
    if args.list:
        return
    os.makedirs(args.output, exist_ok=True)
    for name, update_id, revision, digest in found:
        if not wanted(name, family, args.arch):
            continue
        url = file_url(update_id, revision).get(digest)
        if not url:
            sys.exit(f"no download address for {name}")
        target = os.path.join(args.output, name)
        if os.path.exists(target) and sha1_of(target) == digest:
            print(f"{name} is downloaded already")
            continue
        print(f"downloading {name}")
        urllib.request.urlretrieve(url, target)
        if sha1_of(target) != digest:
            os.unlink(target)
            sys.exit(f"{name}: SHA-1 does not match the service's digest")
        print(f"  SHA-1 matches the service's digest")


if __name__ == "__main__":
    main()
