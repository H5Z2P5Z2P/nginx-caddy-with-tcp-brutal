//go:build linux

package tcpbrutal

import (
	"encoding/binary"
	"fmt"
	"net"
	"syscall"

	"golang.org/x/sys/unix"
)

const (
	maxAlgorithmNameLen = 63
	tcpBrutalParams     = 23301
)

func setCongestion(conn net.Conn, config congestionConfig) error {
	if config.algorithm == "" {
		config.algorithm = defaultAlgorithm
	}

	if !isTCPConn(conn) {
		return nil
	}

	if len(config.algorithm) > maxAlgorithmNameLen {
		return fmt.Errorf("algorithm name is too long: %q", config.algorithm)
	}

	sysConn, ok := conn.(syscall.Conn)
	if !ok {
		return fmt.Errorf("connection type %T does not expose syscall.RawConn", conn)
	}

	rawConn, err := sysConn.SyscallConn()
	if err != nil {
		return err
	}

	var sockErr error
	if err := rawConn.Control(func(fd uintptr) {
		sockErr = unix.SetsockoptString(int(fd), unix.IPPROTO_TCP, unix.TCP_CONGESTION, config.algorithm)
		if sockErr != nil || !config.paramsEnable {
			return
		}

		var params [12]byte
		binary.LittleEndian.PutUint64(params[0:8], config.rate)
		binary.LittleEndian.PutUint32(params[8:12], config.cwndGain)

		sockErr = unix.SetsockoptString(int(fd), unix.IPPROTO_TCP, tcpBrutalParams, string(params[:]))
	}); err != nil {
		return err
	}

	return sockErr
}

func isTCPConn(conn net.Conn) bool {
	addr := conn.LocalAddr()
	if addr == nil {
		return false
	}

	switch addr.Network() {
	case "tcp", "tcp4", "tcp6":
		return true
	default:
		return false
	}
}
