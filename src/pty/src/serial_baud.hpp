// SPDX-License-Identifier: MIT
#pragma once

namespace prism::pty::detail {

/// Set an arbitrary input/output baud rate (Linux termios2). Lives in its own
/// translation unit because <asm/termbits.h> clashes with <termios.h>.
bool set_baud_rate(int fd, int baud);

}  // namespace prism::pty::detail
