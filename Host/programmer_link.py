"""
programmer_link.py

Line protocol to the xMega_Programmer firmware over the USB virtual COM port
(USB_Commands.txt, section 3): one request line, exactly one reply line.
"""

import serial
import serial.tools.list_ports

USB_VENDOR_ID = 0x0483          # STMicroelectronics
USB_PRODUCT_ID = 0x5740         # virtual COM port (CDC)
REPLY_TIMEOUT_SECONDS = 3.0     # firmware: 2 s for the longest operation (chip erase)
LINE_END = "\n"
REPLY_OK = "OK"
REPLY_DATA_PREFIX = "OK:"
REPLY_ERROR_PREFIX = "ERR:"


class ProgrammerError(Exception):
    """the programmer answered with ERR:<reason>, did not answer, or was not found"""

    def __init__(self, message, reason=None):
        super().__init__(message)
        self.reason = reason        # e.g. "NOTARGET", None for a timeout


def find_port():
    """first virtual COM port of the programmer, None if there is none"""
    for port in serial.tools.list_ports.comports():
        if port.vid == USB_VENDOR_ID and port.pid == USB_PRODUCT_ID:
            return port.device
    return None


class ProgrammerLink:
    """serial connection to the programmer, usable as a context manager"""

    def __init__(self, port=None):
        if port is None:
            port = find_port()
        if port is None:
            raise ProgrammerError("programmer not found (USB VID 0483 / PID 5740)")
        self.port = port
        self.connection = serial.Serial(port, timeout=REPLY_TIMEOUT_SECONDS)
        self.connection.reset_input_buffer()

    def close(self):
        self.connection.close()

    def __enter__(self):
        return self

    def __exit__(self, exception_type, exception, traceback):
        self.close()

    def request(self, line):
        """sends one line and returns the reply line without line end"""
        self.connection.write((line + LINE_END).encode("ascii"))
        reply = self.connection.readline().decode("ascii", errors="replace").strip()
        if not reply:
            raise ProgrammerError(f"{line}: no reply within {REPLY_TIMEOUT_SECONDS} s")
        return reply

    def command(self, line):
        """sends a command or record, returns the data after "OK:" ("" for a plain OK)

        raises ProgrammerError for an ERR reply
        """
        reply = self.request(line)
        if reply == REPLY_OK:
            return ""
        if reply.startswith(REPLY_DATA_PREFIX):
            return reply[len(REPLY_DATA_PREFIX):]
        if reply.startswith(REPLY_ERROR_PREFIX):
            reason = reply[len(REPLY_ERROR_PREFIX):]
            raise ProgrammerError(f"{shorten(line)}: {reply}", reason)
        raise ProgrammerError(f"{shorten(line)}: unexpected reply {reply}")


SHORT_LINE_LENGTH = 40          # characters of a request shown in an error message


def shorten(line):
    """request line for messages, long HEX records cut"""
    if len(line) <= SHORT_LINE_LENGTH:
        return line
    return line[:SHORT_LINE_LENGTH] + "..."
