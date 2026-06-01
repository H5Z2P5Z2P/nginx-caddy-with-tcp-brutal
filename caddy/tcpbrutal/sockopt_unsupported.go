//go:build !linux

package tcpbrutal

import (
	"fmt"
	"net"
)

const maxAlgorithmNameLen = 63

func setCongestion(conn net.Conn, config congestionConfig) error {
	return fmt.Errorf("TCP_CONGESTION is only supported on Linux")
}
