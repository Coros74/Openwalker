#!/usr/bin/env python3
"""Owner-side Android signing setup. Secrets never appear in CLI arguments or output."""
import argparse
import base64
import getpass
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
REPO = "Coros74/Openwalker"
DEFAULT = Path.home() / ".openwalker-signing" / "openwalker-release.p12"
PREFIX = "OPENWALKER_RELEASE_"
NAMES = ("KEYSTORE_B64", "STORE_PASSWORD", "KEY_ALIAS", "KEY_PASSWORD", "CERT_SHA256")


def run(argv, *, env=None, data=None, capture=False):
    return subprocess.run(argv, input=data, env=env, stdout=subprocess.PIPE if capture else None,
                          check=True).stdout


def tool(name):
    path = shutil.which(name)
    if not path:
        raise RuntimeError(f"{name} not found on PATH.")
    return path


def read_password(prompt):
    pw = getpass.getpass(prompt)
    if not pw:
        raise RuntimeError("Password cannot be empty.")
    return pw


def key_inputs(path, *, create):
    if not sys.stdin.isatty():
        raise RuntimeError("Run this interactively in a local terminal.")
    keytool = tool("keytool")
    alias = input("Key alias [openwalker]: ").strip() or "openwalker"
    if not alias or any(c in alias for c in "\r\n\0"):
        raise RuntimeError("Invalid key alias.")
    password = read_password("Keystore password (hidden): ")
    if create:
        if len(password) < 12:
            raise RuntimeError("Use a unique password of at least 12 characters.")
        if password != read_password("Confirm keystore password: "):
            raise RuntimeError("Passwords did not match.")
        key_password = password  # PKCS12 uses one password for store and key.
    else:
        key_password = getpass.getpass("Key password (Enter if same as keystore): ") or password
    env = os.environ.copy()
    env.update({PREFIX + "KEYSTORE": str(path), PREFIX + "STORE_PASSWORD": password,
                PREFIX + "KEY_ALIAS": alias, PREFIX + "KEY_PASSWORD": key_password})
    base = [keytool, "-keystore", str(path), "-alias", alias,
            "-storepass:env", PREFIX + "STORE_PASSWORD"]
    if create:
        # Exclusive create: do not accidentally replace any existing identity.
        if path.exists():
            raise RuntimeError("Keystore appeared during setup; refusing to overwrite.")
        path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
        if os.name != "nt":
            os.umask(0o077)
        run(base + ["-genkeypair", "-storetype", "PKCS12", "-keyalg", "RSA",
                    "-keysize", "3072", "-validity", "36500", "-dname", "CN=OpenWalker, OU=Release",
                    "-keypass:env", PREFIX + "KEY_PASSWORD", "-noprompt"], env=env)
    # Export the public certificate and check access to the private key with a
    # certificate-signing request (discarded). Neither operation exports the key.
    cert = run(base + ["-exportcert"], env=env, capture=True)
    run(base + ["-certreq", "-keypass:env", PREFIX + "KEY_PASSWORD"], env=env, capture=True)
    digest = hashlib.sha256(cert).hexdigest()
    env[PREFIX + "CERT_SHA256"] = digest
    print("Public certificate SHA-256:", digest)
    return env


