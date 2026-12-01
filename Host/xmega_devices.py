"""
xmega_devices.py

XMEGA devices known by signature: name, page sizes and boot section start.

The values are taken from avrdude.conf and the XMEGA data sheets as remembered;
CHECK THEM AGAINST THE DATA SHEET of your device before relying on them. A wrong flash
page size destroys data: "erase & write page" erases a whole page of the real size.
Unknown devices or different values: use --flash-page / --eeprom-page / --boot-start.

All values here are in BYTES. XMEGA data sheets give flash addresses and page sizes in
16 bit WORDS: double them. Example ATxmega192A3: boot section 0x18000 ... 0x18FFF (words)
= 0x30000 ... 0x31FFF (bytes), page 256 words = 512 bytes.
"""

from dataclasses import dataclass


@dataclass(frozen=True)
class XmegaDevice:
    name: str
    signature: str              # as returned by CONNECT: DEVID0 DEVID1 DEVID2 = data sheet
                                # byte 0, byte 1, byte 2; e.g. ATxmega192A3 "1E9744" is
                                # byte 0 = 0x1E, byte 1 = 0x97, byte 2 = 0x44
    flash_page_size: int        # bytes
    eeprom_page_size: int       # bytes
    boot_start: int             # start of the boot section in the FLASH space (= application size)
    user_signature_size: int    # bytes, one flash page


KIBIBYTE = 1024

DEVICES = [
    #            name               signature  flash page  EEPROM page  boot start          user signature
    XmegaDevice("ATxmega16A4U",   "1E9441", 256, 32, 16 * KIBIBYTE, 256),
    XmegaDevice("ATxmega32A4U",   "1E9541", 256, 32, 32 * KIBIBYTE, 256),
    XmegaDevice("ATxmega64A4U",   "1E9646", 256, 32, 64 * KIBIBYTE, 256),
    XmegaDevice("ATxmega128A4U",  "1E9746", 512, 32, 128 * KIBIBYTE, 512),
    XmegaDevice("ATxmega64A3U",   "1E9642", 256, 32, 64 * KIBIBYTE, 256),
    XmegaDevice("ATxmega128A3U",  "1E9742", 512, 32, 128 * KIBIBYTE, 512),
    XmegaDevice("ATxmega192A3(U)", "1E9744", 512, 32, 192 * KIBIBYTE, 512),
    XmegaDevice("ATxmega256A3U",  "1E9842", 512, 32, 256 * KIBIBYTE, 512),
    XmegaDevice("ATxmega128A1U",  "1E974C", 512, 32, 128 * KIBIBYTE, 512),
]


def find_device(signature):
    """device by signature (hex string, any case), None if unknown"""
    for device in DEVICES:
        if device.signature == signature.upper():
            return device
    return None
