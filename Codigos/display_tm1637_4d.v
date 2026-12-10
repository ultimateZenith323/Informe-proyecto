`timescale 1ns / 1ps
// ============================================================================
//  display_tm1637_4d.v
//  Driver del display TM1637 de 4 dígitos, controlado desde el procesador.
//
//  Basado en display_tm1637.v del lab03 (mismas dos máquinas de estados y
//  la misma secuencia de bits), con estos cambios:
//    - Escribe los 4 dígitos (antes solo 2).
//    - Muestra números decimales (0-9) en lugar de hexadecimales.
//    - El valor llega desde main.c por un AXI GPIO (entrada 'valor').
//    - Corre con FCLK_CLK0 (50 MHz) y genera internamente un 'tick' de
//      ~100 kHz, así que ya no hace falta DivFreq.
//
//  Formato de 'valor' (lo escribe main.c en el AXI GPIO):
//    valor[15:12] -> dígito 1 (izquierda)  = nivel del sismo
//    valor[11:8]  -> dígito 2
//    valor[7:4]   -> dígito 3
//    valor[3:0]   -> dígito 4 (derecha)
//    valor[19:16] -> punto (o dos puntos) de cada dígito; bit 19 = dígito 1
//    valor[31:20] -> sin uso
//  Código de cada dígito: 0-9 = número, A = '-', E = 'E', otro = apagado.
//
//  Protocolo (se repite todo el tiempo, ~300 veces por segundo):
//    START 0x40 STOP              -> escritura con auto-incremento
//    START 0xC0 d1 d2 d3 d4 STOP  -> 4 dígitos desde la dirección 0
//    START 0x88|BRILLO STOP       -> display encendido + brillo
//  El valor se captura al final de cada trama, así nunca se ve una
//  mezcla de dígitos viejos y nuevos.
// ============================================================================
module display_tm1637_4d #(
    parameter CLK_HZ  = 50000000,   // frecuencia de 'clk' (FCLK_CLK0)
    parameter TICK_HZ = 100000,     // ritmo de la máquina (igual al DivCLK del lab03)
    parameter BRILLO  = 7           // 0 (mínimo) .. 7 (máximo)
)(
    input             clk,
    input             resetn,       // reset activo en bajo (peripheral_aresetn)
    input      [31:0] valor,
    output reg        tm_clk,
    output reg        tm_dio
);

    // ------------------------------------------------------------------
    // Base de tiempo: un pulso 'tick' cada CLK_HZ/TICK_HZ ciclos.
    // Reemplaza al DivFreq del lab03 (todo queda en un solo reloj).
    // ------------------------------------------------------------------
    localparam integer DIV = CLK_HZ / TICK_HZ;   // 500 con 50 MHz / 100 kHz
    localparam [7:0]   CMD_DISPLAY = 8'h88 | (BRILLO & 7);

    reg [15:0] div_cnt;
    wire       tick = (div_cnt == DIV - 1);

    always @(posedge clk or negedge resetn) begin
        if (!resetn)   div_cnt <= 16'd0;
        else if (tick) div_cnt <= 16'd0;
        else           div_cnt <= div_cnt + 16'd1;
    end

    // ------------------------------------------------------------------
    // Decodificador decimal -> 7 segmentos (bit0 = a ... bit6 = g)
    // ------------------------------------------------------------------
    function [6:0] dec_7seg;
        input [3:0] d;
        begin
            case (d)
                4'd0:    dec_7seg = 7'b0111111;
                4'd1:    dec_7seg = 7'b0000110;
                4'd2:    dec_7seg = 7'b1011011;
                4'd3:    dec_7seg = 7'b1001111;
                4'd4:    dec_7seg = 7'b1100110;
                4'd5:    dec_7seg = 7'b1101101;
                4'd6:    dec_7seg = 7'b1111101;
                4'd7:    dec_7seg = 7'b0000111;
                4'd8:    dec_7seg = 7'b1111111;
                4'd9:    dec_7seg = 7'b1101111;
                4'hA:    dec_7seg = 7'b1000000;   // '-'
                4'hE:    dec_7seg = 7'b1111001;   // 'E'
                default: dec_7seg = 7'b0000000;   // apagado
            endcase
        end
    endfunction

    // bit 7 de cada byte = punto decimal / dos puntos del dígito
    wire [7:0] seg1 = {valor[19], dec_7seg(valor[15:12])};
    wire [7:0] seg2 = {valor[18], dec_7seg(valor[11:8])};
    wire [7:0] seg3 = {valor[17], dec_7seg(valor[7:4])};
    wire [7:0] seg4 = {valor[16], dec_7seg(valor[3:0])};

    // ------------------------------------------------------------------
    // Máquina primaria: decide qué byte se envía
    // ------------------------------------------------------------------
    reg  [2:0] estado1;
    reg  [7:0] dig1, dig2, dig3, dig4;   // valor capturado (latch)
    reg  [7:0] data;
    reg        start;
    reg  [2:0] num_byte1;                // bytes que siguen en la misma trama
    reg        finish;

    always @(posedge clk or negedge resetn) begin
        if (!resetn) begin
            estado1 <= 3'd0;
            dig1    <= 8'd0;
            dig2    <= 8'd0;
            dig3    <= 8'd0;
            dig4    <= 8'd0;
        end else if (tick) begin
            case (estado1)
                3'd0: estado1 <= 3'd1;
                3'd7: if (finish) begin            // terminó 0x8F: captura el nuevo valor
                          dig1    <= seg1;
                          dig2    <= seg2;
                          dig3    <= seg3;
                          dig4    <= seg4;
                          estado1 <= 3'd0;
                      end
                default: if (finish) estado1 <= estado1 + 3'd1;   // estados 1..6
            endcase
        end
    end

    always @(*) begin
        start     = 1'b1;
        num_byte1 = 3'd0;
        case (estado1)
            3'd1: data = 8'h40;                              // auto-incremento
            3'd2: begin data = 8'hC0; num_byte1 = 3'd4; end  // dirección 0 + 4 datos
            3'd3: data = dig1;
            3'd4: data = dig2;
            3'd5: data = dig3;
            3'd6: data = dig4;
            3'd7: data = CMD_DISPLAY;                        // display ON + brillo
            default: begin data = 8'h00; start = 1'b0; end
        endcase
    end

    // ------------------------------------------------------------------
    // Máquina secundaria: genera START, 8 bits (LSB primero), ACK y STOP.
    // Es la misma del lab03; solo avanza cuando hay 'tick'.
    // ------------------------------------------------------------------
    reg [2:0] num_byte2;
    reg [7:0] data_actual;
    reg [3:0] estado2;
    reg [2:0] contador;

    always @(posedge clk or negedge resetn) begin
        if (!resetn) begin
            estado2     <= 4'd0;
            contador    <= 3'd0;
            num_byte2   <= 3'd0;
            data_actual <= 8'd0;
        end else if (tick) begin
            case (estado2)
                4'd0: if (start) begin
                    contador    <= 3'd0;
                    estado2     <= 4'd1;
                    data_actual <= data;
                    num_byte2   <= num_byte1;
                end
                4'd1: estado2 <= 4'd2;
                4'd2: estado2 <= 4'd3;
                4'd3: estado2 <= 4'd4;
                4'd4: estado2 <= 4'd5;
                4'd5: estado2 <= 4'd6;
                4'd6: if (contador == 3'd7) begin
                    if (num_byte2 == 3'd0) estado2 <= 4'd7;     // último byte -> STOP
                    else begin
                        num_byte2 <= num_byte2 - 3'd1;          // sigue otro byte
                        contador  <= 3'd0;
                        estado2   <= 4'd12;
                    end
                end else begin
                    contador    <= contador + 3'd1;
                    data_actual <= data_actual >> 1;
                    estado2     <= 4'd3;
                end
                4'd7:  estado2 <= 4'd8;
                4'd8:  estado2 <= 4'd9;
                4'd9:  estado2 <= 4'd10;
                4'd10: estado2 <= 4'd11;
                4'd11: estado2 <= 4'd0;
                4'd12: estado2 <= 4'd13;
                4'd13: begin
                    estado2     <= 4'd1;
                    data_actual <= data;
                end
                default: estado2 <= 4'd0;
            endcase
        end
    end

    reg clk_c, dio_c;

    always @(*) begin
        finish = 1'b0;
        dio_c  = 1'b0;
        clk_c  = 1'b0;
        case (estado2)
            4'd0:       begin dio_c = 1'b1;           clk_c = 1'b1; end  // reposo
            4'd1:       begin dio_c = 1'b0;           clk_c = 1'b1; end  // START
            4'd2:       begin dio_c = 1'b0;           clk_c = 1'b0; end
            4'd3:       begin dio_c = data_actual[0]; clk_c = 1'b0; end  // pone el bit
            4'd4, 4'd5: begin dio_c = data_actual[0]; clk_c = 1'b1; end  // flanco de reloj
            4'd6:       begin dio_c = data_actual[0]; clk_c = 1'b0; end
            4'd7:       begin dio_c = 1'b0;           clk_c = 1'b0; finish = 1'b1; end
            4'd8, 4'd9: begin dio_c = 1'b0;           clk_c = 1'b1; end  // pulso del ACK
            4'd10:      begin dio_c = 1'b0;           clk_c = 1'b0; end
            4'd11:      begin dio_c = 1'b0;           clk_c = 1'b1; end  // -> STOP en estado 0
            4'd12:      begin dio_c = 1'b0;           clk_c = 1'b0; finish = 1'b1; end
            4'd13:      begin dio_c = 1'b0;           clk_c = 1'b1; end  // ACK entre bytes
            default:    begin dio_c = 1'b0;           clk_c = 1'b0; end
        endcase
    end

    // Salidas registradas: evita pulsos falsos (glitches) en CLK y DIO
    // mientras cambian los bits del estado.
    always @(posedge clk or negedge resetn) begin
        if (!resetn) begin
            tm_clk <= 1'b1;
            tm_dio <= 1'b1;
        end else begin
            tm_clk <= clk_c;
            tm_dio <= dio_c;
        end
    end

endmodule
