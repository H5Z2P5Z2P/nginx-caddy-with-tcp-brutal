package tcpbrutal

import (
	"fmt"
	"net"
	"strconv"
	"strings"

	"github.com/caddyserver/caddy/v2"
	"github.com/caddyserver/caddy/v2/caddyconfig/caddyfile"
	"go.uber.org/zap"
)

const (
	defaultAlgorithm = "brutal"
	defaultCwndGain  = 15
	minCwndGain      = 5
	maxCwndGain      = 80
	minRate          = 62500
)

func init() {
	caddy.RegisterModule(Wrapper{})
}

// Wrapper sets TCP_CONGESTION on TCP connections accepted by a Caddy listener.
type Wrapper struct {
	// Algorithm is the Linux TCP congestion control algorithm name.
	// For tcp-brutal this is usually "brutal".
	Algorithm string `json:"algorithm,omitempty"`

	// Rate is the TCP Brutal send rate. Numeric values are bytes per second.
	// Supported string suffixes are bps, kbps, mbps, and gbps.
	Rate string `json:"rate,omitempty"`

	// CwndGain is TCP Brutal's congestion window gain in tenths.
	// For example, 15 means 1.5x. The kernel accepts 5 through 80.
	CwndGain uint32 `json:"cwnd_gain,omitempty"`

	// Strict closes accepted connections when setting TCP_CONGESTION fails.
	// By default failures are logged and connections are allowed to continue.
	Strict bool `json:"strict,omitempty"`

	logger       *zap.Logger
	parsedRate   uint64
	parsedCwnd   uint32
	paramsEnable bool
}

// CaddyModule returns the Caddy module information.
func (Wrapper) CaddyModule() caddy.ModuleInfo {
	return caddy.ModuleInfo{
		ID:  "caddy.listeners.tcp_brutal",
		New: func() caddy.Module { return new(Wrapper) },
	}
}

// Provision prepares the wrapper defaults.
func (w *Wrapper) Provision(ctx caddy.Context) error {
	if w.Algorithm == "" {
		w.Algorithm = defaultAlgorithm
	}

	if len(w.Algorithm) > maxAlgorithmNameLen {
		return fmt.Errorf("tcp_brutal: algorithm name is too long: %q", w.Algorithm)
	}

	if w.CwndGain == 0 {
		w.CwndGain = defaultCwndGain
	}

	if w.CwndGain < minCwndGain || w.CwndGain > maxCwndGain {
		return fmt.Errorf("tcp_brutal: cwnd_gain must be from %d to %d", minCwndGain, maxCwndGain)
	}

	if w.Rate != "" {
		rate, err := parseRate(w.Rate)
		if err != nil {
			return fmt.Errorf("tcp_brutal: invalid rate: %w", err)
		}

		if rate < minRate {
			return fmt.Errorf("tcp_brutal: rate must be at least 500kbps")
		}

		w.parsedRate = rate
		w.paramsEnable = true
	}

	w.parsedCwnd = w.CwndGain
	w.logger = ctx.Logger(w)
	return nil
}

// WrapListener wraps accepted connections and applies TCP_CONGESTION.
func (w *Wrapper) WrapListener(listener net.Listener) net.Listener {
	logger := w.logger
	if logger == nil {
		logger = zap.NewNop()
	}

	return &tcpBrutalListener{
		Listener:     listener,
		algorithm:    w.Algorithm,
		rate:         w.parsedRate,
		cwndGain:     w.parsedCwnd,
		paramsEnable: w.paramsEnable,
		strict:       w.Strict,
		logger:       logger,
	}
}

