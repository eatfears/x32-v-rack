"""Собрать macOS ICNS из общей иконки приложения средствами macOS."""
from pathlib import Path
import struct
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def main():
    source = (ROOT / 'src/resources/rack/x32-rack.ico').read_bytes()
    count = struct.unpack_from('<H', source, 4)[0]
    images = {}
    for index in range(count):
        width, height, _, _, _, _, length, offset = struct.unpack_from(
            '<BBBBHHII', source, 6 + index * 16)
        if width == height:
            images[width or 256] = source[offset:offset + length]

    with tempfile.TemporaryDirectory(prefix='x32-icon-') as directory:
        temporary = Path(directory)
        iconset = temporary / 'X32Rack.iconset'
        iconset.mkdir()
        chunks = []
        types = {16: ('icp4', 'ic11'), 32: ('icp5', 'ic12'),
                 128: ('ic07', 'ic13'), 256: ('ic08', 'ic14'),
                 512: ('ic09', 'ic10')}
        for size in (16, 32, 128, 256, 512):
            for scale in (1, 2):
                pixels = size * scale
                available = min((value for value in images if value >= pixels),
                                default=max(images))
                original = temporary / f'source-{available}.png'
                original.write_bytes(images[available])
                suffix = '@2x' if scale == 2 else ''
                output = iconset / f'icon_{size}x{size}{suffix}.png'
                subprocess.run(['sips', '-s', 'format', 'png', '-z', str(pixels), str(pixels),
                                str(original), '--out', str(output)],
                               check=True, stdout=subprocess.DEVNULL)
                payload = output.read_bytes()
                kind = types[size][scale - 1].encode('ascii')
                chunks.append(kind + struct.pack('>I', len(payload) + 8) + payload)
        payload = b''.join(chunks)
        (ROOT / 'src/resources/rack/x32-rack.icns').write_bytes(
            b'icns' + struct.pack('>I', len(payload) + 8) + payload)


if __name__ == '__main__':
    main()
