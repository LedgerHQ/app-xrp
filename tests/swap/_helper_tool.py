import os
import subprocess
from pathlib import Path

base = Path(__file__).parent.resolve() / ".test_dependencies"

# Pinned commits, keep them in sync with ledger_app.toml
APP_EXCHANGE_URL = "git@github.com:LedgerHQ/app-exchange-dev.git"
APP_EXCHANGE_REF = "689a3d911792caa2431235191b7a8e5e4fd83d14"
APP_EXCHANGE_DIR = base / "main/app-exchange/"
APP_EXCHANGE_CLONE_DIR = base / "app-exchange/"

APP_ETHEREUM_URL = "git@github.com:LedgerHQ/app-ethereum-dev.git"
APP_ETHEREUM_REF = "e3f3b19cf7cb64343f1c0ec8db7e00e2903523e7"
APP_ETHEREUM_DIR = base / "libraries/app-ethereum/"
APP_ETHEREUM_CLONE_DIR = base / "app-ethereum/"

DEVICES_CONF = {
    "nanos+": {
        "sdk": "NANOSP_SDK",
        "bin_path": "build/nanos2/bin/",
    },
    "nanox": {
        "sdk": "NANOX_SDK",
        "bin_path": "build/nanox/bin/",
    },
    "stax": {
        "sdk": "STAX_SDK",
        "bin_path": "build/stax/bin/",
    },
    "flex": {
        "sdk": "FLEX_SDK",
        "bin_path": "build/flex/bin/",
    },
    "apex_p": {
        "sdk": "APEX_P_SDK",
        "bin_path": "build/apex_p/bin/",
    },
}


def run_cmd(cmd: str, cwd: Path = Path("."), print_output: bool = False, no_throw: bool = False) -> str:

    print(f"[run_cmd] Running: '{cmd}'' inside '{cwd}'")

    ret = subprocess.run(
        cmd,
        shell=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        cwd=cwd,
        check=False,
    )
    if no_throw is False and ret.returncode:
        print(f"[run_cmd] Error {ret.returncode} raised while running cmd: {cmd}")
        print("[run_cmd] Output was:")
        print(ret.stdout)
        raise ValueError()

    if print_output:
        print(f"[run_cmd] Output:\n{ret.stdout}")

    return ret.stdout.strip()


def clone_or_pull(repo_url: str, clone_dir: str, ref: str):
    # Only needed when cloning / pulling, not when building.
    # By putting the import here we allow the script to be imported inside the docker image
    from git import Repo

    git_dir = os.path.join(clone_dir, ".git")
    if not os.path.exists(git_dir):
        print(f"Cloning into {clone_dir}")
        run_cmd(f"rm -rf {clone_dir}")
        repo = Repo.clone_from(repo_url, clone_dir)
    else:
        print(f"Fetching changes in {clone_dir}")
        repo = Repo(clone_dir)
        repo.remotes.origin.fetch()

    # Fetch the pinned commit by SHA, as no branch may point to it anymore
    print(f"Checking out {ref} in {clone_dir}")
    repo.git.fetch("origin", ref)
    repo.git.checkout("--force", ref)

    # Update submodules
    print(f"Updating submodules in {clone_dir}")
    run_cmd("git submodule sync", cwd=Path(clone_dir))
    run_cmd("git submodule update --init --recursive", cwd=Path(clone_dir))


def build_app(clone_dir: str, flags: str):
    cmd = "make clean"
    run_cmd(cmd, cwd=Path(clone_dir))
    for d in DEVICES_CONF.values():
        sdk = d["sdk"]
        cmd = f"make -j BOLOS_SDK=${sdk} {flags}"
        run_cmd(cmd, cwd=Path(clone_dir))


def copy_build_output(clone_dir: str, dest_dir: str):
    run_cmd(f"mkdir -p {dest_dir}")
    run_cmd(f"cp -rT {clone_dir}/build {dest_dir}/build")


# ==== Build app-exchange ====
def clone_and_pull_exchange():
    clone_or_pull(APP_EXCHANGE_URL, APP_EXCHANGE_CLONE_DIR, APP_EXCHANGE_REF)


def build_and_copy_exchange():
    build_app(
        APP_EXCHANGE_CLONE_DIR,
        flags="TESTING=1 TEST_PUBLIC_KEY=1 TRUSTED_NAME_TEST_KEY=1 DEBUG=1",
    )
    copy_build_output(APP_EXCHANGE_CLONE_DIR, APP_EXCHANGE_DIR)


# ==== Build app-ethereum ====
def clone_and_pull_ethereum():
    clone_or_pull(APP_ETHEREUM_URL, APP_ETHEREUM_CLONE_DIR, APP_ETHEREUM_REF)


def build_and_copy_ethereum():
    build_app(
        APP_ETHEREUM_CLONE_DIR,
        flags="COIN=ethereum CHAIN=ethereum CAL_TEST_KEY=1 DOMAIN_NAME_TEST_KEY=1 "
        "SET_PLUGIN_TEST_KEY=1 NFT_TEST_KEY=1 TRUSTED_NAME_TEST_KEY=1",
    )
    copy_build_output(APP_ETHEREUM_CLONE_DIR, APP_ETHEREUM_DIR)
