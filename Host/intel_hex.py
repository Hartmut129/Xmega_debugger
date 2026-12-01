"""
intel_hex.py

Reading, generating and writing Intel HEX files.

A MemoryImage holds the bytes of a file by absolute address. image_to_records() turns
an image back into records in ascending address order, with an extended linear
address record (type 04) whenever the upper 16 address bits change, as needed by the
xMega_Programmer firmware (USB_Commands.txt, section 6).
"""

BYTE_MASK = 0xFF
BITS_PER_BYTE = 8
RECORD_START = ":"
RECORD_OVERHEAD = 5             # LL, AAAA (2 bytes), TT, CC
RECORD_DATA_MAX = 255
OFFSET_RANGE = 0x10000          # a record offset AAAA has 16 bits

TYPE_DATA = 0x00
TYPE_END_OF_FILE = 0x01
TYPE_SEGMENT_ADDRESS = 0x02
TYPE_START_SEGMENT = 0x03
TYPE_LINEAR_ADDRESS = 0x04
TYPE_START_LINEAR = 0x05

SEGMENT_ADDRESS_SHIFT = 4       # type 02: base = value * 16
LINEAR_ADDRESS_SHIFT = 16       # type 04: base = value * 65536
ADDRESS_RECORD_LENGTH = 2       # data bytes of type 02 / 04
START_RECORD_LENGTH = 4         # data bytes of type 03 / 05


class HexFormatError(Exception):
    """syntax, checksum or content error in a HEX file"""


class MemoryImage:
    """bytes by absolute address"""

    def __init__(self):
        self.data = {}

    def add(self, address, values):
        """stores values from address on; the same address with another value is an error"""
        for index, value in enumerate(values):
            byte_address = address + index
            known = self.data.get(byte_address)
            if known is not None and known != value:
                raise HexFormatError(f"address 0x{byte_address:X} defined twice with different values")
            self.data[byte_address] = value

    def __len__(self):
        return len(self.data)

    def first_address(self):
        return min(self.data)

    def last_address(self):
        return max(self.data)

    def segments(self):
        """contiguous runs as a list of (start address, bytes), ascending"""
        runs = []
        run_start = None
        run_bytes = bytearray()
        previous = None
        for address in sorted(self.data):
            # a gap (address not following the previous one) ends the run
            if previous is None or address != previous + 1:
                if run_start is not None:
                    runs.append((run_start, bytes(run_bytes)))
                run_start = address
                run_bytes = bytearray()
            run_bytes.append(self.data[address])
            previous = address
        if run_start is not None:
            runs.append((run_start, bytes(run_bytes)))
        return runs


def make_record(record_type, offset, data=b""):
    """one record with checksum, e.g. make_record(TYPE_DATA, 0x100, b'\\x01\\x02')"""
    record = bytes([len(data), offset >> BITS_PER_BYTE, offset & BYTE_MASK, record_type]) + bytes(data)
    # checksum: two's complement of the byte sum, so all bytes including CC add up to 0
    checksum = (-sum(record)) & BYTE_MASK
    return RECORD_START + (record + bytes([checksum])).hex().upper()


def read_hex_file(file_name):
    """reads an Intel HEX file into a MemoryImage, raises HexFormatError"""
    image = MemoryImage()
    base_address = 0
    with open(file_name, encoding="ascii") as hex_file:
        for line_number, line in enumerate(hex_file, start=1):
            line = line.strip()
            if not line:
                continue
            try:
                if not line.startswith(RECORD_START):
                    raise HexFormatError("line does not start with ':'")
                record = bytes.fromhex(line[1:])
                if len(record) < RECORD_OVERHEAD or len(record) != RECORD_OVERHEAD + record[0]:
                    raise HexFormatError("record length does not match LL")
                if sum(record) & BYTE_MASK != 0:
                    raise HexFormatError("checksum error")
                data_length = record[0]
                offset = (record[1] << BITS_PER_BYTE) | record[2]
                record_type = record[3]
                data = record[4:4 + data_length]

                if record_type == TYPE_DATA:
                    image.add(base_address + offset, data)
                elif record_type == TYPE_END_OF_FILE:
                    break
                elif record_type == TYPE_SEGMENT_ADDRESS and data_length == ADDRESS_RECORD_LENGTH:
                    base_address = int.from_bytes(data, "big") << SEGMENT_ADDRESS_SHIFT
                elif record_type == TYPE_LINEAR_ADDRESS and data_length == ADDRESS_RECORD_LENGTH:
                    base_address = int.from_bytes(data, "big") << LINEAR_ADDRESS_SHIFT
                elif record_type in (TYPE_START_SEGMENT, TYPE_START_LINEAR) and data_length == START_RECORD_LENGTH:
                    pass        # start address: not needed for programming
                else:
                    raise HexFormatError(f"record type 0x{record_type:02X} with {data_length} data bytes")
            except ValueError:
                raise HexFormatError(f"{file_name} line {line_number}: no hex digits") from None
            except HexFormatError as error:
                raise HexFormatError(f"{file_name} line {line_number}: {error}") from None
    return image


def image_to_records(image, record_length):
    """records for the whole image, ascending, ending with the end of file record"""
    records = []
    current_upper = None
    for start, values in image.segments():
        position = 0
        while position < len(values):
            address = start + position
            upper = address >> LINEAR_ADDRESS_SHIFT
            lower = address & (OFFSET_RANGE - 1)
            if upper != current_upper:
                records.append(make_record(TYPE_LINEAR_ADDRESS, 0, upper.to_bytes(ADDRESS_RECORD_LENGTH, "big")))
                current_upper = upper
            # a record must not run past the end of its 64 KiB segment
            length = min(record_length, len(values) - position, OFFSET_RANGE - lower)
            records.append(make_record(TYPE_DATA, lower, values[position:position + length]))
            position += length
    records.append(make_record(TYPE_END_OF_FILE, 0))
    return records


def write_hex_file(file_name, image, record_length=16):
    """writes the image as an Intel HEX file"""
    with open(file_name, "w", encoding="ascii", newline="\n") as hex_file:
        for record in image_to_records(image, record_length):
            hex_file.write(record + "\n")
