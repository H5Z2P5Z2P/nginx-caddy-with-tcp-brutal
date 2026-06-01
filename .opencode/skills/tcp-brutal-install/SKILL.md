---
name: tcp-brutal-install
description: Use when installing or verifying the Linux TCP Brutal kernel module on a remote Linux server. Handles DKMS, kernel headers, official installer, and module validation; does not edit web server or proxy application config.
---

# TCP Brutal Install

Use this skill when the user asks to install, deploy, or verify the Linux TCP Brutal kernel module on a remote Linux server. This skill only handles kernel-module installation and validation. It does not edit NGINX, Caddy, sing-box, or other application configs.

## Scope

- Applies to Linux servers where provider/kernel policy allows DKMS kernel modules.
- This skill installs and validates the Linux TCP Brutal kernel module only.
- It does not edit NGINX, Caddy, sing-box, or other application configs.
- Do not set `net.ipv4.tcp_congestion_control=brutal`; ordinary TCP sockets without `TCP_BRUTAL_PARAMS` may be limited to Brutal's default 1 Mbps.
- Keep the system default congestion control as the current value, commonly `bbr`.
- Do not reboot unless the user explicitly approves it.

## Remote Preconditions

Use `root@<host>` unless the user specifies another account.

First check access and current state. Always use `StrictHostKeyChecking=accept-new` so first-time connections are accepted automatically:

```bash
ssh -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10 root@HOST 'hostname && id'
ssh -o StrictHostKeyChecking=accept-new root@HOST 'uname -a; test -f /etc/os-release && . /etc/os-release && printf "%s %s\n" "$ID" "$VERSION_ID"; sysctl net.ipv4.tcp_congestion_control 2>/dev/null; sysctl net.ipv4.tcp_available_congestion_control 2>/dev/null; lsmod | grep -w brutal || true'
```

Expected safe state:

- `tcp_available_congestion_control` includes `brutal` after installation.
- `tcp_congestion_control` remains `bbr`, `cubic`, or another normal default, not `brutal`.
- `lsmod` shows `brutal` loaded when installed.

## Install TCP Brutal Module

If `brutal` is already available and loaded, skip installation and report that it was already present.

Idempotent install decision:

```bash
ssh root@HOST 'if sysctl -n net.ipv4.tcp_available_congestion_control 2>/dev/null | tr " " "\n" | grep -qx brutal; then echo brutal_available; else echo brutal_missing; fi; lsmod | grep -w brutal || true'
```

If `brutal_missing`, install prerequisites before running the official installer. For Debian/Ubuntu, prefer matching headers for the running kernel and do not reboot into a newer kernel unless the user explicitly asks:

```bash
ssh root@HOST 'export DEBIAN_FRONTEND=noninteractive; apt-get update && apt-get install -y --no-install-recommends build-essential dkms linux-headers-$(uname -r) curl ca-certificates'
```

If `linux-headers-$(uname -r)` cannot be installed, inspect the OS/kernel and package availability, then follow the missing-headers decision tree below:

```bash
ssh root@HOST 'uname -r; test -f /etc/os-release && . /etc/os-release && printf "%s %s\n" "$ID" "$VERSION_ID"; test -d /lib/modules/$(uname -r)/build && echo headers_ok || echo headers_missing; apt-cache policy linux-headers-$(uname -r) dkms build-essential 2>/dev/null || true'
```

Missing-headers decision tree:

- First, try to find exact matching headers for the running kernel. On Debian, check `snapshot.debian.org/package/linux/<source-version>/` for `linux-headers-<uname -r>`, the matching `linux-headers-*-common`, `linux-kbuild-*`, and `linux-support-*` packages.
- If exact matching headers exist in snapshot, install those `.deb` packages and continue without rebooting. This is preferred for production servers because it avoids changing the running kernel.
- If exact matching headers cannot be found, do not install a newer kernel or reboot automatically. Stop and ask whether the user allows installing a repository kernel plus matching headers and rebooting into it.
- If the host is an OpenVZ/LXC/containerized environment, or `modprobe`/DKMS modules are not supported by the provider kernel, report that Linux kernel-module TCP Brutal cannot be deployed on that host. Suggest using Hysteria2's QUIC Brutal or another user-space transport instead.
- Never force a reboot, never switch kernels silently, and never continue pretending TCP Brutal is installed if the `brutal` kernel module cannot be loaded.

Try the official installer first:

```bash
ssh root@HOST 'export TERM=xterm DEBIAN_FRONTEND=noninteractive; curl -fsSL https://tcp.hy2.sh/ | bash'
```

Use `TERM=xterm` because the installer uses terminal formatting and may fail in non-interactive SSH sessions without `TERM`.

If the installer reports missing headers, inspect the OS/kernel:

```bash
ssh root@HOST 'uname -r; test -f /etc/os-release && . /etc/os-release && printf "%s %s\n" "$ID" "$VERSION_ID"; test -d /lib/modules/$(uname -r)/build && echo headers_ok || echo headers_missing'
```

For Debian/Ubuntu with matching headers in apt:

```bash
ssh root@HOST 'export DEBIAN_FRONTEND=noninteractive; apt-get update && apt-get install -y --no-install-recommends build-essential dkms linux-headers-$(uname -r) curl ca-certificates'
ssh root@HOST 'export TERM=xterm DEBIAN_FRONTEND=noninteractive; curl -fsSL https://tcp.hy2.sh/ | bash'
```

For Debian where the running kernel headers are no longer in current apt, use Debian snapshot only after confirming the exact kernel package version. Example pattern:

```bash
ssh root@HOST 'set -e; tmp=/tmp/linux-headers-$(uname -r); rm -rf "$tmp"; mkdir -p "$tmp"; cd "$tmp"; curl -fSLO SNAPSHOT_URL_TO_linux-support.deb; curl -fSLO SNAPSHOT_URL_TO_linux-kbuild.deb; curl -fSLO SNAPSHOT_URL_TO_linux-headers-common.deb; curl -fSLO SNAPSHOT_URL_TO_linux-headers-flavour.deb; apt-get install -y ./*.deb'
ssh root@HOST 'export TERM=xterm DEBIAN_FRONTEND=noninteractive; curl -fsSL https://tcp.hy2.sh/ | bash'
```

## Validate Installation

Verify after installation:

```bash
ssh root@HOST 'lsmod | grep -w brutal || true; sysctl net.ipv4.tcp_congestion_control; sysctl net.ipv4.tcp_available_congestion_control; dkms status 2>/dev/null | grep tcp-brutal || true'
ssh root@HOST 'test -f /etc/modules-load.d/brutal.conf && sed -n "1,20p" /etc/modules-load.d/brutal.conf || true'
```

Required final installation state:

- `brutal` appears in `net.ipv4.tcp_available_congestion_control`.
- `lsmod` shows the `brutal` module loaded, or `modprobe brutal` succeeds.
- `/etc/modules-load.d/brutal.conf` contains `brutal` so it loads after reboot.
- `net.ipv4.tcp_congestion_control` remains a normal default such as `bbr`; never change it to `brutal`.

## Final Response Checklist

Report:

- Hostname/IP.
- Whether `brutal` module was already present or was newly installed.
- Current `net.ipv4.tcp_congestion_control`, explicitly noting it was not set to `brutal`.
- Whether `brutal` appears in `net.ipv4.tcp_available_congestion_control`.
- Whether `lsmod` shows `brutal` loaded.
- Whether `/etc/modules-load.d/brutal.conf` was present or created.
- Whether a reboot was required; default should be no.

If the user also wants NGINX or Caddy to use TCP Brutal, use the web server deployment skills after this kernel module validation succeeds.
