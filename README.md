# TCP Brutal Web Server Modules

This project contains small Linux-only modules for setting TCP congestion control to `brutal` on accepted server-side TCP connections.

It includes:

- `nginx/`: NGINX HTTP and Stream modules.
- `caddy/`: Caddy `listener_wrapper` module.
- `examples/`: minimal configuration examples.

The modules call `setsockopt(fd, IPPROTO_TCP, TCP_CONGESTION, "brutal")`. They do not install the TCP Brutal kernel module. The host kernel must already expose the congestion control algorithm.

## Kernel Requirements

Run this before enabling either module:

```sh
sysctl net.ipv4.tcp_available_congestion_control
sysctl net.ipv4.tcp_allowed_congestion_control
```

`tcp_available_congestion_control` must include `brutal`. If it does not, install/load the TCP Brutal kernel module first.

`tcp_allowed_congestion_control` should also include `brutal` when NGINX/Caddy workers run without `CAP_NET_ADMIN`. Otherwise `setsockopt(TCP_CONGESTION)` can fail with `EPERM`. As root, after the kernel module is loaded, you can usually allow it with:

```sh
sysctl -w net.ipv4.tcp_allowed_congestion_control="reno cubic brutal"
```

## NGINX

The NGINX addon builds two modules when the matching NGINX subsystems are enabled:

- `ngx_http_tcp_brutal_module`
- `ngx_stream_tcp_brutal_module`

### Build As Dynamic Modules

Use the same NGINX source version and configure arguments as your installed NGINX.

```sh
./configure --with-compat --with-stream=dynamic --add-dynamic-module=/path/to/tcp-brutal-web-modules/nginx
make modules
```

For Debian/Ubuntu x86_64 targets, you can build locally in Docker without installing build dependencies on the server:

```sh
scripts/build-nginx-module-docker.sh 1.22.1 debian 12
```

This writes modules to `dist/nginx-debian12-x86_64-1.22.1/`.

The built modules are usually under `objs/`:

- `objs/ngx_http_tcp_brutal_module.so`
- `objs/ngx_stream_tcp_brutal_module.so`

Copy them into your NGINX modules directory and load them from the top-level `nginx.conf`.

### Directives

```nginx
tcp_brutal on | off;
tcp_brutal_algorithm brutal;
tcp_brutal_rate 100mbps;
tcp_brutal_cwnd_gain 15;
tcp_brutal_strict on | off;
```

Defaults:

- `tcp_brutal off;`
- `tcp_brutal_algorithm brutal;`
- `tcp_brutal_rate` unset, which leaves TCP Brutal's kernel default rate.
- `tcp_brutal_cwnd_gain 15;`, meaning 1.5x. The kernel accepts 5 through 80.
- `tcp_brutal_strict off;`

`tcp_brutal_rate` sets TCP Brutal's per-socket `TCP_BRUTAL_PARAMS` rate. Numeric values without a suffix are bytes per second. Supported suffixes are `bps`, `kbps`, `mbps`, and `gbps`; bit-rate suffixes are converted to bytes per second. Example: `100mbps` becomes `12,500,000` bytes per second.

`tcp_brutal_strict on` rejects the request/session if setting `TCP_CONGESTION` fails. With the default `off`, NGINX logs the error and continues.

For HTTP keep-alive, congestion control is a per-connection setting. Prefer configuring this at `server` level; if different locations use different settings, the latest enabled request on the same keep-alive connection can affect later requests on that connection.

### HTTP Example

```nginx
load_module modules/ngx_http_tcp_brutal_module.so;

events {}

http {
    server {
        listen 443 ssl http2;
        server_name example.com;

        tcp_brutal on;
        tcp_brutal_rate 100mbps;
        tcp_brutal_cwnd_gain 15;

        location / {
            proxy_pass http://127.0.0.1:8080;
        }
    }
}
```

### Stream Example

```nginx
load_module modules/ngx_stream_tcp_brutal_module.so;

events {}

stream {
    server {
        listen 8443;
        tcp_brutal on;
        tcp_brutal_rate 100mbps;
        tcp_brutal_cwnd_gain 15;
        proxy_pass 127.0.0.1:443;
    }
}
```

## Caddy

The Caddy module ID is:

```text
caddy.listeners.tcp_brutal
```

### Build

Install `xcaddy`, then build Caddy with this local module:

```sh
go install github.com/caddyserver/xcaddy/cmd/xcaddy@latest
xcaddy build --with github.com/huaihuai/caddy-tcp-brutal=/path/to/tcp-brutal-web-modules/caddy
```

### Caddyfile Example

```caddyfile
{
    servers {
        listener_wrappers {
            tcp_brutal {
                rate 100mbps
                cwnd_gain 15
            }
            tls
        }
    }
}

example.com {
    reverse_proxy 127.0.0.1:8080
}
```

Expanded syntax:

```caddyfile
{
    servers {
        listener_wrappers {
            tcp_brutal {
                rate 100mbps
                cwnd_gain 15
            }
            tls
        }
    }
}
```

`rate` sets TCP Brutal's per-socket `TCP_BRUTAL_PARAMS` rate. Numeric values without a suffix are bytes per second. Supported suffixes are `bps`, `kbps`, `mbps`, and `gbps`; bit-rate suffixes are converted to bytes per second.

`cwnd_gain` defaults to `15`, meaning 1.5x. The kernel accepts 5 through 80.

`strict true` closes accepted connections when `TCP_CONGESTION` fails and keeps the listener running. With the default `false`, Caddy logs the error and continues with the accepted connection.

Place `tcp_brutal` before `tls` in `listener_wrappers`, as shown above. If it wraps a TLS connection instead of the raw TCP connection, the underlying socket may not be accessible.

### JSON Example

```json
{
  "apps": {
    "http": {
      "servers": {
        "srv0": {
          "listen": [":443"],
          "listener_wrappers": [
            {
              "wrapper": "tcp_brutal",
              "rate": "100mbps",
              "cwnd_gain": 15
            },
            {
              "wrapper": "tls"
            }
          ],
          "routes": [
            {
              "handle": [
                {
                  "handler": "reverse_proxy",
                  "upstreams": [{"dial": "127.0.0.1:8080"}]
                }
              ]
            }
          ]
        }
      }
    }
  }
}
```

## Verification

After loading the module and making a client connection, check the server socket state:

```sh
ss -tin sport = :443
```

Look for `brutal` in the congestion control details. Exact formatting depends on kernel and `ss` version.

You can also watch NGINX/Caddy logs. If the kernel does not support `brutal`, the modules log a `TCP_CONGESTION` failure.

## Notes

- This only affects TCP sockets accepted by NGINX/Caddy.
- It does not change outbound upstream connections created by reverse proxying.
- UDP/QUIC connections do not use TCP congestion control.
- The code is Linux-specific because `TCP_CONGESTION` is Linux-specific.
