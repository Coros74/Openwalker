import importlib.util
import pathlib
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("signing", pathlib.Path(__file__).resolve().parents[1] / "signing.py")
signing = importlib.util.module_from_spec(spec)
spec.loader.exec_module(signing)


class SetupTests(unittest.TestCase):
    def test_existing_secret_never_generates_key(self):
        with tempfile.TemporaryDirectory() as td, patch.object(signing, "tool", return_value="gh"), \
                patch.object(signing, "run", return_value=b'[{"name":"ANDROID_KEYSTORE"}]') as run, \
                patch.object(signing, "key_inputs") as keys:
            path = pathlib.Path(td) / "new.p12"
            with self.assertRaisesRegex(RuntimeError, "Preserve existing"):
                signing.setup(path, False)
            self.assertFalse(path.exists())
            keys.assert_not_called()
            self.assertEqual(run.call_count, 1)

    def test_key_creation_reopens_original_certificate(self):
        with tempfile.TemporaryDirectory() as td, patch.object(signing.sys.stdin, "isatty", return_value=True), \
                patch("builtins.input", return_value="fixture"), \
                patch.object(signing.getpass, "getpass", return_value="FixturePasswordOnly12345"):
            path = pathlib.Path(td) / "test.p12"
            new = signing.key_inputs(path, create=True)
            old = signing.key_inputs(path, create=False)
            self.assertEqual(len(new[signing.PREFIX + "CERT_SHA256"]), 64)
            self.assertEqual(new[signing.PREFIX + "CERT_SHA256"], old[signing.PREFIX + "CERT_SHA256"])
            with self.assertRaisesRegex(RuntimeError, "refusing to overwrite"):
                signing.key_inputs(path, create=True)

    def test_existing_secret_added_before_upload_is_preserved(self):
        with tempfile.TemporaryDirectory() as td, patch.object(signing, "tool", return_value="gh"), \
                patch.object(signing, "run", side_effect=[b'[]', b'[{"name":"OPENWALKER_RELEASE_KEYSTORE_B64"}]']) as run, \
                patch("builtins.input", return_value="UPLOAD"):
            path = pathlib.Path(td) / "original.p12"
            path.write_bytes(b"fixture file, not a real key")
            env = {signing.PREFIX + name: "fixture" for name in signing.NAMES[1:]}
            with patch.object(signing, "key_inputs", return_value=env):
                with self.assertRaisesRegex(RuntimeError, "appeared during setup"):
                    signing.setup(path, True)
            self.assertEqual(run.call_count, 2)
            self.assertTrue(path.is_file())


if __name__ == "__main__":
    unittest.main()
