"""Tiny translation helper shared by the Nema scripts (no gettext needed).

The English text is the key. Translations live in <share>/i18n/<lang>.tsv, one
"English<TAB>Translation" pair per line ('#' starts a comment; \\n in a line is a newline).
Language: NEMA_LANG in ~/.config/nema/nema.conf, else LC_ALL, LC_MESSAGES, LANGUAGE, LANG.
"""
import os
import re

RTL_LANGS = {"ar", "he", "fa", "ur"}
_cache = {}


def share_dirs():
    here = os.path.dirname(os.path.abspath(__file__))
    out = []
    if os.environ.get("NEMA_SHARE"):
        out.append(os.environ["NEMA_SHARE"])
    out += ["/usr/share/nema-desktop", os.path.normpath(os.path.join(here, ".."))]
    return out


def _conf_lang():
    conf = os.path.join(os.environ.get("NEMA_CONF") or os.path.join(
        os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "nema"), "nema.conf")
    try:
        with open(conf, encoding="utf-8") as f:
            for line in f:
                m = re.match(r'\s*NEMA_LANG\s*=\s*["\']?([A-Za-z_@.\-]*)', line)
                if m and m.group(1):
                    return m.group(1)
    except OSError:
        pass
    return ""


def language():
    for raw in (os.environ.get("NEMA_LANG", ""), _conf_lang(), os.environ.get("LC_ALL", ""), os.environ.get("LC_MESSAGES", ""),
                os.environ.get("LANGUAGE", "").split(":")[0], os.environ.get("LANG", "")):
        code = re.split(r"[_.@\-]", raw)[0].lower() if raw else ""
        if code and code not in ("c", "posix"):
            return code
    return "en"


def is_rtl(lang=None):
    return (lang or language()) in RTL_LANGS


def _load(lang):
    if lang in _cache:
        return _cache[lang]
    table = {}
    for d in share_dirs():
        path = os.path.join(d, "i18n", lang + ".tsv")
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as f:
                for line in f:
                    line = line.rstrip("\n")
                    if not line or line.startswith("#") or "\t" not in line:
                        continue
                    k, v = line.split("\t", 1)
                    table[k.replace("\\n", "\n")] = v.replace("\\n", "\n")
            break
    _cache[lang] = table
    return table


def tr(text, *args, lang=None):
    out = _load(lang or language()).get(text, text)
    return out % args if args else out
