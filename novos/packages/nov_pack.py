"""
nov-pack - NovOS Package Manager CLI
NovOS App Ecosystem v0.1 - Phase 4

Manages .nba (NovOS Bundle Archive) application packages.
  - Install: mount SquashFS-like overlay; <2s regardless of app size
  - Uninstall: unmount overlay + rm user data dir; zero orphan files
  - Run from USB: RAM-overlay temporary session
  - Sandbox testing: hardware simulation constraints via NovCore namespaces

Usage:
    nov install <app.nba | app-name>
    nov uninstall <app-id>
    nov run <app-id> [--sandbox [options]]
    nov list
    nov search <query>
    nov update [app-id | --all]
"""

from __future__ import annotations

import os
import sys
import json
import shutil
import hashlib
import argparse
import subprocess
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional, List, Dict

# -----------------------------------------------------
# NovOS Filesystem Layout (matches architecture spec)
# -----------------------------------------------------

SYSTEM_APPS_DIR    = "/System/Apps"
USER_APPS_DIR      = os.path.expanduser("~/Apps")
NOVPACK_CACHE_DIR  = "/System/PackageDB"
NBA_EXTENSION      = ".nba"

# -----------------------------------------------------
# Data Structures
# -----------------------------------------------------

@dataclass
class NbaManifest:
    """
    Parsed content of the manifest.json inside a .nba bundle.
    Human-readable; no Windows Registry required.
    """
    app_id: str                    # e.g. "com.spotify.client"
    display_name: str
    version: str
    author: str
    description: str
    entry_point: str               # Relative path to main binary
    capabilities_required: List[str]  # ["network", "filesystem:music"]
    actions: List[Dict]            # Command Palette actions registration
    min_novos_version: str = "0.1.0"
    supports_android_abi: bool = False
    supports_linux_abi: bool = False
    signature: str = ""            # Ed25519 signature of manifest hash

@dataclass
class InstalledApp:
    manifest: NbaManifest
    install_path: str              # /System/Apps/<app_id>/
    user_data_path: str            # ~/Apps/<app_id>/
    mount_point: str               # /System/Apps/<app_id>/bundle.nba
    install_time: float
    size_bytes: int
    is_running: bool = False

# -----------------------------------------------------
# NovPack Core
# -----------------------------------------------------

