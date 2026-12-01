"""
xmega_prog.py

Command line tool for the xMega_Programmer (NUCLEO-F446RE PDI programmer).
Commands and replies: USB_Commands.txt. Needs: pip install pyserial

examples
  python xmega_prog.py --info
  python xmega_prog.py --flash tinyg-450.06.hex
  python xmega_prog.py --flash tinyg-450.06.hex xboot-x192a3.hex --fuse 2=0xBF   with bootloader
  python xmega_prog.py --flash app.hex --eeprom app.eep --fuse 2=0xBF --clock 4000000
  python xmega_prog.py --read FLASH 0 0x30000 backup.hex
  python xmega_prog.py --erase                      chip erase only

order of operations: connect, chip erase (before --flash unless --no-erase, or --erase),
flash, EEPROM, user signature, fuses, reads, disconnect
the lock bits are never written (read only with --info): they stay unlocked
"""

import argparse
import sys
import time

from intel_hex import HexFormatError, MemoryImage, read_hex_file, write_hex_file
from programmer_link import ProgrammerError, ProgrammerLink
from xmega_devices import find_device
from xmega_programmer import (SPACE_EEPROM, SPACE_FLASH, SPACE_USERSIG, XmegaProgrammer)

DEFAULT_CLOCK_HZ = 1000000
FUSE_NUMBERS = (0, 1, 2, 4, 5)          # FUSEBYTE3 does not exist
BYTE_VALUE_MAX = 0xFF
PERCENT = 100
PROGRESS_STEP_PERCENT = 5               # progress line updated every 5 %
EXIT_OK = 0
EXIT_ERROR = 1
READ_ARGUMENTS = 4                      # SPACE ADDRESS LENGTH FILE
BINARY_SUFFIX = ".bin"


class ProgressPrinter:
    """prints "label  45 %" on one line, updated in PROGRESS_STEP_PERCENT steps"""

    def __init__(self, label):
        self.label = label
        self.shown = -1

    def __call__(self, done, total):
        percent = done * PERCENT // total
        # print only when a new step is reached, and always at 100 %
        if percent // PROGRESS_STEP_PERCENT != self.shown // PROGRESS_STEP_PERCENT or done == total:
            self.shown = percent
            print(f"\r  {self.label:10} {percent:3d} %", end="", flush=True)
            if done == total:
                print()


def number(text):
    """decimal or 0x hexadecimal number for argparse"""
    return int(text, 0)


def fuse_setting(text):
    """N=VALUE for --fuse"""
    try:
        fuse_text, value_text = text.split("=")
        fuse_number = int(fuse_text, 0)
        value = int(value_text, 0)
    except ValueError:
        raise argparse.ArgumentTypeError(f"{text}: expected N=VALUE, e.g. 2=0xBF") from None
    if fuse_number not in FUSE_NUMBERS or not 0 <= value <= BYTE_VALUE_MAX:
        raise argparse.ArgumentTypeError(f"{text}: fuse 0, 1, 2, 4 or 5, value 0 ... 0xFF")
    return fuse_number, value


