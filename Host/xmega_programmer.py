"""
xmega_programmer.py

Programming operations of the xMega_Programmer (USB_Commands.txt, sections 4 ... 6):
connect, erase, write a memory image, read back and verify, fuses, read the lock bits
(writing the lock bits is not supported on purpose: they stay unlocked).
"""

from intel_hex import MemoryImage, image_to_records
from programmer_link import ProgrammerError

SPACE_FLASH = "FLASH"
SPACE_EEPROM = "EEPROM"
SPACE_USERSIG = "USERSIG"
SPACE_PRODSIG = "PRODSIG"
SPACE_FUSES = "FUSES"

READ_LENGTH_MAX = 256           # bytes per READ command (firmware limit)
RECORD_DATA_LENGTH = 128        # data bytes per HEX record sent to the firmware
END_REPLY_PREFIX = "END:"
END_REPLY_FIELDS = 3            # bytes, first, last
HEX_BASE = 16
DIGITS_PER_BYTE = 2
MISMATCHES_REPORTED = 10        # verify stops collecting after this many differences


def no_progress(done, total):
    """default progress callback: shows nothing"""


class XmegaProgrammer:
    """operations on top of a ProgrammerLink"""

    def __init__(self, link):
        self.link = link

    def version(self):
        """e.g. "xMega_Programmer:0.1" """
        return self.link.command("VER")

    def status(self):
        """dict with state, power, vcc and clock"""
        state, power, vcc, clock = self.link.command("STATUS").split(":")
        return {"state": state, "power": power == "1", "vcc": vcc == "1", "clock": int(clock, HEX_BASE)}

    def set_vcc_sense(self, on):
        self.link.command(f"CONFIG VCCSENSE {int(on)}")

    def power(self, on):
        if on:
            self.link.command("POWER ON")
        else:
            self.link.command("POWER OFF")

    def connect(self, clock):
        """enables PDI and NVM access, returns the signature, e.g. "1E9744" """
        return self.link.command(f"CONNECT {clock}")

    def disconnect(self):
        self.link.command("DISCONNECT")

    def abort(self):
        self.link.command("ABORT")

    def set_clock(self, clock):
        """returns the clock actually set in Hz"""
        return int(self.link.command(f"CLOCK {clock}"), HEX_BASE)

    def erase(self, what, boot_start=None):
        """what: CHIP, APP, BOOT (needs boot_start), EEPROM or USERSIG"""
        if what == "BOOT":
            self.link.command(f"ERASE BOOT 0x{boot_start:X}")
        else:
            self.link.command(f"ERASE {what}")

    def write_image(self, space, image, page_size, progress=no_progress):
        """writes image into space with a write session, checks the byte count of the
        end of file reply; on an error the session is aborted and the error raised"""
        records = image_to_records(image, RECORD_DATA_LENGTH)
        self.link.command(f"WRITE {space} {page_size}")
        try:
            end_reply = ""
            for index, record in enumerate(records):
                end_reply = self.link.command(record)
                progress(index + 1, len(records))
        except ProgrammerError:
            self.abort()
            raise

        fields = end_reply[len(END_REPLY_PREFIX):].split(":")
        if not end_reply.startswith(END_REPLY_PREFIX) or len(fields) != END_REPLY_FIELDS:
            raise ProgrammerError(f"WRITE {space}: unexpected end reply {end_reply}")
        byte_count = int(fields[0], HEX_BASE)
        if byte_count != len(image):
            raise ProgrammerError(f"WRITE {space}: programmer received {byte_count} bytes, file has {len(image)}")

    def read(self, space, address, length, progress=no_progress):
        """reads length bytes from address in space, in READ_LENGTH_MAX chunks"""
        result = bytearray()
        while len(result) < length:
            chunk_length = min(READ_LENGTH_MAX, length - len(result))
            reply = self.link.command(f"READ {space} 0x{address + len(result):X} {chunk_length}")
            result += bytes.fromhex(reply)
            progress(len(result), length)
        return bytes(result)

    def verify_image(self, space, image, progress=no_progress):
        """reads every byte of the image back
        returns a list of (address, expected, read), at most MISMATCHES_REPORTED"""
        mismatches = []
        done = 0
        total = len(image)
        for start, expected_bytes in image.segments():
            def segment_progress(segment_done, segment_total, offset=done):
                progress(offset + segment_done, total)
            read_bytes = self.read(space, start, len(expected_bytes), segment_progress)
            done += len(expected_bytes)
            for offset, (expected, actual) in enumerate(zip(expected_bytes, read_bytes)):
                if expected != actual:
                    mismatches.append((start + offset, expected, actual))
                    if len(mismatches) >= MISMATCHES_REPORTED:
                        return mismatches
        return mismatches

    def read_image(self, space, address, length, progress=no_progress):
        """reads a range into a MemoryImage at its own addresses"""
        image = MemoryImage()
        image.add(address, self.read(space, address, length, progress))
        return image

    def read_fuse(self, fuse_number):
        return int(self.link.command(f"FUSE {fuse_number} ?"), HEX_BASE)

    def write_fuse(self, fuse_number, value):
        self.link.command(f"FUSE {fuse_number} 0x{value:02X}")

    def read_lock(self):
        return int(self.link.command("LOCK ?"), HEX_BASE)
