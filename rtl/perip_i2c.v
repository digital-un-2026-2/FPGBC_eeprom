module peripheral_i2c #(
    parameter CLK_FREQ = 40_000_000
)(
    input  wire        clk,
    input  wire        rst,
    input  wire [31:0] d_in,
    input  wire        cs,
    input  wire [4:0]  addr,
    input  wire        rd,
    input  wire        wr,
    output reg  [31:0] d_out,
    inout  wire        sda,
    output wire        scl
);

    // =========================================================================
    // 1. TEMPORIZACIONES (~50 kHz I2C [4 sub-pasos de 5 us] y 10 ms t_WR ST24C04)
    // =========================================================================
    localparam DELAY_10MS   = CLK_FREQ / 100;     // 400,000 ciclos @ 40 MHz
    localparam I2C_HALF_BIT = CLK_FREQ / 200_000; // 200 ciclos @ 40 MHz

    localparam CTRL_WRITE = 8'hA0;
    localparam CTRL_READ  = 8'hA1;

    // =========================================================================
    // 2. BUS I2C OPEN-DRAIN
    // =========================================================================
    reg sda_out = 1'b1;
    reg scl_reg = 1'b1;

    assign sda = sda_out ? 1'bz : 1'b0;
    assign scl = scl_reg;

    // =========================================================================
    // 3. REGISTROS MAPEADOS EN MEMORIA (offsets relativos a EEPROM_I2C_BASE)
    //    0x00: I2C_ADDR   [7:0] Dirección EEPROM bloque 0 (0x00..0xFF)
    //    0x04: I2C_DATA   [7:0] Write: dato a enviar | Read: dato leído
    //    0x08: I2C_CTRL   [0]: start_write, [1]: start_read (auto-limpiables)
    //    0x0C: I2C_STATUS [0]: busy, [1]: ack_error
    // =========================================================================
    reg [7:0] reg_addr      = 8'h00;
    reg [7:0] reg_tx_data   = 8'h00;
    reg [7:0] reg_rx_data   = 8'h00;
    reg       ack_error     = 1'b0;
    reg       start_wr_req  = 1'b0;
    reg       start_rd_req  = 1'b0;

    // =========================================================================
    // 4. ESTADOS DE LA FSM I2C
    // =========================================================================
    localparam ST_IDLE         = 4'd0;
    // Escritura
    localparam ST_WR_START     = 4'd1;
    localparam ST_WR_CTRL      = 4'd2;
    localparam ST_WR_ADDR      = 4'd3;
    localparam ST_WR_DATA      = 4'd4;
    localparam ST_WR_STOP      = 4'd5;
    localparam ST_EEPROM_WAIT  = 4'd6;
    // Lectura aleatoria
    localparam ST_RD_START1    = 4'd7;
    localparam ST_RD_CTRL_W    = 4'd8;
    localparam ST_RD_ADDR      = 4'd9;
    localparam ST_RD_RESTART   = 4'd10;
    localparam ST_RD_CTRL_R    = 4'd11;
    localparam ST_RD_READ_BYTE = 4'd12;
    localparam ST_RD_STOP      = 4'd13;

    reg [3:0]  state      = ST_IDLE;
    reg [3:0]  next_state = ST_IDLE;
    reg [31:0] timer      = 0;
    reg [2:0]  sub_step   = 0;

    reg [7:0]  i2c_tx_byte = 8'h00;
    reg [3:0]  bit_idx     = 0;
    reg        byte_active = 1'b0;
    reg        is_read_op  = 1'b0;
    reg        send_nack   = 1'b0;

    wire busy = (state != ST_IDLE) || byte_active || start_wr_req || start_rd_req;

    // =========================================================================
    // 5. INTERFAZ DE LECTURA/ESCRITURA DEL BUS DEL PROCESADOR
    // =========================================================================
    always @(posedge clk) begin
        if (rst) begin
            reg_addr     <= 8'h00;
            reg_tx_data  <= 8'h00;
            start_wr_req <= 1'b0;
            start_rd_req <= 1'b0;
            d_out        <= 32'd0;
        end else begin
            // Limpiar pulsos de arranque cuando la FSM los acepta
            if (state != ST_IDLE) begin
                start_wr_req <= 1'b0;
                start_rd_req <= 1'b0;
            end

            // Escritura desde el CPU (solo si no está ocupado)
            if (cs && wr && !busy) begin
                case (addr)
                    5'h00: reg_addr    <= d_in[7:0];
                    5'h04: reg_tx_data <= d_in[7:0];
                    5'h08: begin
                        start_wr_req <= d_in[0];
                        start_rd_req <= d_in[1];
                    end
                endcase
            end

            // Lectura hacia el CPU (solo cuando cs y rd están activos)
            if (cs && rd) begin
                case (addr)
                    5'h00:   d_out <= {24'd0, reg_addr};
                    5'h04:   d_out <= {24'd0, reg_rx_data};
                    5'h08:   d_out <= 32'd0;
                    5'h0C:   d_out <= {30'd0, ack_error, busy};
                    default: d_out <= 32'd0;
                endcase
            end else begin
                d_out <= 32'd0;
            end
        end
    end

    // =========================================================================
    // 6. MÁQUINA DE ESTADOS I2C (Mismo motor probado en top_eeprom_test.v)
    // =========================================================================
    always @(posedge clk) begin
        if (rst) begin
            state       <= ST_IDLE;
            timer       <= 0;
            sub_step    <= 0;
            sda_out     <= 1'b1;
            scl_reg     <= 1'b1;
            ack_error   <= 1'b0;
            byte_active <= 1'b0;
            reg_rx_data <= 8'h00;
        end else if (byte_active) begin
            if (timer < I2C_HALF_BIT - 1) begin
                timer <= timer + 1;
            end else begin
                timer <= 0;
                case (sub_step)
                    3'd0: begin
                        scl_reg <= 1'b0;
                        if (bit_idx < 8)
                            sda_out <= is_read_op ? 1'b1 : i2c_tx_byte[7 - bit_idx];
                        else
                            sda_out <= is_read_op ? send_nack : 1'b1;
                        sub_step <= 3'd1;
                    end
                    3'd1: begin
                        scl_reg  <= 1'b1;
                        sub_step <= 3'd2;
                    end
                    3'd2: begin
                        if (bit_idx < 8) begin
                            if (is_read_op)
                                reg_rx_data[7 - bit_idx] <= sda;
                        end else begin
                            if (!is_read_op && (sda == 1'b1))
                                ack_error <= 1'b1;
                        end
                        sub_step <= 3'd3;
                    end
                    3'd3: begin
                        scl_reg  <= 1'b0;
                        sub_step <= 3'd0;
                        if (bit_idx < 8) begin
                            bit_idx <= bit_idx + 1;
                        end else begin
                            bit_idx     <= 0;
                            byte_active <= 1'b0;
                            state       <= next_state;
                        end
                    end
                endcase
            end
        end else begin
            case (state)
                ST_IDLE: begin
                    sda_out  <= 1'b1;
                    scl_reg  <= 1'b1;
                    timer    <= 0;
                    sub_step <= 0;
                    if (start_wr_req) begin
                        ack_error <= 1'b0;
                        state     <= ST_WR_START;
                    end else if (start_rd_req) begin
                        ack_error <= 1'b0;
                        state     <= ST_RD_START1;
                    end
                end

                // --- ESCRITURA ---
                ST_WR_START: begin
                    if (timer < I2C_HALF_BIT - 1) timer <= timer + 1;
                    else begin
                        timer <= 0;
                        case (sub_step)
                            3'd0: begin sda_out <= 1'b1; scl_reg <= 1'b1; sub_step <= 3'd1; end
                            3'd1: begin sda_out <= 1'b0; sub_step <= 3'd2; end
                            3'd2: begin scl_reg <= 1'b0; sub_step <= 3'd0; state <= ST_WR_CTRL; end
                        endcase
                    end
                end

                ST_WR_CTRL: begin
                    i2c_tx_byte <= CTRL_WRITE;
                    is_read_op  <= 1'b0;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_WR_ADDR;
                    byte_active <= 1'b1;
                end

                ST_WR_ADDR: begin
                    i2c_tx_byte <= reg_addr;
                    is_read_op  <= 1'b0;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_WR_DATA;
                    byte_active <= 1'b1;
                end

                ST_WR_DATA: begin
                    i2c_tx_byte <= reg_tx_data;
                    is_read_op  <= 1'b0;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_WR_STOP;
                    byte_active <= 1'b1;
                end

                ST_WR_STOP: begin
                    if (timer < I2C_HALF_BIT - 1) timer <= timer + 1;
                    else begin
                        timer <= 0;
                        case (sub_step)
                            3'd0: begin sda_out <= 1'b0; scl_reg <= 1'b0; sub_step <= 3'd1; end
                            3'd1: begin scl_reg <= 1'b1; sub_step <= 3'd2; end
                            3'd2: begin sda_out <= 1'b1; sub_step <= 3'd0; state <= ST_EEPROM_WAIT; end
                        endcase
                    end
                end

                ST_EEPROM_WAIT: begin
                    if (timer < DELAY_10MS - 1) timer <= timer + 1;
                    else begin
                        timer <= 0;
                        state <= ST_IDLE;
                    end
                end

                // --- LECTURA ALEATORIA ---
                ST_RD_START1: begin
                    if (timer < I2C_HALF_BIT - 1) timer <= timer + 1;
                    else begin
                        timer <= 0;
                        case (sub_step)
                            3'd0: begin sda_out <= 1'b1; scl_reg <= 1'b1; sub_step <= 3'd1; end
                            3'd1: begin sda_out <= 1'b0; sub_step <= 3'd2; end
                            3'd2: begin scl_reg <= 1'b0; sub_step <= 3'd0; state <= ST_RD_CTRL_W; end
                        endcase
                    end
                end

                ST_RD_CTRL_W: begin
                    i2c_tx_byte <= CTRL_WRITE;
                    is_read_op  <= 1'b0;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_RD_ADDR;
                    byte_active <= 1'b1;
                end

                ST_RD_ADDR: begin
                    i2c_tx_byte <= reg_addr;
                    is_read_op  <= 1'b0;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_RD_RESTART;
                    byte_active <= 1'b1;
                end

                ST_RD_RESTART: begin
                    if (timer < I2C_HALF_BIT - 1) timer <= timer + 1;
                    else begin
                        timer <= 0;
                        case (sub_step)
                            3'd0: begin sda_out <= 1'b1; scl_reg <= 1'b0; sub_step <= 3'd1; end
                            3'd1: begin scl_reg <= 1'b1; sub_step <= 3'd2; end
                            3'd2: begin sda_out <= 1'b0; sub_step <= 3'd3; end
                            3'd3: begin scl_reg <= 1'b0; sub_step <= 3'd0; state <= ST_RD_CTRL_R; end
                        endcase
                    end
                end

                ST_RD_CTRL_R: begin
                    i2c_tx_byte <= CTRL_READ;
                    is_read_op  <= 1'b0;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_RD_READ_BYTE;
                    byte_active <= 1'b1;
                end

                ST_RD_READ_BYTE: begin
                    is_read_op  <= 1'b1;
                    send_nack   <= 1'b1;
                    bit_idx     <= 0;
                    sub_step    <= 0;
                    next_state  <= ST_RD_STOP;
                    byte_active <= 1'b1;
                end

                ST_RD_STOP: begin
                    if (timer < I2C_HALF_BIT - 1) timer <= timer + 1;
                    else begin
                        timer <= 0;
                        case (sub_step)
                            3'd0: begin sda_out <= 1'b0; scl_reg <= 1'b0; sub_step <= 3'd1; end
                            3'd1: begin scl_reg <= 1'b1; sub_step <= 3'd2; end
                            3'd2: begin sda_out <= 1'b1; sub_step <= 3'd0; state <= ST_IDLE; end
                        endcase
                    end
                end

                default: state <= ST_IDLE;
            endcase
        end
    end
endmodule