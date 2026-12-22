// Streaming parser: one 64-bit word per cycle in, one record per message out.
//
// Message layout: include/msg.hpp. Expected output: model/golden.hpp.
//
// - A message is 3 accepted words. A word is accepted on a clock edge where
//   in_valid is high; when it is low the parser holds its state.
// - The first byte on the wire is in_data[63:56].
// - out_valid is high for one cycle per message, valid or rejected, starting
//   at the edge that accepts the message's last word.
// - Fields the message does not have are zero. On a reject, every field
//   except out_status is zero.
// - Status priority: bad type, then bad side, then non-zero padding.

module parser (
    input  logic        clk,
    input  logic        rst,          // synchronous, active high

    input  logic        in_valid,
    input  logic [63:0] in_data,

    output logic        out_valid,
    output logic [1:0]  out_status,   // 0 Ok, 1 BadType, 2 BadSide, 3 NonZeroPad
    output logic [7:0]  out_type,
    output logic [31:0] out_order_id,
    output logic [7:0]  out_side,
    output logic [31:0] out_price,
    output logic [31:0] out_qty,
    output logic [63:0] out_symbol    // first character in [63:56]
);

    // TODO: parser logic

endmodule
