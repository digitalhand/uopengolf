# SPDX-License-Identifier: MIT
"""Fetch pinned ambientCG (CC0) surface maps. Only the Unreal-required images are extracted.

    python3 Plugins/OpenGolfSavanna/Scripts/FetchAmbientCG.py Ground079L Rock029 [--archive ZIP]

Each archive must match its reviewed SHA-256. Its colour, DirectX normal and roughness maps go to
Saved/AssetImport/<asset>, where BuildSavannaGround.py imports them. Most assets are the 2K JPG archive; RESOLUTIONS names the larger ones. If the download host refuses the script, download
<asset>_<resolution>-JPG.zip from https://ambientcg.com/view?id=<asset> in a browser and pass it with --archive
(one asset at a time).
"""
import argparse
import hashlib
from pathlib import Path
import tempfile
from urllib.error import URLError
from urllib.request import Request, urlopen
from zipfile import BadZipFile, ZipFile

ROLES = ('Color', 'NormalDX', 'Roughness')
# asset -> SHA-256 of its reviewed JPG archive, at the asset's resolution.
ASSETS = {
    'Ground079L': '94d7aa2b2a3fa23e4a6212c0e4050ec62fd4fb23e3fe1c598bdae9b6de06a935',  # Club Campestre's desert ground
    'Grass004': 'd7d3f08e8bb1e59aed0c3dbb85ea0b46d5308481f89b6a3fd62c0ec9e862245b',  # the worn tee's short turf
    'Rock029': '88ae30780d19bda3577503df76fda3e2e1c01076f1e76a1d76d6dcd630d48fe2',  # desert rock layer
}
# Assets fetched larger than 2K. Ground079L covers whole waste areas seen from a few metres, so it keeps 4K detail.
RESOLUTIONS = {'Ground079L': '4K'}
# Maps an asset needs besides ROLES: the worn tee blends by height (PrepareTeeScans.py).
EXTRA_ROLES = {'Grass004': ('Displacement',)}
DESTINATION = Path(__file__).resolve().parents[3] / 'Saved/AssetImport'


def resolution(asset):
    return RESOLUTIONS.get(asset, '2K')


def map_name(asset, role):
    """The archive's file name for one map, such as Ground079L_4K-JPG_Color.jpg."""
    return f'{asset}_{resolution(asset)}-JPG_{role}.jpg'


def url(asset):
    return f'https://ambientcg.com/get?file={asset}_{resolution(asset)}-JPG.zip'


def download(asset, archive):
    request = Request(url(asset), headers={'User-Agent': 'UOpenGolf/1.0 (CC0 asset downloader)',
                                           'Accept': 'application/zip,*/*'})
    with urlopen(request, timeout=90) as response:
        Path(archive).write_bytes(response.read())


def extract(asset, archive, destination):
    """Verify the archive, then write its maps. Nothing is written when the checksum differs."""
    archive, destination = Path(archive), Path(destination)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != ASSETS[asset]:
        raise ValueError(f'{asset} archive checksum does not match the reviewed version')
    with ZipFile(archive) as source:
        images = {map_name(asset, role): source.read(map_name(asset, role)) for role in (*ROLES, *EXTRA_ROLES.get(asset, ()))}
    destination.mkdir(parents=True, exist_ok=True)
    for name, data in images.items():
        (destination / name).write_bytes(data)


def fetch(asset, archive=None, destination=DESTINATION):
    target = Path(destination) / asset
    if archive:
        extract(asset, archive, target)
        return target
    with tempfile.TemporaryDirectory() as temporary:
        downloaded = Path(temporary) / f'{asset}.zip'
        download(asset, downloaded)
        extract(asset, downloaded, target)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('assets', nargs='+', choices=sorted(ASSETS))
    parser.add_argument('--archive', type=Path, help='Use a previously downloaded archive (one asset only)')
    parser.add_argument('--destination', type=Path, default=DESTINATION)
    args = parser.parse_args()
    if args.archive and len(args.assets) != 1:
        parser.error('--archive takes exactly one asset')
    for asset in args.assets:
        try:
            target = fetch(asset, args.archive, args.destination)
        except (URLError, OSError, ValueError, BadZipFile, KeyError) as error:
            zip_name = f'{asset}_{resolution(asset)}-JPG.zip'
            parser.exit(1, f'{asset} fetch failed: {error}\n'
                        f'You can download {zip_name} from https://ambientcg.com/view?id={asset} '
                        f'and rerun with {asset} --archive /path/to/{zip_name}.\n')
        print(f'{asset} {resolution(asset)} maps verified: {target}')


if __name__ == '__main__':
    main()
