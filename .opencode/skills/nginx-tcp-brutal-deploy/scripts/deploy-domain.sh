#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
    echo "Usage: $0 <ssh-target> <domain>" >&2
    echo "Example: $0 root@HOST example.com" >&2
    exit 2
fi

target=$1
domain=$2
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
workspace=${WORKSPACE:-$(cd -- "$script_dir/../../../.." && pwd)}
build_script="$workspace/.opencode/skills/nginx-tcp-brutal-build/scripts/build-for-remote.sh"

build_output=$("$build_script" "$target")
http_module=$(printf '%s\n' "$build_output" | sed -n 's/^http_module=//p')

if [[ ! -f "$http_module" ]]; then
    echo "built HTTP module not found: $http_module" >&2
    exit 1
fi

scp "$http_module" "$target:/tmp/ngx_http_tcp_brutal_module.so.new"

ssh "$target" 'set -e; install -d -m 0755 /usr/lib/nginx/modules /etc/nginx/modules-enabled /etc/nginx/backups; ts=$(date +%Y%m%d%H%M%S); if test -f /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so; then cp -a /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so /etc/nginx/backups/ngx_http_tcp_brutal_module.so.bak.$ts; fi; install -m 0644 /tmp/ngx_http_tcp_brutal_module.so.new /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so.new; mv /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so.new /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so; printf "load_module modules/ngx_http_tcp_brutal_module.so;\n" > /etc/nginx/modules-enabled/50-tcp-brutal.conf'

ssh "$target" "DOMAIN='$domain' python3 - <<'PY'
import os
import re
from pathlib import Path

domain = os.environ['DOMAIN']
roots = [Path('/etc/nginx/conf.d'), Path('/etc/nginx/sites-enabled'), Path('/etc/nginx/sites-available')]
paths = []
for root in roots:
    if root.exists():
        paths.extend(p for p in root.rglob('*') if p.is_file())

matches = []
server_name_re = re.compile(r'(^|\s)server_name\s+([^;]*\b' + re.escape(domain) + r'\b[^;]*);')
for path in paths:
    try:
        text = path.read_text()
    except UnicodeDecodeError:
        continue
    if server_name_re.search(text):
        matches.append(path)

if not matches:
    raise SystemExit(f'no nginx config found with server_name {domain}')

path = matches[0]
text = path.read_text()
lines = text.splitlines(keepends=True)
out = []
inside = False
depth = 0
target_block = False
inserted = False
changed = False

for line in lines:
    opens = line.count('{')
    closes = line.count('}')
    stripped = line.strip()

    if not inside and re.search(r'\bserver\s*{', line):
        inside = True
        depth = opens - closes
        target_block = False
        inserted = False
        out.append(line)
        continue

    if inside:
        if target_block and stripped.startswith(('tcp_brutal ', 'tcp_brutal_algorithm ', 'tcp_brutal_rate ', 'tcp_brutal_cwnd_gain ', 'tcp_brutal_strict ')):
            changed = True
        else:
            out.append(line)

        if stripped.startswith('server_name ') and domain in stripped and not target_block:
            target_block = True
            out.append('\n    tcp_brutal on;\n    tcp_brutal_rate 100mbps;\n    tcp_brutal_cwnd_gain 15;\n')
            inserted = True
            changed = True

        depth += opens - closes
        if depth <= 0:
            inside = False
            if target_block and not inserted:
                raise SystemExit('matched server block but failed to insert tcp_brutal directives')
            target_block = False
            inserted = False
        continue

    out.append(line)

if not changed:
    raise SystemExit('no changes made')

backup_dir = Path('/etc/nginx/backups')
backup_dir.mkdir(parents=True, exist_ok=True)
import datetime
backup = backup_dir / f'{path.name}.bak.{datetime.datetime.now().strftime("%Y%m%d%H%M%S")}'
backup.write_text(text)
path.write_text(''.join(out))
print(f'config={path}')
print(f'backup={backup}')
PY"

ssh "$target" 'nginx -t && (systemctl reload nginx || nginx -s reload)'

printf '%s\n' "$build_output"
printf 'deployed_target=%s\n' "$target"
printf 'deployed_domain=%s\n' "$domain"
printf 'verify_command=ssh %q "ss -tin sport = :443 | grep -A1 brutal"\n' "$target"
