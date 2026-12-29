"""What differs between distributions: the package manager and the administrators' group."""
import shutil

FAMILIES = {"arch": "pacman", "debian": "apt", "ubuntu": "apt", "fedora": "dnf", "rhel": "dnf"}


def manager(os_release="/etc/os-release"):
    """"pacman", "apt" or "dnf"."""
    ids = {}
    try:
        with open(os_release, encoding="utf-8") as f:
            for line in f:
                key, _, value = line.strip().partition("=")
                ids[key] = value.strip("\"'").split()
    except OSError:
        pass
    for name in ids.get("ID", []) + ids.get("ID_LIKE", []):
        if name in FAMILIES:
            return FAMILIES[name]
    # apt-get and dnf first: Debian has a game called pacman
    for tool, found in (("apt-get", "apt"), ("dnf", "dnf")):
        if shutil.which(tool):
            return found
    return "pacman"


def admin_group(pm=None):
    return "sudo" if (pm or manager()) == "apt" else "wheel"


UPDATE = {"pacman": "sudo pacman -Syu", "apt": "sudo apt update && sudo apt upgrade",
          "dnf": "sudo dnf upgrade --refresh"}


def update_command(pm=None):
    """In a terminal, so that the user reads and confirms what is going to happen."""
    return ["xterm", "-hold", "-e", "sh", "-c", UPDATE[pm or manager()]]


def pending_updates(run, pm=None):
    """run(argv) -> (status, stdout, stderr). Returns (status, lines, error):
    status 0: updates are waiting, 2: none, anything else: the check failed."""
    pm = pm or manager()
    argv = {"pacman": ["checkupdates"], "apt": ["apt-get", "-s", "--with-new-pkgs", "upgrade"],
            "dnf": ["dnf", "-q", "check-update"]}[pm]
    code, out, err = run(argv)
    if pm == "pacman":
        return code, out.splitlines(), err
    lines = []
    if pm == "apt":
        if code:
            return code, [], err
        lines = [line.split()[1] for line in out.splitlines() if line.startswith("Inst ")]
    else:
        if code not in (0, 100):
            return code, [], err
        for line in out.splitlines():
            if line.startswith("Obsoleting"):
                break
            if len(line.split()) == 3:
                lines.append(line.split()[0])
    return (0 if lines else 2), lines, err
