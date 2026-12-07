`timescale 1ns / 1ps
// ============================================================================
//  US.v - Sensor ultrasónico (HC-SR04)
//
//  Es el mismo módulo que ya les funciona, con dos cambios:
//   1. Los tiempos salen del parámetro CLK_HZ. Antes estaban escritos para
//      125 MHz; en el block design el reloj es FCLK_CLK0 (50 MHz). Con
//      CLK_HZ = 125000000 da exactamente los mismos números de antes.
//   2. La entrada Eco pasa por dos flip-flops antes de usarse
//      (sincronizador), porque llega de afuera sin relación con el reloj.
//
//  objeto = 1 cuando el eco dura <= 0,5 ms (objeto a menos de ~8,6 cm)
//  durante 0,5 s seguidos.
// ============================================================================
module US #(
    parameter integer CLK_HZ = 50000000      // FCLK_CLK0 del Zynq
)(
    input      CLK,
    input      Eco,
    output reg objeto,
    output reg trig
);
    // Mismos tiempos que el original (con 125 MHz: 1250, 7500000, 62500, 62500000)
    localparam integer T_TRIG     = CLK_HZ / 100000;     // 10 us de pulso de disparo
    localparam integer T_CICLO    = (CLK_HZ / 1000) * 60; // 60 ms entre disparos
    localparam integer UMBRAL     = CLK_HZ / 2000;       // 0,5 ms de eco ~ 8,6 cm
    localparam integer T_CONFIRMA = CLK_HZ / 2;          // 0,5 s detectando seguido

    // Se generan los registros para cada variable necesaria del ultrasonico.
    reg [26:0] cont;
    reg [26:0] cont_t;
    reg [26:0] distancia;
    reg [26:0] debounce;
    reg        eco_s1, eco_s2;   // sincronizador de la entrada Eco

    initial begin
        cont      = 0;
        trig      = 1'b0;
        cont_t    = 0;
        distancia = {27{1'b1}};   // "lejos" hasta tener la primera medida
        objeto    = 0;
        debounce  = 0;
        eco_s1    = 0;
        eco_s2    = 0;
    end

    always @(posedge CLK) begin
        eco_s1 <= Eco;
        eco_s2 <= eco_s1;
    end

    // Calculo para el sensor ultrasonico.
    always @(posedge CLK) begin
        cont <= cont + 1;
        if (cont < T_TRIG) begin                 // pulso de Trigger
            trig <= 1'b1;
        end
        else if (cont > T_CICLO) begin           // 60 ms para volver a activar el Trigger
            trig   <= 1'b0;
            cont   <= 0;
            cont_t <= 0;
        end
        else begin
            trig <= 1'b0;
            if (eco_s2 == 1'b1) begin
                cont_t <= cont_t + 1;
            end
            else if (cont_t > 0) begin
                distancia <= cont_t;             // duración del eco en ciclos de reloj
                cont_t    <= 0;
            end
        end
    end

    // Condicionales para deteccion
    always @(negedge CLK) begin
        if (distancia <= UMBRAL) begin           // umbral de deteccion
            if (debounce >= T_CONFIRMA) begin
                objeto <= 1'b1;
            end else debounce <= debounce + 27'd1;
        end else begin
            objeto   <= 1'b0;
            debounce <= 0;
        end
    end

endmodule
