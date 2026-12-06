#!/usr/bin/env python3

#
# This file is part of LiteX-Boards.
# Tang Nano 20k
# Copyright (c) 2022 Icenowy Zheng <icenowy@aosc.io>
# Copyright (c) 2022 Florent Kermarrec <florent@enjoy-digital.fr>
# SPDX-License-Identifier: BSD-2-Clause
# Tang Nano 9k
# Copyright (c) 2022 Icenowy Zheng <icenowy@aosc.io>
# SPDX-License-Identifier: BSD-2-Clause
#
# Adaptado para FPGBC unal
#
import os
from migen import *

from litex.gen import *

from litex.soc.cores.clock.gowin_gw2a import GW2APLL
from litex.soc.integration.soc import *
from litex.soc.integration.soc import SoCRegion
from litex.soc.integration.builder import *
from litex.soc.cores.gpio import GPIOIn

from litex.soc.cores.ram.gowin_hyperram import GowinHyperRAM

import FPGBC_unal_platform
from femtorv32_intermissum import FemtoRVIntermissumIRQ
from i2c_litex import I2CEEPROMController

# CRG ----------------------------------------------------------------------------------------------

class _CRG(LiteXModule):
    def __init__(self, platform, sys_clk_freq, with_hyperram):
        self.rst      = Signal()#Litex resuelve por detras
        self.cd_sys   = ClockDomain()
        self.cd_por   = ClockDomain()
        # Clk
        clk40 = platform.request("clk40")
        # Boton push de volumen, unicamente para debug
        rst_n = platform.request("global_rst_n")
        
        # Power on reset
        por_count = Signal(16, reset=2**16-1)
        por_done  = Signal()
        self.comb += self.cd_por.clk.eq(clk40)
        self.comb += por_done.eq(por_count == 0)
        self.sync.por += If(~por_done, por_count.eq(por_count - 1))

        # PLL
        self.pll = pll = GW2APLL(devicename=platform.devicename, device=platform.device)
        self.comb += pll.reset.eq(~rst_n | self.rst)
        pll.register_clkin(clk40, 40e6)
        pll.create_clkout(self.cd_sys, sys_clk_freq)

        # HyperRAM Clock.
        if with_hyperram:
            self.cd_sys4x = ClockDomain()
            pll.create_clkout(self.cd_sys4x, 4*sys_clk_freq)


# BaseSoC ------------------------------------------------------------------------------------------

class BaseSoC(SoCCore):
    def __init__(self, toolchain="apicula", sys_clk_freq=40e6,
        with_spi_flash       = False,
        with_game_buttons    = False,
        with_volume_buttons  = False,
        with_eeprom_i2c      = True,
        **kwargs):

        platform = FPGBC_unal_platform.Platform(toolchain=toolchain)
        # CRG --------------------------------------------------------------------------------------
        #PSRAM integrada no disponible <por ahora>
        with_hyperram = False #not kwargs.get("integrated_main_ram_size", 0)

        self.crg = _CRG(platform, sys_clk_freq,with_hyperram)

        # SoCCore ----------------------------------------------------------------------------------
        class GB_Link_UART_Pads:
                pass
        gb_link_uart_pads = GB_Link_UART_Pads()
        gb_link_pads = platform.request("GB_Link")
        gb_link_uart_pads.tx = gb_link_pads.serial_out
        gb_link_uart_pads.rx = gb_link_pads.serial_in
        
        SoCCore.__init__(self, platform, sys_clk_freq, ident="LiteX SoC on FPGBC", uart_pads=gb_link_uart_pads, **kwargs)

        # SPI Flash: 25Q16JVSIQ ----------------------------------------------------------------------
        if with_spi_flash:
            from litespi.modules import W25Q16JV as SpiFlashModule
            from litespi.opcodes import SpiNorFlashOpCodes as Codes
            self.add_spi_flash(mode="1x", module=SpiFlashModule(Codes.READ_1_1_1))
        
        # EEPROM I2C (ST24C04) ---------------------------------------------------------------------
        if with_eeprom_i2c:
            eeprom_pads = platform.request("eeprom_i2c")
            self.eeprom_i2c = I2CEEPROMController(
                platform = platform,
                pads     = eeprom_pads,
                clk_freq = int(sys_clk_freq)
            )
            self.bus.add_slave(
                name   = "eeprom_i2c",
                slave  = self.eeprom_i2c.bus,
                region = SoCRegion(origin=0x80450000, size=0x00001000, mode="rw", cached=False)
            )

        # Buttons ----------------------------------------------------------------------------------
        if with_game_buttons:
            self.game_buttons = GPIOIn(pads=platform.request("game_buttons_n"),with_irq=self.irq.enabled)
            if self.irq.enabled: 
                self.irq.add("game_buttons", use_loc_if_exists=True)
        #if with_volume_buttons:    
        #    self.volume_buttons = GPIOIn(pads=platform.request("volume_buttons_n"),with_irq=self.irq.enabled)
        #    if self.irq.enabled: 
        #        self.irq.add("volume_buttons", use_loc_if_exists=True)

# Build --------------------------------------------------------------------------------------------

def main():
    from litex.build.parser import LiteXArgumentParser
    parser = LiteXArgumentParser(platform=FPGBC_unal_platform.Platform, description="LiteX SoC on Tang Nano 20K.")
    parser.add_target_argument("--flash",               action="store_true", help="Flash bitstream.")
    parser.add_target_argument("--sys-clk-freq",        default=40e6, type=float, help="System clock frequency.")
    parser.add_target_argument("--with-game-buttons",   action="store_true", help="Habilitar botones de juego")
    parser.add_target_argument("--with-volume-buttons", action="store_true", help="Habilitar botones de volumen")
    parser.add_target_argument("--no-eeprom-i2c",       action="store_true", help="Deshabilitar EEPROM I2C")
    
    parser.set_defaults(
        cpu_type="femtorv",
        cpu_variant="intermissum",#Soporte para interrupciones, no tiene soporte por parte de LiteX
        toolchain="apicula",
        integrated_main_ram_size = 0x4000,#16KiB ~16KB
        with_game_buttons = True
        )
    args = parser.parse_args()
    soc = BaseSoC(
        toolchain            = args.toolchain,
        sys_clk_freq         = args.sys_clk_freq,
        #with_spi_flash       = args.with_spi_flash,
        with_game_buttons    = args.with_game_buttons,
        with_volume_buttons  = args.with_volume_buttons,
        with_eeprom_i2c      = not args.no_eeprom_i2c,
        **parser.soc_argdict
    )

    builder = Builder(soc, **parser.builder_argdict)
    builder.add_software_package(name="lib_unal",src_dir=os.path.abspath(os.path.join(os.path.dirname(__file__),"../firmware/lib_unal")))
    builder.add_software_library(name="lib_unal")
    if args.build:
        builder.build(**parser.toolchain_argdict)

    if args.load:
        prog = soc.platform.create_programmer()
        prog.load_bitstream(builder.get_bitstream_filename(mode="sram"))

    if args.flash:
        prog = soc.platform.create_programmer()
        prog.flash(0, builder.get_bitstream_filename(mode="flash", ext=".fs"), external=True)

if __name__ == "__main__":
    main()