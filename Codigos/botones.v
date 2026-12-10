module botones #(
    parameter [19:0] T_DEB = 20'd1000000   // 20 ms a 50 MHz (FCLK_CLK0)
)(
    input CLK, //50 MHz
    input [2:0] btns,
    output reg [2:0] filtrado
);

    reg [19:0] ctn1;
    reg [19:0] ctn2;
    reg [19:0] ctn3;

    // Sincronizador: los botones vienen de afuera, sin relación con el reloj
    reg [2:0] btns_m;
    reg [2:0] btns_s;

    initial begin
        ctn1 = 20'd0;
        ctn2 = 20'd0;
        ctn3 = 20'd0;
        filtrado = 3'b000;
        btns_m = 3'b000;
        btns_s = 3'b000;
    end

    always @(posedge CLK) begin
        btns_m <= btns;
        btns_s <= btns_m;
    end
    
    always @(posedge CLK) begin
        if (ctn1 > 20'd0 && !filtrado[0]) begin
            if (ctn1 > T_DEB && btns_s[0]) filtrado[0] <= 1'b1;
            else ctn1 <= ctn1 + 20'd1;
        end else if (filtrado[0]) begin
            if (!btns_s[0]) begin
                if (ctn1 == 20'd0) filtrado[0] <= 1'b0;
                else ctn1 <= ctn1 - 20'd1;
            end else ctn1 <= T_DEB + 20'd1;
        end
        else if (btns_s[0]) ctn1 <= 20'd1;

        if (ctn2 > 20'd0 && !filtrado[1]) begin
            if (ctn2 > T_DEB && btns_s[1]) filtrado[1] <= 1'b1;
            else ctn2 <= ctn2 + 20'd1;
        end else if (filtrado[1]) begin
            if (!btns_s[1]) begin
                if (ctn2 == 20'd0) filtrado[1] <= 1'b0;
                else ctn2 <= ctn2 - 20'd1;
            end else ctn2 <= T_DEB + 20'd1;
        end
        else if (btns_s[1]) ctn2 <= 20'd1;
        
        if (ctn3 > 20'd0 && !filtrado[2]) begin
            if (ctn3 > T_DEB && btns_s[2]) filtrado[2] <= 1'b1;
            else ctn3 <= ctn3 + 20'd1;
        end else if (filtrado[2]) begin
            if (!btns_s[2]) begin
                if (ctn3 == 20'd0) filtrado[2] <= 1'b0;
                else ctn3 <= ctn3 - 20'd1;
            end else ctn3 <= T_DEB + 20'd1;
        end
        else if (btns_s[2]) ctn3 <= 20'd1;
    end

endmodule
