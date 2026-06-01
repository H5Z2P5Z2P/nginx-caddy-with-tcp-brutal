---
name: nginx-tcp-brutal-deploy
description: Use when deploying the NGINX TCP Brutal HTTP dynamic module to a Debian/Ubuntu x86_64 remote server for a specified domain. The user provides an IP/SSH target and an nginx domain; this skill builds locally if needed, uploads only .so/config changes to the remote host, edits the matching server_name block, validates, reloads, and verifies brutal 100mbps.
---

# NGINX TCP Brutal Deploy

Use this skill when the user provides an IP/SSH target and an NGINX domain and wants TCP Brutal enabled for that domain.

## Inputs

Required:

- Remote IP or SSH target, usually `root@IP`.
- Domain in NGINX `server_name`.

Defaults:

- `tcp_brutal on;`
- `tcp_brutal_rate 100mbps;`
- `tcp_brutal_cwnd_gain 15;`
- Do not add `tcp_brutal_algorithm brutal;` because `brutal` is the module default.
- Do not add `tcp_brutal_strict on;` unless the user explicitly requests strict failure behavior.

## Rules

- Do not compile on the remote server.
- Compile locally in Docker if the matching `.so` does not already exist.
- Use atomic file replacement for `/usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so`: upload to a temp file, then `mv` into place.
- Never put NGINX backups in `sites-enabled` or any included config directory.
- Backups go under `/etc/nginx/backups/`.
- Validate with `nginx -t` before reload.
- Reload NGINX after a successful validation unless the user explicitly says not to reload.
- Verify with `ss -tin sport = :443` or the configured listen port.
- Keep system default congestion control unchanged; do not set `net.ipv4.tcp_congestion_control=brutal`.

## Workflow

1. Inspect remote NGINX and kernel state:

```bash
ssh -o StrictHostKeyChecking=accept-new root@HOST 'uname -m; . /etc/os-release; printf "%s %s\n" "$ID" "$VERSION_ID"; nginx -V; sysctl net.ipv4.tcp_available_congestion_control net.ipv4.tcp_allowed_congestion_control net.ipv4.tcp_congestion_control; lsmod | grep -w brutal || true'
```

2. Ensure `brutal` is available and allowed:

- `net.ipv4.tcp_available_congestion_control` must contain `brutal`.
- `net.ipv4.tcp_allowed_congestion_control` must contain `brutal`.
- `net.ipv4.tcp_congestion_control` should remain `bbr`, `cubic`, or another normal default.

3. Build locally if needed using `nginx-tcp-brutal-build` or the included script.

4. Upload and install HTTP module:

```bash
scp DIST/ngx_http_tcp_brutal_module.so root@HOST:/tmp/ngx_http_tcp_brutal_module.so.new
ssh root@HOST 'install -d -m 0755 /usr/lib/nginx/modules /etc/nginx/modules-enabled /etc/nginx/backups; ts=$(date +%Y%m%d%H%M%S); test -f /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so && cp -a /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so /etc/nginx/backups/ngx_http_tcp_brutal_module.so.bak.$ts || true; install -m 0644 /tmp/ngx_http_tcp_brutal_module.so.new /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so.new; mv /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so.new /usr/lib/nginx/modules/ngx_http_tcp_brutal_module.so; printf "load_module modules/ngx_http_tcp_brutal_module.so;\n" > /etc/nginx/modules-enabled/50-tcp-brutal.conf'
```

5. Edit the file containing the matching `server_name DOMAIN;` or a line where `DOMAIN` appears in `server_name`. Add directives immediately after the `server_name` line inside that `server` block:

```nginx
tcp_brutal on;
tcp_brutal_rate 100mbps;
tcp_brutal_cwnd_gain 15;
```

Remove duplicate old lines for these directives within the same block, especially:

```nginx
tcp_brutal_algorithm brutal;
tcp_brutal_strict on;
```

6. Run:

```bash
ssh root@HOST 'nginx -t && systemctl reload nginx || nginx -s reload'
```

7. Verify with a live connection:

```bash
ssh root@HOST 'ss -tin sport = :443 | grep -A1 brutal'
```

Expected output includes:

```text
brutal
pacing_rate 100000000bps
```

## Script

This skill includes `scripts/deploy-domain.sh`:

```bash
.opencode/skills/nginx-tcp-brutal-deploy/scripts/deploy-domain.sh root@HOST example.com
```

The script:

- Inspects the remote host.
- Builds locally if needed.
- Uploads the HTTP module.
- Modifies the NGINX config containing the domain.
- Runs `nginx -t`.
- Reloads NGINX.
- Prints verification guidance.

## Final Response

Report:

- Host and domain.
- Remote OS and NGINX version.
- Whether module was built or reused locally.
- Remote files changed and backup path.
- `nginx -t` result and reload result.
- Verification result showing `brutal` and `pacing_rate 100000000bps` when available.