def setup(path, existing):
    gh = tool("gh")
    # The GitHub CLI must be authenticated as an account with secret access.
    # List metadata only, not secret values; fail before generating a key if
    # existing signing material might need preservation.
    result = run([gh, "secret", "list", "--repo", REPO, "--json", "name"], capture=True)
    names = {x["name"] for x in json.loads(result)}
    related = sorted(n for n in names if n.startswith(PREFIX)
                     or any(word in n.upper() for word in ("KEYSTORE", "ANDROID_SIGN", "APK_SIGN", "RELEASE_KEY", "SIGNING")))
    if related:
        print("Existing potential signing secrets (names only):", ", ".join(related))
        raise RuntimeError("Preserve existing secrets. Do not generate/overwrite a key. See README recovery instructions.")
    if path.exists() and not existing:
        raise RuntimeError("Keystore already exists. Run setup --existing to preserve and register it.")
    if existing and not path.is_file():
        raise RuntimeError("Existing keystore file not found.")
    print("Keystore location:", path)
    if not existing:
        print("Confirm this is a new signing identity, not a replacement for a prior release key.")
        if input("Type CREATE to continue: ").strip() != "CREATE":
            return
    env = key_inputs(path, create=not existing)
    # Base64 isn't encryption; GitHub encrypts its stored secret. The file is
    # encrypted by the keystore password and remains with the owner offline.
    values = {"KEYSTORE_B64": base64.b64encode(path.read_bytes()),
              **{n: env[PREFIX + n].encode("utf-8") for n in NAMES[1:]}}
    if len(values["KEYSTORE_B64"]) > 48 * 1024:
        raise RuntimeError("Keystore exceeds GitHub's per-secret size limit. Use the existing-key recovery instructions.")
    print("Keep the keystore file and its password/alias in separate secure offline backups.")
    print("Verify you have recorded the public fingerprint above before uploading.")
    if input("Type UPLOAD to store credentials in Actions secrets: ").strip() != "UPLOAD":
        print("No secrets uploaded. Keep the keystore; use setup --existing next time.")
        return
    # Recheck immediately before upload; don't knowingly overwrite any secret.
    again = run([gh, "secret", "list", "--repo", REPO, "--json", "name"], capture=True)
    current = {x["name"] for x in json.loads(again)}
    if any(PREFIX + n in current for n in NAMES):
        raise RuntimeError("Signing secrets appeared during setup; refusing to overwrite.")
    try:
        for name, data in values.items():
            run([gh, "secret", "set", PREFIX + name, "--repo", REPO], data=data)
    except subprocess.CalledProcessError:
        raise RuntimeError("Secret upload interrupted. Preserve the local key; use the recovery instructions to finish without replacing it.") from None
    uploaded = {x["name"] for x in json.loads(run([gh, "secret", "list", "--repo", REPO,
                                                   "--json", "name"], capture=True))}
    if not all(PREFIX + name in uploaded for name in NAMES):
        raise RuntimeError("Not all signing secret names were confirmed.")
    print("All five signing secrets exist. No secret values printed.")
    print("Keep", path, "and the password/alias/fingerprint offline; GitHub cannot return stored values.")


def build(path, sdk):
    if not path.is_file():
        raise RuntimeError("Keystore file not found. Restore your original signing identity; do not generate a replacement.")
    env = key_inputs(path, create=False)
    pinned = input("Expected release SHA-256 (from your offline backup): ").strip().replace(":", "").lower()
    if pinned != env[PREFIX + "CERT_SHA256"]:
        raise RuntimeError("Release certificate does not match the original fingerprint.")
    if sdk:
        run([tool("bash"), str(ROOT / "platforms/android/build-sdk.sh"), "release"], env=env)
    else:
        # Gradle and SDK are installed locally; debug tasks remain independent.
        run([tool("gradle"), "-p", str(ROOT / "platforms/android"), ":app:assembleRelease",
             "--no-daemon"], env=env)
        apk = ROOT / "platforms/android/app/build/outputs/apk/release/app-release.apk"
        sdk_root = os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT")
        if not sdk_root:
            raise RuntimeError("Set ANDROID_HOME to verify the generated Gradle release APK.")
        signer = Path(sdk_root) / "build-tools/35.0.0" / ("apksigner.bat" if os.name == "nt" else "apksigner")
        info = run([str(signer), "verify", "--verbose", "--print-certs", str(apk)], capture=True).decode()
        import re
        signers = re.findall(r"^Signer #[0-9]+ certificate SHA-256 digest: ([0-9a-fA-F]+)$", info, re.M)
        if [s.lower() for s in signers] != [pinned]:
            raise RuntimeError("The generated APK signature does not match the pinned release certificate.")
    print("Verified release APK:", ROOT / "platforms/android/app/build/outputs/apk/release/app-release.apk")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subs = parser.add_subparsers(dest="action", required=True)
    for action in ("setup", "build"):
        sub = subs.add_parser(action)
        sub.add_argument("--keystore", type=Path, default=DEFAULT)
        if action == "setup":
            sub.add_argument("--existing", action="store_true", help="Use a previously created keystore, never generate a new key.")
        else:
            sub.add_argument("--sdk", action="store_true", help="Use the Linux SDK-only build instead of Gradle.")
    args = parser.parse_args()
    path = args.keystore.expanduser().resolve()
    try:
        if path == ROOT or ROOT in path.parents:
            raise RuntimeError("Keep the release key outside the Git checkout.")
        if args.action == "setup":
            setup(path, args.existing)
        else:
            build(path, args.sdk)
    except (RuntimeError, OSError, subprocess.CalledProcessError, ValueError) as e:
        # Avoid including any subprocess arguments or environment values in errors.
        print(str(e) if isinstance(e, RuntimeError)
              else "Signing/setup command failed. Check tool output without sharing credentials.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
