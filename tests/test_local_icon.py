"""Opt-in local icon staging; no installed game artwork is required."""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

PORT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "tools"))
from build_android import stage_local_icon

try:
    from PIL import Image
except ImportError:
    Image = None


@unittest.skipIf(Image is None, "Pillow is needed for optional icon staging")
class LocalLauncherIcon(unittest.TestCase):
    def test_png_staging_preserves_original(self):
        build = PORT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=build) as directory:
            root = Path(directory)
            source = root / "original.png"
            Image.new("RGBA", (200, 100), (35, 160, 130, 255)).save(source)
            digest = hashlib.sha256(source.read_bytes()).digest()
            output = stage_local_icon(source, root / "generated-res")
            self.assertEqual(output.name, "mipmap-xxxhdpi")
            with Image.open(output / "ic_launcher_local.png") as image:
                self.assertEqual(image.size, (192, 192))
                self.assertEqual(image.getpixel((96, 96)), (35, 160, 130, 255))
                self.assertEqual(image.getpixel((96, 0))[3], 0)
            with Image.open(output / "ic_launcher_local_round.png") as image:
                self.assertEqual(image.size, (192, 192))
                self.assertEqual(image.getpixel((0, 0))[3], 0)
                self.assertEqual(image.getpixel((96, 96))[3], 255)
            self.assertEqual(hashlib.sha256(source.read_bytes()).digest(), digest)

    def test_ico_staging(self):
        build = PORT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=build) as directory:
            root = Path(directory)
            source = root / "original.ico"
            Image.new("RGBA", (256, 256), (210, 175, 80, 255)).save(source, sizes=[(32, 32), (256, 256)])
            output = stage_local_icon(source, root / "res")
            with Image.open(output / "ic_launcher_local.png") as image:
                self.assertEqual(image.size, (192, 192))
                self.assertEqual(image.getpixel((96, 96)), (210, 175, 80, 255))

    def test_reject_executable(self):
        with self.assertRaises(ValueError):
            stage_local_icon(Path("example.exe"))