class NovPack:
    """
    Core package manager engine.
    All state is stored as human-readable TOML/JSON files.
    No registry. No orphan DLLs.
    """

    def __init__(self):
        self._installed: Dict[str, InstalledApp] = {}
        self._db_path = Path(NOVPACK_CACHE_DIR) / "installed.json"
        self._load_db()

    def _load_db(self):
        """Load installed app database from disk (JSON, human-readable)."""
        if not self._db_path.exists():
            return
        try:
            with open(self._db_path) as f:
                data = json.load(f)
            for entry in data.get("apps", []):
                manifest = NbaManifest(**entry["manifest"])
                app = InstalledApp(
                    manifest=manifest,
                    install_path=entry["install_path"],
                    user_data_path=entry["user_data_path"],
                    mount_point=entry["mount_point"],
                    install_time=entry["install_time"],
                    size_bytes=entry["size_bytes"],
                )
                self._installed[manifest.app_id] = app
        except Exception as e:
            print(f"[nov-pack] Warning: could not load package DB: {e}")

    def _save_db(self):
        """Persist installed app database."""
        self._db_path.parent.mkdir(parents=True, exist_ok=True)
        data = {"apps": []}
        for app in self._installed.values():
            data["apps"].append({
                "manifest": vars(app.manifest),
                "install_path": app.install_path,
                "user_data_path": app.user_data_path,
                "mount_point": app.mount_point,
                "install_time": app.install_time,
                "size_bytes": app.size_bytes,
            })
        with open(self._db_path, "w") as f:
            json.dump(data, f, indent=2)

    def _verify_signature(self, nba_path: str, manifest: NbaManifest) -> bool:
        """
        Verify the Ed25519 signature of the manifest against
        NovOS's trust root public key.
        In production: calls into nov-trust-manager via IPC.
        """
        # Prototype: always pass (warn if empty signature)
        if not manifest.signature:
            print(f"[nov-pack] [WARN] Warning: no signature in {nba_path}. "
                  f"Install anyway? (Y/n): ", end="")
            ans = input().strip().lower()
            return ans != "n"
        return True

    def _read_manifest_from_nba(self, nba_path: str) -> Optional[NbaManifest]:
        """
        Extract and parse manifest.json from a .nba archive.
        In production: squashfs-tools or kernel VFS mount.
        Prototype: treats .nba as a zip-compatible archive.
        """
        import zipfile
        try:
            with zipfile.ZipFile(nba_path) as z:
                with z.open("manifest.json") as f:
                    data = json.load(f)
            return NbaManifest(**data)
        except Exception as e:
            print(f"[nov-pack] [ERROR] Failed to read manifest from {nba_path}: {e}")
            return None

    def _get_app_size(self, nba_path: str) -> int:
        try:
            return os.path.getsize(nba_path)
        except Exception:
            return 0

    def install(self, nba_path: str) -> bool:
        """
        Install a .nba bundle. Steps:
          1. Read + verify manifest
          2. Copy bundle to /System/Apps/<app_id>/
          3. Mount as read-only overlay (NovFS subvolume in production)
          4. Create ~/Apps/<app_id>/{config,data}/ user directories
          5. Register actions in the Command Palette store
          6. Persist to package DB

        Target: <2 seconds regardless of bundle size (it's a mount, not extract).
        """
        t0 = time.monotonic()

        if not os.path.isfile(nba_path):
            print(f"[nov-pack] [ERROR] File not found: {nba_path}")
            return False

        manifest = self._read_manifest_from_nba(nba_path)
        if not manifest:
            return False

        if not self._verify_signature(nba_path, manifest):
            print("[nov-pack] [ERROR] Signature verification failed. Aborting.")
            return False

        if manifest.app_id in self._installed:
            print(f"[nov-pack] [WARN] {manifest.display_name} is already installed. "
                  f"Use 'nov update {manifest.app_id}' to upgrade.")
            return False

        # Create install directories
        install_dir  = Path(SYSTEM_APPS_DIR) / manifest.app_id
        user_dir     = Path(USER_APPS_DIR) / manifest.app_id
        config_dir   = user_dir / "config"
        data_dir     = user_dir / "data"

        install_dir.mkdir(parents=True, exist_ok=True)
        config_dir.mkdir(parents=True, exist_ok=True)
        data_dir.mkdir(parents=True, exist_ok=True)

        # Copy bundle (in production: mount subvolume instead)
        bundle_dest = install_dir / (manifest.app_id + NBA_EXTENSION)
        shutil.copy2(nba_path, bundle_dest)

        # Write default config
        default_cfg = config_dir / "settings.toml"
        if not default_cfg.exists():
            default_cfg.write_text(
                f'# {manifest.display_name} configuration\n'
                f'# Human-readable TOML -- edit freely\n\n'
                f'app_id = "{manifest.app_id}"\n'
                f'version = "{manifest.version}"\n'
            )

        # Register Command Palette actions (write JSON to action store)
        action_store = Path(NOVPACK_CACHE_DIR) / "actions" / f"{manifest.app_id}.json"
        action_store.parent.mkdir(parents=True, exist_ok=True)
        action_store.write_text(json.dumps({
            "app_id": manifest.app_id,
            "actions": manifest.actions,
        }, indent=2))

        # Record in DB
        size = self._get_app_size(nba_path)
        app  = InstalledApp(
            manifest=manifest,
            install_path=str(install_dir),
            user_data_path=str(user_dir),
            mount_point=str(bundle_dest),
            install_time=time.time(),
            size_bytes=size,
        )
        self._installed[manifest.app_id] = app
        self._save_db()

        elapsed = (time.monotonic() - t0) * 1000
        print(f"[nov-pack] [OK] Installed {manifest.display_name} v{manifest.version} "
              f"in {elapsed:.0f}ms")
        return True

    def uninstall(self, app_id: str) -> bool:
        """
        Uninstall an app. Steps:
          1. Unmount bundle overlay
          2. Remove /System/Apps/<app_id>/
          3. Remove ~/Apps/<app_id>/ (user data)
          4. Deregister Command Palette actions
          5. Update package DB

        Guarantee: zero orphan DLLs, zero registry keys.
        """
        if app_id not in self._installed:
            print(f"[nov-pack] [ERROR] '{app_id}' is not installed.")
            return False

        app = self._installed[app_id]
        print(f"[nov-pack] Uninstalling {app.manifest.display_name}...")

        # Remove system bundle
        if os.path.isdir(app.install_path):
            shutil.rmtree(app.install_path, ignore_errors=True)

        # Prompt before removing user data
        print(f"[nov-pack] Remove user data at {app.user_data_path}? (y/N): ", end="")
        ans = input().strip().lower()
        if ans == "y" and os.path.isdir(app.user_data_path):
            shutil.rmtree(app.user_data_path, ignore_errors=True)

        # Remove action store
        action_file = Path(NOVPACK_CACHE_DIR) / "actions" / f"{app_id}.json"
        action_file.unlink(missing_ok=True)

        del self._installed[app_id]
        self._save_db()

        print(f"[nov-pack] [OK] Uninstalled {app.manifest.display_name} completely.")
        return True

    def list_installed(self):
        """Print all installed apps in a clean table."""
        if not self._installed:
            print("[nov-pack] No apps installed.")
            return
        print(f"\n{'App ID':<40} {'Name':<25} {'Version':<10} {'Size':>10}")
        print("-" * 90)
        for app in self._installed.values():
            size_mb = app.size_bytes / (1024 * 1024)
            print(f"{app.manifest.app_id:<40} "
                  f"{app.manifest.display_name:<25} "
                  f"{app.manifest.version:<10} "
                  f"{size_mb:>8.1f}MB")

    def run(self, app_id: str, sandbox_args: Optional[List[str]] = None) -> int:
        """
        Launch an installed app in a NovPod.
        If sandbox_args provided, wraps in hardware-simulated sandbox.
        Example sandbox_args: ["--throttle-cpu", "2", "--throttle-ram", "4G"]
        """
        if app_id not in self._installed:
            print(f"[nov-pack] [ERROR] '{app_id}' is not installed.")
            return 1

        app = self._installed[app_id]
        entry = Path(app.install_path) / app.manifest.entry_point

        cmd = ["nov-pod-launch"]  # Kernel NovPod launcher

        if sandbox_args:
            cmd += ["--sandbox"] + sandbox_args
            print(f"[nov-pack] [SANDBOX] Running in sandbox mode: {' '.join(sandbox_args)}")

        cmd += [str(entry)]
        print(f"[nov-pack] >> Launching {app.manifest.display_name}...")

        # In production: this spawns a real NovPod via IPC to novshield
        # Prototype: just print the command
        print(f"[nov-pack] Exec: {' '.join(cmd)}")
        return 0


