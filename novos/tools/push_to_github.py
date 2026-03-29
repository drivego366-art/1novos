"""
NovOS GitHub Push Setup Script
tools/push_to_github.py

Sets up Git (if needed) and pushes NovOS to GitHub so that
GitHub Actions automatically builds the ISO — no WSL2, no admin needed.

Usage:
    python d:\\1novos\\novos\\tools\\push_to_github.py

What this does:
    1. Downloads portable Git for Windows (no installer, no admin)
    2. Initializes the repo in d:\\1novos
    3. Guides you to create a free GitHub repo
    4. Pushes all NovOS code
    5. GitHub Actions runs automatically and builds NovOS.iso
    6. You download the ISO from the Actions artifacts tab
"""

import os
import sys
import json
import time
import shutil
import zipfile
import subprocess
import urllib.request
from pathlib import Path

# ─────────────────────────────────────────────────────────────
NOVOS_ROOT  = Path(__file__).parent.parent.parent   # d:\1novos
TOOLS_DIR   = NOVOS_ROOT / "novos" / "tools"
GIT_DIR     = TOOLS_DIR / "portable_git"
GIT_EXE     = GIT_DIR / "cmd" / "git.exe"

# Portable Git for Windows (no admin, no installer needed)
GIT_PORTABLE_URL = (
    "https://github.com/git-for-windows/git/releases/download/"
    "v2.44.0.windows.1/PortableGit-2.44.0-64-bit.7z.exe"
)
GIT_PORTABLE_ZIP_URL = (
    "https://github.com/git-for-windows/git/releases/download/"
    "v2.44.0.windows.1/MinGit-2.44.0-64-bit.zip"
)
# ─────────────────────────────────────────────────────────────

def banner(msg):
    print(f"\n{'='*60}")
    print(f"  {msg}")
    print(f"{'='*60}\n")

def step(msg):   print(f"  [OK] {msg}")
def info(msg):   print(f"  [..] {msg}")
def warn(msg):   print(f"  [!!] {msg}")
def ask(prompt): return input(f"  [?]  {prompt}: ").strip()