// UnmarshalCaddyfile parses the tcp_brutal listener wrapper.
//
// Syntax:
//
//	tcp_brutal [algorithm]
//
//	tcp_brutal {
//	    algorithm brutal
//	    rate 100mbps
//	    cwnd_gain 15
//	    strict false
//	}
func (w *Wrapper) UnmarshalCaddyfile(d *caddyfile.Dispenser) error {
	for d.Next() {
		args := d.RemainingArgs()
		switch len(args) {
		case 0:
		case 1:
			w.Algorithm = args[0]
		default:
			return d.ArgErr()
		}

		for nesting := d.Nesting(); d.NextBlock(nesting); {
			switch d.Val() {
			case "algorithm":
				if !d.NextArg() {
					return d.ArgErr()
				}
				w.Algorithm = d.Val()
				if d.NextArg() {
					return d.ArgErr()
				}

			case "rate":
				if !d.NextArg() {
					return d.ArgErr()
				}
				w.Rate = d.Val()
				if d.NextArg() {
					return d.ArgErr()
				}

			case "cwnd_gain":
				if !d.NextArg() {
					return d.ArgErr()
				}
				gain, err := strconv.ParseUint(d.Val(), 10, 32)
				if err != nil {
					return d.Errf("cwnd_gain must be an integer: %v", err)
				}
				w.CwndGain = uint32(gain)
				if d.NextArg() {
					return d.ArgErr()
				}

			case "strict":
				if !d.NextArg() {
					w.Strict = true
					continue
				}

				value, err := strconv.ParseBool(d.Val())
				if err != nil {
					return d.Errf("strict must be a boolean: %v", err)
				}
				w.Strict = value
				if d.NextArg() {
					return d.ArgErr()
				}

			default:
				return d.Errf("unknown tcp_brutal option: %s", d.Val())
			}
		}
	}

	return nil
}

type tcpBrutalListener struct {
	net.Listener
	algorithm    string
	rate         uint64
	cwndGain     uint32
	paramsEnable bool
	strict       bool
	logger       *zap.Logger
}

func (l *tcpBrutalListener) Accept() (net.Conn, error) {
	for {
		conn, err := l.Listener.Accept()
		if err != nil {
			return nil, err
		}

		if err := setCongestion(conn, congestionConfig{
			algorithm:    l.algorithm,
			rate:         l.rate,
			cwndGain:     l.cwndGain,
			paramsEnable: l.paramsEnable,
		}); err != nil {
			l.logger.Warn("failed to set TCP congestion control",
				zap.String("algorithm", l.algorithm),
				zap.Uint64("rate", l.rate),
				zap.Uint32("cwnd_gain", l.cwndGain),
				zap.Error(err))

			if l.strict {
				_ = conn.Close()
				continue
			}
		}

		return conn, nil
	}
}

type congestionConfig struct {
	algorithm    string
	rate         uint64
	cwndGain     uint32
	paramsEnable bool
}

func parseRate(value string) (uint64, error) {
	value = strings.TrimSpace(value)
	if value == "" {
		return 0, fmt.Errorf("empty rate")
	}

	idx := 0
	for idx < len(value) && value[idx] >= '0' && value[idx] <= '9' {
		idx++
	}

	if idx == 0 {
		return 0, fmt.Errorf("rate must start with a number")
	}

	number, err := strconv.ParseUint(value[:idx], 10, 64)
	if err != nil {
		return 0, err
	}

	suffix := strings.ToLower(value[idx:])
	switch suffix {
	case "":
		return number, nil
	case "bps":
		return number / 8, nil
	case "kbps":
		return mulDiv8(number, 1000)
	case "mbps":
		return mulDiv8(number, 1000*1000)
	case "gbps":
		return mulDiv8(number, 1000*1000*1000)
	default:
		return 0, fmt.Errorf("unsupported suffix %q", suffix)
	}
}

func mulDiv8(value, multiplier uint64) (uint64, error) {
	if value != 0 && multiplier > ^uint64(0)/value {
		return 0, fmt.Errorf("rate is too large")
	}

	return value * multiplier / 8, nil
}

var (
	_ caddy.Provisioner     = (*Wrapper)(nil)
	_ caddy.ListenerWrapper = (*Wrapper)(nil)
	_ caddyfile.Unmarshaler = (*Wrapper)(nil)
)