def parse_arguments():
    parser = argparse.ArgumentParser(description="AVR XMEGA PDI programmer (xMega_Programmer)",
                                     formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    parser.add_argument("--port", help="COM port, default: search USB VID 0483 / PID 5740")
    parser.add_argument("--clock", type=number, default=DEFAULT_CLOCK_HZ, help="PDI clock in Hz (default 1000000, max 5625000)")
    parser.add_argument("--power", action="store_true", help="switch the DUT supply (D4) on before and off after")
    parser.add_argument("--vcc-sense", action="store_true", help="check the DUT supply on D5 before connecting")
    parser.add_argument("--device", help="expected device name, stop if the signature differs")
    parser.add_argument("--flash-page", type=number, help="flash page size in bytes (default: device table)")
    parser.add_argument("--eeprom-page", type=number, help="EEPROM page size in bytes (default: device table)")
    parser.add_argument("--boot-start", type=number, help="boot section start in bytes (default: device table)")
    parser.add_argument("--info", action="store_true", help="show fuses and lock bits")
    parser.add_argument("--erase", action="store_true", help="chip erase (also without --flash)")
    parser.add_argument("--no-erase", action="store_true", help="no chip erase before --flash")
    parser.add_argument("--no-verify", action="store_true", help="do not read back after writing")
    parser.add_argument("--flash", metavar="FILE", nargs="+", help="Intel HEX file(s) for the flash, e.g. application and bootloader")
    parser.add_argument("--eeprom", metavar="FILE", nargs="+", help="Intel HEX file(s) for the EEPROM (.eep)")
    parser.add_argument("--usersig", metavar="FILE", nargs="+", help="Intel HEX file(s) for the user signature row")
    parser.add_argument("--fuse", type=fuse_setting, action="append", default=[], metavar="N=VALUE", help="write fuse byte N")
    parser.add_argument("--read", nargs=READ_ARGUMENTS, action="append", default=[], metavar=("SPACE", "ADDRESS", "LENGTH", "FILE"),
                        help="read FLASH, EEPROM, USERSIG, PRODSIG or FUSES into FILE (.hex or .bin)")
    return parser.parse_args()


def load_hex(file_names, label):
    """reads one or more HEX files into one image; overlapping bytes must be equal"""
    image = MemoryImage()
    for file_name in file_names:
        part = read_hex_file(file_name)
        print(f"{label}: {file_name}, {len(part)} bytes, 0x{part.first_address():X} ... 0x{part.last_address():X}")
        for start, values in part.segments():
            image.add(start, values)
    if len(file_names) > 1:
        print(f"{label}: together {len(image)} bytes in {len(image.segments())} ranges")
    return image


def page_size(override, device, attribute, label):
    """page size from the command line, else from the device table"""
    if override is not None:
        return override
    if device is None:
        raise ProgrammerError(f"unknown device: give --{label}")
    return getattr(device, attribute)


def write_and_verify(programmer, space, image, size, verify):
    start = time.monotonic()
    programmer.write_image(space, image, size, ProgressPrinter(f"write {space}"))
    print(f"  {len(image)} bytes written in {time.monotonic() - start:.1f} s")
    if not verify:
        return
    start = time.monotonic()
    mismatches = programmer.verify_image(space, image, ProgressPrinter(f"verify"))
    if mismatches:
        for address, expected, actual in mismatches:
            print(f"  0x{address:06X}: expected 0x{expected:02X}, read 0x{actual:02X}")
        raise ProgrammerError(f"verify {space} failed")
    print(f"  verified in {time.monotonic() - start:.1f} s")


def run(arguments, programmer):
    """all operations of one call; the caller disconnects"""
    images = {}
    if arguments.flash:
        images[SPACE_FLASH] = load_hex(arguments.flash, "flash")
    if arguments.eeprom:
        images[SPACE_EEPROM] = load_hex(arguments.eeprom, "EEPROM")
    if arguments.usersig:
        images[SPACE_USERSIG] = load_hex(arguments.usersig, "user signature")

    print(f"programmer: {programmer.version()} on {programmer.link.port}")
    programmer.set_vcc_sense(arguments.vcc_sense)
    if arguments.power:
        programmer.power(True)

    signature = programmer.connect(arguments.clock)
    device = find_device(signature)
    device_name = "unknown device"
    if device is not None:
        device_name = device.name
    print(f"connected: signature {signature} ({device_name}), PDI clock {programmer.status()['clock']} Hz")
    if arguments.device and (device is None or arguments.device.lower() not in device.name.lower()):
        raise ProgrammerError(f"expected {arguments.device}, found {signature} ({device_name})")

    if arguments.info:
        fuses = "  ".join(f"FUSE{fuse}=0x{programmer.read_fuse(fuse):02X}" for fuse in FUSE_NUMBERS)
        print(f"  {fuses}  LOCK=0x{programmer.read_lock():02X}")

    verify = not arguments.no_verify
    if arguments.erase or (SPACE_FLASH in images and not arguments.no_erase):
        start = time.monotonic()
        programmer.erase("CHIP")
        print(f"chip erase: {time.monotonic() - start:.1f} s")

    if SPACE_FLASH in images:
        image = images[SPACE_FLASH]
        boot_start = arguments.boot_start
        if boot_start is None and device is not None:
            boot_start = device.boot_start
        if boot_start is not None and image.last_address() >= boot_start:
            print(f"  note: the file contains boot section data (from 0x{boot_start:X})")
        size = page_size(arguments.flash_page, device, "flash_page_size", "flash-page")
        write_and_verify(programmer, SPACE_FLASH, image, size, verify)

    if SPACE_EEPROM in images:
        size = page_size(arguments.eeprom_page, device, "eeprom_page_size", "eeprom-page")
        write_and_verify(programmer, SPACE_EEPROM, images[SPACE_EEPROM], size, verify)

    if SPACE_USERSIG in images:
        programmer.erase("USERSIG")
        size = page_size(arguments.flash_page, device, "user_signature_size", "flash-page")
        write_and_verify(programmer, SPACE_USERSIG, images[SPACE_USERSIG], size, verify)

    for fuse_number, value in arguments.fuse:
        programmer.write_fuse(fuse_number, value)
        read_back = programmer.read_fuse(fuse_number)
        print(f"fuse {fuse_number}: wrote 0x{value:02X}, reads 0x{read_back:02X}")

    for space, address_text, length_text, file_name in arguments.read:
        address = int(address_text, 0)
        length = int(length_text, 0)
        image = programmer.read_image(space.upper(), address, length, ProgressPrinter(f"read {space}"))
        if file_name.lower().endswith(BINARY_SUFFIX):
            with open(file_name, "wb") as binary_file:
                binary_file.write(bytes(image.data[address + offset] for offset in range(length)))
        else:
            write_hex_file(file_name, image)
        print(f"  {length} bytes from {space} 0x{address:X} saved to {file_name}")


def main():
    arguments = parse_arguments()
    start = time.monotonic()
    try:
        with ProgrammerLink(arguments.port) as link:
            programmer = XmegaProgrammer(link)
            try:
                run(arguments, programmer)
            finally:
                # leave the DUT running and unpowered (if we powered it), errors here are secondary
                try:
                    programmer.abort()
                    programmer.disconnect()
                    if arguments.power:
                        programmer.power(False)
                except ProgrammerError:
                    pass
    except (ProgrammerError, HexFormatError, OSError) as error:
        print(f"\nerror: {error}")
        return EXIT_ERROR
    print(f"done in {time.monotonic() - start:.1f} s")
    return EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
