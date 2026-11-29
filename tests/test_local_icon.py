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
            self.assertEqual(output.name, "generated-res")
            with Image.open(output / "mipmap-xxxhdpi/ic_launcher.png") as image:
                self.assertEqual(image.size, (192, 192))
                self.assertEqual(image.getpixel((96, 96)), (35, 160, 130, 255))
                self.assertEqual(image.getpixel((96, 0)), (0, 0, 0, 255))
            with Image.open(output / "mipmap-xxxhdpi/ic_launcher_round.png") as image:
                self.assertEqual(image.size, (192, 192))
                self.assertEqual(image.getpixel((0, 0))[3], 0)
                self.assertEqual(image.getpixel((96, 96))[3], 255)
            with Image.open(output / "drawable-xxxhdpi/ic_launcher_foreground.png") as image:
                self.assertEqual(image.size, (432, 432))
                self.assertEqual(image.getpixel((216, 216)), (35, 160, 130, 255))
                self.assertEqual(image.getpixel((0, 0))[3], 0)
            for name in ("ic_launcher", "ic_launcher_round"):
                import xml.etree.ElementTree as ET
                adaptive = ET.parse(output / f"mipmap-anydpi-v26/{name}.xml").getroot()
                self.assertEqual(adaptive.tag, "adaptive-icon")
                self.assertEqual(adaptive.find("background").get("{http://schemas.android.com/apk/res/android}drawable"),
                                 "@color/ic_launcher_background")
                self.assertEqual(adaptive.find("foreground").get("{http://schemas.android.com/apk/res/android}drawable"),
                                 "@drawable/ic_launcher_foreground")
            colors = ET.parse(output / "values/launcher_colors.xml").getroot()
            self.assertEqual(colors.find("color[@name='ic_launcher_background']").text, "#000000")
            self.assertEqual(hashlib.sha256(source.read_bytes()).digest(), digest)

    def test_ico_staging(self):
        build = PORT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=build) as directory:
            root = Path(directory)
            source = root / "original.ico"
            Image.new("RGBA", (256, 256), (210, 175, 80, 255)).save(source, sizes=[(32, 32), (256, 256)])
            output = stage_local_icon(source, root / "res")
            with Image.open(output / "mipmap-xxxhdpi/ic_launcher.png") as image:
                self.assertEqual(image.size, (192, 192))
                self.assertEqual(image.getpixel((96, 96)), (210, 175, 80, 255))

    def test_reject_executable(self):
        with self.assertRaises(ValueError):
            stage_local_icon(Path("example.exe"))

    def test_jpeg_trims_black_border_and_preserves_aspect(self):
        (PORT / "build").mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=PORT / "build") as directory:
            root = Path(directory)
            for suffix in (".jpg", ".jpeg"):
                source = root / ("art" + suffix)
                image = Image.new("RGB", (600, 400), "black")
                image.paste((240, 170, 80), (150, 150, 450, 250))
                image.save(source, quality=98)
                digest = hashlib.sha256(source.read_bytes()).digest()
                output = stage_local_icon(source, root / "res")
                with Image.open(output / "drawable-xxxhdpi/ic_launcher_foreground.png") as icon:
                    box = icon.getchannel("A").getbbox()
                    width, height = box[2] - box[0], box[3] - box[1]
                    self.assertGreater(width, 225)  # trimmed art, not the entire original canvas
                    self.assertLessEqual(width, round(432 * .66))
                    self.assertAlmostEqual(width / height, 3, delta=.15)
                    self.assertAlmostEqual((box[0] + box[2]) / 2, 216, delta=.5)
                    self.assertAlmostEqual((box[1] + box[3]) / 2, 216, delta=.5)
                self.assertEqual(hashlib.sha256(source.read_bytes()).digest(), digest)