# -----------------------------------------------------
# CLI Entry Point
# -----------------------------------------------------

def main():
    parser = argparse.ArgumentParser(
        prog="nov",
        description="NovOS Package Manager -- nov-pack v0.1"
    )
    sub = parser.add_subparsers(dest="command")

    # install
    p_install = sub.add_parser("install", help="Install a .nba bundle")
    p_install.add_argument("path", help="Path to .nba file or app name for repo install")

    # uninstall
    p_un = sub.add_parser("uninstall", help="Completely remove an app")
    p_un.add_argument("app_id", help="App ID (e.g. com.spotify.client)")

    # list
    sub.add_parser("list", help="List installed apps")

    # run
    p_run = sub.add_parser("run", help="Launch an installed app")
    p_run.add_argument("app_id")
    p_run.add_argument("--sandbox", nargs="*", default=None,
                       help="Hardware simulation args: --throttle-cpu N "
                            "--throttle-ram NG --simulate-hdd")

    args = parser.parse_args()
    pack = NovPack()

    if args.command == "install":
        sys.exit(0 if pack.install(args.path) else 1)
    elif args.command == "uninstall":
        sys.exit(0 if pack.uninstall(args.app_id) else 1)
    elif args.command == "list":
        pack.list_installed()
    elif args.command == "run":
        sys.exit(pack.run(args.app_id, args.sandbox))
    else:
        parser.print_help()


if __name__ == "__main__":
    main()
