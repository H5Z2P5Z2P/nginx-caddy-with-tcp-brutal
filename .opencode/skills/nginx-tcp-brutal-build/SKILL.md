---
name: nginx-tcp-brutal-build
description: Use when compiling the local NGINX TCP Brutal dynamic module .so for a Debian/Ubuntu x86_64 remote host. Trigger on requests to build or compile nginx tcp_brutal modules for an IP/server; this skill never builds on the remote host and only uses SSH to inspect nginx -V and OS metadata.
---

# NGINX TCP Brutal Build

Use this skill to build `ngx_http_tcp_brutal_module.so` and `ngx_stream_tcp_brutal_module.so` locally for a remote Debian/Ubuntu x86_64 NGINX host.

## Inputs

Required:

- Remote IP or SSH target, usually `root@IP`.

Optional:

- SSH user if not root.
- Docker image override if the target OS should be built with a specific base image.

## Rules

- Do not compile on the remote server.
- Remote commands are inspection-only: `uname`, `/etc/os-release`, `nginx -V`, and optional file existence checks.
- Build locally in Docker.
- Match the remote NGINX major/minor/patch from `nginx -V`.
- For Debian/Ubuntu x86_64, use the matching Docker base image when possible.
- Output the exact local `.so` paths.
- Do not deploy or reload NGINX in this skill.

## Workflow

1. Inspect remote:

```bash
ssh -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10 root@HOST 'uname -m; . /etc/os-release; printf "%s %s\n" "$ID" "$VERSION_ID"; nginx -V'
```

2. Parse:

- Architecture must be `x86_64` or `amd64`.
- NGINX version from `nginx version: nginx/X.Y.Z`.
- OS `ID` must be `debian` or `ubuntu`.
- OS `VERSION_ID` selects Docker tag.

3. Build locally from project root:

```bash
./tcp-brutal-web-modules/scripts/build-nginx-module-docker.sh VERSION debian 12
```

or:

```bash
./tcp-brutal-web-modules/scripts/build-nginx-module-docker.sh VERSION ubuntu 22.04
```

4. Confirm outputs:

```bash
file tcp-brutal-web-modules/dist/nginx-OSVERSION-x86_64-VERSION/ngx_http_tcp_brutal_module.so
file tcp-brutal-web-modules/dist/nginx-OSVERSION-x86_64-VERSION/ngx_stream_tcp_brutal_module.so
```

## Output

Report:

- Remote host inspected.
- Remote OS and NGINX version.
- Docker image used.
- Local paths to the built HTTP and Stream `.so` files.
- Reminder that deployment is handled by `nginx-tcp-brutal-deploy`.

## Script

This skill includes `scripts/build-for-remote.sh`, which automates the inspection and local Docker build:

```bash
.opencode/skills/nginx-tcp-brutal-build/scripts/build-for-remote.sh root@HOST
```
