#!/bin/sh
# The gate for "done": code, tests, lint, standards, documents and links. Prints what is wrong and fails.
set -u
cd "$(dirname "$0")/.."
PATH="$HOME/.blood/bin:$PATH"
bad=0
fail() { echo "NOT DONE: $1"; bad=1; }

blood check | grep -q '^ok' || fail "blood check"
tests=$(python3 scripts/tests.py 2>&1) || { echo "$tests" | tail -20; fail "blood test"; }
echo "$tests" | tail -1
found=$(blood lint 2>&1) || fail "blood lint did not run to its end"
lint=$(echo "$found" | grep -E '^src/[a-z_/]+\.blood|^vein\.')
[ -z "$lint" ] || { echo "$lint"; fail "blood lint"; }

# None of these needs another, so three run at a time. Each says its own name when it fails.
native=""
case $(uname -s) in Darwin|Linux) native="test-watch.sh test-monitor.sh test-apps.sh test-remote.sh test-moment.sh test-index.sh" ;; esac
[ "$(uname -s)" = Darwin ] && native="$native test-clipboard-mac.sh test-keychain-mac.sh test-spaces-mac.sh test-media.sh test-shots.sh test-day-mac.sh"
[ -z "$native" ] || printf '%s\n' $native | xargs -P 3 -I{} sh -c 'said=$(scripts/{} 2>&1) && echo "$said" | grep passed || { echo "$said"; echo "FAILED: scripts/{}"; exit 1; }' || fail "native checks"
scripts/standards.py || fail "the style of the code: what to change stands above"

python3 scripts/test-kits.py || fail "extension kits"
[ ! -f scripts/finish.local.sh ] || scripts/finish.local.sh || fail "private checks"

code=src
[ -z "$(find $code -type f ! -name '*_tests.blood' -newer build/vein | head -1)" ] || fail "the build is older than the code"

size=$(du -sk "${BLOOD_CACHE_DIR:-$HOME/.cache/blood}" 2>/dev/null | cut -f1)
[ "${size:-0}" -lt 8388608 ] || fail "old build pieces take $((size / 1048576)) GB: run scripts/clean.sh"

python3 - <<'P' || fail "links in the documents"
import os, re, subprocess, sys
# Only what is in the repository counts, as a page and as a place that a page leads to.
listed = set(subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], capture_output=True, text=True).stdout.split("\n"))
def valid_link(source, link):
    path, _, fragment = link.partition("#")
    target = os.path.normpath(os.path.join(os.path.dirname(source), path)) if path else source
    if target not in listed and not any(f.startswith(target + "/") for f in listed):
        return False
    if not fragment:
        return True
    if not target.endswith(".md"):
        return False
    with open(target, encoding="utf-8") as page:
        headings = re.findall(r"^#{1,6} +(.+)$", page.read(), re.M)
    return any(re.sub(r"[^\w -]", "", title.lower()).replace(" ", "-") == fragment for title in headings)


assert valid_link("README.md", "FEATURES.md#clipboard")
assert not valid_link("README.md", "FEATURES.md#missing-heading")
assert not valid_link("README.md", "missing-page.md")
broken = [(f, l) for f in sorted(listed) if f.endswith(".md") and os.path.exists(f)
          for l in re.findall(r"\]\(((?!https?:|mailto:)[^)]*)\)", open(f, encoding="utf-8").read()) if not valid_link(f, l)]
for f, l in broken: print(f, "->", l)
sys.exit(bool(broken))
P
[ "$bad" = 0 ] && echo "Automated checks passed. Now try it by hand, if you have not yet."
[ "$bad" = 0 ] || echo "NOT DONE. What is wrong stands above, in lines that begin with NOT DONE."
exit "$bad"
