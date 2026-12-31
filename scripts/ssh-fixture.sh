#!/bin/sh
# A throwaway SSH server on this computer for tests: scripts/ssh-fixture.sh DIR, where DIR is new. It listens on 127.0.0.1 only, takes only
# keys made here, and ends when the file DIR/pid is used to stop it. Its docker and systemctl are made up.
set -eu
dir=$1
mkdir -m 700 "$dir" "$dir/home" "$dir/home/.ssh" "$dir/bin" "$dir/empty" "$dir/there"
dir=$(cd "$dir" && pwd -P)
sshd=$(PATH="$PATH:/usr/sbin" command -v sshd)
port=$(python3 -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
closed=$(python3 -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
ssh-keygen -q -t ed25519 -N '' -f "$dir/host"
ssh-keygen -q -t ed25519 -N '' -f "$dir/key"
ssh-keygen -q -t ed25519 -N 'open sesame' -f "$dir/locked"
cat "$dir/key.pub" "$dir/locked.pub" > "$dir/allowed"
printf '[127.0.0.1]:%s %s\n' "$port" "$(cut -d' ' -f1,2 "$dir/host.pub")" > "$dir/home/.ssh/known_hosts"
cat > "$dir/home/.ssh/config" <<C
Include $dir/home/.ssh/machines/*.conf
Host orchid
  IdentityFile $dir/key
Host locked
  IdentityFile $dir/locked
Host stranger
  HostKeyAlias nobody-knows
  IdentityFile $dir/key
Host refused
  IdentityFile /dev/null
Host closed
  HostName 127.0.0.1
  Port $closed
Host *
  HostName 127.0.0.1
  Port $port
  IdentitiesOnly yes
C
mkdir "$dir/home/.ssh/machines"
printf 'Host behind\n  ProxyCommand nc 127.0.0.1 %s\n  IdentityFile %s\n' "$port" "$dir/key" > "$dir/home/.ssh/machines/more.conf"
cat > "$dir/bin/docker" <<'D'
#!/bin/sh
here=$(dirname "$0")
case "$1" in
    ps) if [ -e "$here/stopped" ]; then state="Exited (0) 2 seconds ago"; else state="Up 2 hours"; fi; echo "orchid-web|nginx:1.27|$state"; echo "old-db|redis:7|Exited (0) 3 weeks ago" ;;
    logs) for last in "$@"; do :; done; echo "first line of $last"; echo "second line" ;;
    stop) touch "$here/stopped"; echo "$3" ;;
    start|restart) rm -f "$here/stopped"; echo "$3" ;;
esac
D
cat > "$dir/bin/systemctl" <<'D'
#!/bin/sh
case "$1" in
    list-units) echo "orchid.service loaded active running Orchid test service"; echo "broken.service loaded failed failed Something broken" ;;
    status) for last in "$@"; do :; done; echo "* $last - Orchid test service"; exit 3 ;;
    *) echo "$1 $3" >> "$(dirname "$0")/asked" ;;
esac
D
printf '#!/bin/sh\necho "sudo: a password is required" >&2\nexit 1\n' > "$dir/bin/sudo"
chmod 700 "$dir/bin/docker" "$dir/bin/systemctl" "$dir/bin/sudo"
mkdir "$dir/there/a folder" "$dir/index"
# An index of extensions that only someone who signs in can read, and who that is.
id -un > "$dir/who"
printf '{"format":"vein-index-v1","name":"Private","extensions":[]}' > "$dir/index/index.json"
(cd "$dir/index" && git init -q && git add -A && git -c user.name=t -c user.email=t@example.com commit -q -m one)
echo inside > "$dir/there/a folder/inside.txt"
echo plain > "$dir/there/plain.txt"
printf 'odd' > "$dir/there/it's \"odd\" \\ [x]*?.txt"
printf 'é' > "$dir/there/é.txt"
ln -s "a folder" "$dir/there/shortcut"
cat > "$dir/sshd_config" <<C
Port $port
ListenAddress 127.0.0.1
HostKey $dir/host
AuthorizedKeysFile $dir/allowed
PidFile $dir/pid
StrictModes no
UsePAM no
PasswordAuthentication no
KbdInteractiveAuthentication no
SetEnv PATH=$dir/bin:/usr/bin:/bin ZDOTDIR=$dir/empty
Subsystem sftp internal-sftp -d $dir/there
C
"$sshd" -f "$dir/sshd_config" -E "$dir/log"
for _ in 1 2 3 4 5 6 7 8 9 10; do [ -s "$dir/pid" ] && exit 0; sleep 0.1; done
cat "$dir/log"; exit 1
