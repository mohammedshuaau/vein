#!/bin/sh
# Clears what building and testing leaves behind. Run it at the end of every session: scripts/clean.sh
# It removes only Blood's old build pieces and what Vein's own tests made. It never touches the source, Vein.app or the user's data.
set -eu
cd "$(dirname "$0")/.."
PATH="$HOME/.blood/bin:$PATH"
free() { df -k . | awk 'NR == 2 { print int($4 / 1024) }'; }
if pgrep -f 'blood (build|test|check|lint)|build/vein --(selftest|look|shot|bench)|VeinQA --show' >/dev/null; then
    echo "A build or test is running, perhaps of another session. Try again when it has ended."; exit 1
fi
before=$(free)
blood cache prune --max-gb 1
# Blood kept its pieces here until 0.0.22. Nothing reads them any more.
rm -rf .blood
tmp=${TMPDIR:-/tmp}
# Vein's scripts and tests name all their folders so, and take them away themselves unless somebody stopped them. What is in use of the first three was looked for above.
find "${tmp%/}/" -maxdepth 1 \( -name 'vein-selftest-*' -o -name 'vein-walk.*' -o -name 'vein-panel.*' \) -user "$(id -u)" -exec rm -rf {} +
# Any other one that is younger than a day may still belong to a test of another session.
find "${tmp%/}/" -maxdepth 1 -type d -name 'vein-*' -mmin +1440 -user "$(id -u)" -exec rm -rf {} +
find build -maxdepth 1 -type d -name 'vein-stage.*' -exec rm -rf {} +
echo "Freed about $(($(free) - before)) MB. $(du -sh "${BLOOD_CACHE_DIR:-$HOME/.cache/blood}" | cut -f1) of build pieces are left."