def download_file(url: str, dest: Path, label: str = ""):
    """Download with progress bar."""
    label = label or dest.name
    info(f"Downloading {label}...")
    
    def progress(count, block, total):
        if total > 0:
            pct = min(100, count * block * 100 // total)
            filled = pct // 5
            bar = '#' * filled + '.' * (20 - filled)
            print(f"\r    [{bar}] {pct}%", end="", flush=True)

    urllib.request.urlretrieve(url, dest, reporthook=progress)
    print()  # newline after progress bar
    step(f"Downloaded: {dest.name} ({dest.stat().st_size // 1024}KB)")

def find_git():
    """Find git: system PATH first, then our portable copy."""
    # System git
    sys_git = shutil.which("git")
    if sys_git:
        return Path(sys_git)
    # Portable git we downloaded
    if GIT_EXE.exists():
        return GIT_EXE
    return None

def install_portable_git() -> Path:
    """Download MinGit (portable, zip-based, no admin) and extract."""
    banner("Installing Portable Git (no admin required)")
    GIT_DIR.mkdir(parents=True, exist_ok=True)
    
    zip_path = TOOLS_DIR / "mingit.zip"
    
    if not zip_path.exists():
        info("git not found on PATH. Downloading MinGit (portable, ~45MB)...")
        try:
            download_file(GIT_PORTABLE_ZIP_URL, zip_path, "MinGit portable")
        except Exception as e:
            warn(f"Auto-download failed: {e}")
            print()
            print("  Please manually download MinGit from:")
            print(f"  {GIT_PORTABLE_ZIP_URL}")
            print(f"  Save it to: {zip_path}")
            print()
            input("  Press ENTER after downloading...")
    
    info("Extracting MinGit...")
    with zipfile.ZipFile(zip_path, 'r') as z:
        z.extractall(GIT_DIR)
    step("MinGit extracted")
    
    if not GIT_EXE.exists():
        raise FileNotFoundError(
            f"git.exe not found at {GIT_EXE}. "
            "The ZIP layout may have changed — check the extraction."
        )
    
    step(f"Portable Git ready at: {GIT_EXE}")
    return GIT_EXE

def git(*args, cwd=NOVOS_ROOT, check=True, capture=False):
    """Run a git command using our git binary."""
    git_bin = find_git()
    if not git_bin:
        git_bin = install_portable_git()
    
    cmd = [str(git_bin)] + list(args)
    if capture:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
        return r.stdout.strip()
    else:
        return subprocess.run(cmd, cwd=cwd, check=check)

def setup_git_identity():
    """Configure git user name and email if not set."""
    try:
        name  = git("config", "--global", "user.name",  capture=True)
        email = git("config", "--global", "user.email", capture=True)
        if name and email:
            step(f"Git identity: {name} <{email}>")
            return
    except Exception:
        pass
    
    print()
    print("  Git needs your name and email for commits (stored locally only).")
    name  = ask("Your name (e.g. 'Saksh Dev')")
    email = ask("Your email (same as GitHub account)")
    git("config", "--global", "user.name",  name)
    git("config", "--global", "user.email", email)
    step(f"Git identity set: {name} <{email}>")

def init_repo():
    """Initialize git repo in d:\1novos if not already done."""
    git_folder = NOVOS_ROOT / ".git"
    if git_folder.exists():
        step("Git repository already initialized")
    else:
        git("init", "-b", "main")
        step("Git repository initialized")

def make_initial_commit():
    """Stage all files and make the initial commit."""
    info("Staging all NovOS files...")
    git("add", "-A")
    
    # Check if there's anything to commit
    status = git("status", "--porcelain", capture=True)
    if not status:
        step("Nothing new to commit (already up to date)")
        return False
    
    git("commit", "-m", 
        "feat: NovOS v0.1 initial architecture + kernel scaffolding\n\n"
        "- NovCore microkernel: IPC, scheduler, memory headers (C17)\n"
        "- NovFS: CoW B-tree filesystem with O(1) snapshots (C17)\n"
        "- NovShield: capability-based security, FBE, NovPods (C17)\n"
        "- Prism Compositor: Vulkan Liquid Glass + GLSL shader\n"
        "- NovMind AI: semantic search, notification scoring (Python, PASSING)\n"
        "- nov-pack: .nba package manager CLI (Python, PASSING)\n"
        "- NovGame: GPU direct scheduling, game mode (C17)\n"
        "- NovPower: LSTM thermal, CRDT sync, BT, KVM (C17)\n"
        "- GitHub Actions CI/CD: builds NovOS.iso on every push\n"
        "- VirtualBox setup script + testing guide\n"
    )
    step("Initial commit created")
    return True

def guide_github_setup(github_username: str, repo_name: str):
    """Walk through creating a GitHub repo and push."""
    banner("GitHub Repository Setup")
    
    print("  Follow these steps:")
    print()
    print("  1. Go to: https://github.com/new")
    print(f"     Repository name: {repo_name}")
    print("     Visibility: Public (Actions are free for public repos)")
    print("     Do NOT initialize with README, .gitignore, or license")
    print("     Click 'Create repository'")
    print()
    print("  2. Come back here and press ENTER")
    input("  Press ENTER when GitHub repo is created...")
    print()

def set_remote_and_push(github_username: str, repo_name: str):
    """Add remote and push."""
    remote_url = f"https://github.com/{github_username}/{repo_name}.git"
    
    # Check if remote already exists
    remotes = git("remote", capture=True)
    if "origin" in remotes.split():
        current = git("remote", "get-url", "origin", capture=True)
        if current != remote_url:
            git("remote", "set-url", "origin", remote_url)
            step(f"Remote updated: {remote_url}")
        else:
            step(f"Remote already set: {remote_url}")
    else:
        git("remote", "add", "origin", remote_url)
        step(f"Remote added: {remote_url}")
    
    print()
    info("Pushing to GitHub...")
    info("A browser window or terminal prompt may ask for GitHub credentials.")
    info("Use your GitHub username + a Personal Access Token as password.")
    info("Create a token at: https://github.com/settings/tokens/new")
    info("(Select: repo scope -> Generate token -> copy it)")
    print()
    input("  Press ENTER when ready to push...")
    
    try:
        git("push", "-u", "origin", "main")
        step("Push successful!")
    except subprocess.CalledProcessError:
        warn("Push failed. Common causes:")
        print("    - Wrong password (use Personal Access Token, not your password)")
        print("    - Repo not created yet")
        print("    - 2FA required → must use token")
        print()
        print("  Get a token at: https://github.com/settings/tokens/new")
        print("  Required scope: 'repo'")
        sys.exit(1)

def show_next_steps(github_username: str, repo_name: str):
    """Show where to find the ISO after CI builds it."""
    banner("NovOS.iso Will Be Ready In ~8 Minutes!")
    
    actions_url = f"https://github.com/{github_username}/{repo_name}/actions"
    artifacts_guide = f"""
  +------------------------------------------------------------------+
  |  HOW TO GET YOUR NovOS.iso                                      |
  |                                                                  |
  |  1. Open: {actions_url:<36}|
  |                                                                  |
  |  2. Click the latest 'NovOS Build Pipeline' workflow run         |
  |                                                                  |
  |  3. Wait for it to turn GREEN (about 8 minutes)                  |
  |                                                                  |
  |  4. Scroll to 'Artifacts' section at the bottom                  |
  |     Click 'NovOS-ISO-...' -> downloads a .zip                   |
  |     Extract the zip -> you get NovOS.iso                        |
  |                                                                  |
  |  5. Open VirtualBox -> New VM:                                   |
  |       Firmware: EFI (REQUIRED!)                                  |
  |       RAM: 4096 MB | vCPUs: 4 | VRAM: 128 MB                    |
  |       Mount NovOS.iso as DVD drive                               |
  |       Start -> NovOS boots in <5 seconds                         |
  |                                                                  |
  |  Every time you push new code: ISO rebuilds automatically!       |
  +------------------------------------------------------------------+
"""
    print(artifacts_guide)

def main():
    banner("NovOS GitHub Push Setup")
    print("  This will push NovOS to GitHub so Actions builds the ISO.")
    print("  No WSL2, no admin, no local compiler needed.\n")
    
    # ── Step 1: Find or install Git ──────────────────────────────────────────
    banner("Step 1: Find Git")
    git_path = find_git()
    if git_path:
        version = git("--version", capture=True)
        step(f"Found: {git_path} ({version})")
    else:
        git_path = install_portable_git()
    
    # ── Step 2: Git identity ─────────────────────────────────────────────────
    banner("Step 2: Git Identity")
    setup_git_identity()
    
    # ── Step 3: GitHub info ──────────────────────────────────────────────────
    banner("Step 3: GitHub Repository Info")
    print("  Don't have GitHub? Sign up free at: https://github.com/join\n")
    github_username = ask("Your GitHub username")
    repo_name       = ask("Repository name (e.g. 'novos' or '1novos')")
    
    # ── Step 4: Initialize repo ──────────────────────────────────────────────
    banner("Step 4: Initialize Git Repo")
    init_repo()
    setup_git_identity()
    made_commit = make_initial_commit()
    
    # ── Step 5: Create GitHub repo ───────────────────────────────────────────
    guide_github_setup(github_username, repo_name)
    
    # ── Step 6: Push ─────────────────────────────────────────────────────────
    banner("Step 6: Push to GitHub")
    set_remote_and_push(github_username, repo_name)
    
    # ── Step 7: Done ─────────────────────────────────────────────────────────
    show_next_steps(github_username, repo_name)

if __name__ == "__main__":
    main()
