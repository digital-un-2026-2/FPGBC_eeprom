import os
import glob
from migen import *
from litex.gen import *
from litex.soc.interconnect import wishbone


class I2CEEPROMController(LiteXModule):
    """
    Wrapper LiteX (Wishbone -> Bus nativo) para peripheral_i2c (EEPROM ST24C04).
    Mantiene los registros en offsets 0x00, 0x04, 0x08 y 0x0C usados por eeprom_scores.c.
    """
    def __init__(self, platform, pads, clk_freq=40_000_000):
        self.bus = wishbone.Interface(data_width=32, adr_width=30)

        cs     = Signal()
        rd     = Signal()
        wr     = Signal()
        d_out  = Signal(32)
        active = Signal()

        # Convierte dirección por palabra Wishbone (adr[2:0]) a byte offset (0x00, 0x04, 0x08, 0x0C)
        byte_addr = Signal(5)
        self.comb += byte_addr.eq(Cat(Constant(0, 2), self.bus.adr[:3]))

        # Protocolo Wishbone clásico
        self.comb += [
            active.eq(self.bus.cyc & self.bus.stb),
            cs.eq(active),
            wr.eq(active & self.bus.we & ~self.bus.ack),
            rd.eq(active & ~self.bus.we & ~self.bus.ack),
            self.bus.dat_r.eq(d_out),
        ]

        self.sync += [
            self.bus.ack.eq(active & ~self.bus.ack)
        ]

        self.specials += Instance("peripheral_i2c",
            p_CLK_FREQ = int(clk_freq),
            i_clk      = ClockSignal("sys"),
            i_rst      = ResetSignal("sys"),
            i_d_in     = self.bus.dat_w,
            i_cs       = cs,
            i_addr     = byte_addr,
            i_rd       = rd,
            i_wr       = wr,
            o_d_out    = d_out,
            io_sda     = pads.sda,
            o_scl      = pads.scl,   # <-- CAMBIO 1: o_scl en lugar de io_scl
        )

        # <-- CAMBIO 2: Ruta relativa a ../rtl/ respecto a gateware/i2c_litex.py
        gateware_dir = os.path.dirname(os.path.abspath(__file__))
        rtl_dir = os.path.abspath(os.path.join(gateware_dir, "..", "rtl"))
        vfiles = sorted(glob.glob(os.path.join(rtl_dir, "*.v")))
        assert vfiles, f"No se encontraron archivos Verilog I2C en {rtl_dir}"
        for vfile in vfiles:
            platform.add_source(vfile)