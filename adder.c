#include <stdint.h>

#include "logger.h"
#include "dynmem.h"
#include "node.h"
#include "logic.h"
#include "utils.h"

LogicNode* adder_and_gate(LogicNode* a, LogicNode* b) {
    LogicNode* gate = logic_node_new(LOGIC_AND);
    logic_node_add_output(a, gate, 0);
    logic_node_add_output(b, gate, 1);
    return gate;
}

LogicNode* adder_or_gate(LogicNode* a, LogicNode* b) {
    LogicNode* gate = logic_node_new(LOGIC_OR);
    logic_node_add_output(a, gate, 0);
    logic_node_add_output(b, gate, 1);
    return gate;
}

LogicNode* adder_xor_gate(LogicNode* a, LogicNode* b) {
    LogicNode* gate = logic_node_new(LOGIC_XOR);
    logic_node_add_output(a, gate, 0);
    logic_node_add_output(b, gate, 1);
    return gate;
}

void koggestone_1bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* p00 = adder_xor_gate(inputs_a[0], inputs_b[0]);
    outputs[0] = adder_xor_gate(p00, cin);
    if(cout) {
        LogicNode* g0a = adder_and_gate(inputs_a[0], cin);
        LogicNode* g0b = adder_and_gate(inputs_b[0], cin);
        LogicNode* g0c = adder_and_gate(inputs_b[0], inputs_a[0]);
        *cout = adder_or_gate(adder_or_gate(g0a, g0b), g0c);
    }
}

void koggestone_2bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* g0a = adder_and_gate(inputs_a[0], cin);
    LogicNode* g0b = adder_and_gate(inputs_b[0], cin);
    LogicNode* g0c = adder_and_gate(inputs_b[0], inputs_a[0]);

    LogicNode* p00 = adder_xor_gate(inputs_a[0], inputs_b[0]);
    LogicNode* g00 = adder_or_gate(adder_or_gate(g0a, g0b), g0c);
    LogicNode* p01 = adder_xor_gate(inputs_a[1], inputs_b[1]);

    outputs[0] = adder_xor_gate(p00, cin);
    outputs[1] = adder_xor_gate(p01, g00);
    if(cout) {
        LogicNode* g01 = adder_and_gate(inputs_a[1], inputs_b[1]);
        *cout = adder_or_gate(g01, adder_and_gate(p01, g00));
    }
}

void koggestone_4bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* g0a = adder_and_gate(inputs_a[0], cin);
    LogicNode* g0b = adder_and_gate(inputs_b[0], cin);
    LogicNode* g0c = adder_and_gate(inputs_b[0], inputs_a[0]);

    LogicNode* p00 = adder_xor_gate(inputs_a[0], inputs_b[0]);
    LogicNode* g00 = adder_or_gate(adder_or_gate(g0a, g0b), g0c);
    LogicNode* p01 = adder_xor_gate(inputs_a[1], inputs_b[1]);
    LogicNode* g01 = adder_and_gate(inputs_a[1], inputs_b[1]);
    LogicNode* p02 = adder_xor_gate(inputs_a[2], inputs_b[2]);
    LogicNode* g02 = adder_and_gate(inputs_a[2], inputs_b[2]);
    LogicNode* p03 = adder_xor_gate(inputs_a[3], inputs_b[3]);

    LogicNode* g10 = g00;
    LogicNode* g11 = adder_or_gate(g01, adder_and_gate(p01, g00));
    LogicNode* p12 = adder_and_gate(p02, p01);
    LogicNode* g12 = adder_or_gate(g02, adder_and_gate(p02, g01));

    LogicNode* g20 = g10;
    LogicNode* g21 = g11;
    LogicNode* g22 = adder_or_gate(g12, adder_and_gate(p12, g00));

    outputs[0] = adder_xor_gate(p00, cin);
    outputs[1] = adder_xor_gate(p01, g20);
    outputs[2] = adder_xor_gate(p02, g21);
    outputs[3] = adder_xor_gate(p03, g22);
    if(cout) {
        LogicNode* g03 = adder_and_gate(inputs_a[3], inputs_b[3]);
        LogicNode* p13 = adder_and_gate(p03, p02);
        LogicNode* g13 = adder_or_gate(g03, adder_and_gate(p03, g02));
        LogicNode* g23 = adder_or_gate(g13, adder_and_gate(p13, g11));
        *cout = g23;
    }
}

void koggestone_8bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* g0a = adder_and_gate(inputs_a[0], cin);
    LogicNode* g0b = adder_and_gate(inputs_b[0], cin);
    LogicNode* g0c = adder_and_gate(inputs_b[0], inputs_a[0]);

    LogicNode* p00 = adder_xor_gate(inputs_a[0], inputs_b[0]);
    LogicNode* g00 = adder_or_gate(adder_or_gate(g0a, g0b), g0c);
    LogicNode* p01 = adder_xor_gate(inputs_a[1], inputs_b[1]);
    LogicNode* g01 = adder_and_gate(inputs_a[1], inputs_b[1]);
    LogicNode* p02 = adder_xor_gate(inputs_a[2], inputs_b[2]);
    LogicNode* g02 = adder_and_gate(inputs_a[2], inputs_b[2]);
    LogicNode* p03 = adder_xor_gate(inputs_a[3], inputs_b[3]);
    LogicNode* g03 = adder_and_gate(inputs_a[3], inputs_b[3]);
    LogicNode* p04 = adder_xor_gate(inputs_a[4], inputs_b[4]);
    LogicNode* g04 = adder_and_gate(inputs_a[4], inputs_b[4]);
    LogicNode* p05 = adder_xor_gate(inputs_a[5], inputs_b[5]);
    LogicNode* g05 = adder_and_gate(inputs_a[5], inputs_b[5]);
    LogicNode* p06 = adder_xor_gate(inputs_a[6], inputs_b[6]);
    LogicNode* g06 = adder_and_gate(inputs_a[6], inputs_b[6]);
    LogicNode* p07 = adder_xor_gate(inputs_a[7], inputs_b[7]);
    
    LogicNode* g10 = g00;
    LogicNode* g11 = adder_or_gate(g01, adder_and_gate(p01, g00));
    LogicNode* p12 = adder_and_gate(p02, p01);
    LogicNode* g12 = adder_or_gate(g02, adder_and_gate(p02, g01));
    LogicNode* p13 = adder_and_gate(p03, p02);
    LogicNode* g13 = adder_or_gate(g03, adder_and_gate(p03, g02));
    LogicNode* p14 = adder_and_gate(p04, p03);
    LogicNode* g14 = adder_or_gate(g04, adder_and_gate(p04, g03));
    LogicNode* p15 = adder_and_gate(p05, p04);
    LogicNode* g15 = adder_or_gate(g05, adder_and_gate(p05, g04));
    LogicNode* p16 = adder_and_gate(p06, p05);
    LogicNode* g16 = adder_or_gate(g06, adder_and_gate(p06, g05));

    LogicNode* g20 = g10;
    LogicNode* g21 = g11;
    LogicNode* g22 = adder_or_gate(g12, adder_and_gate(p12, g10));
    LogicNode* g23 = adder_or_gate(g13, adder_and_gate(p13, g11));
    LogicNode* p24 = adder_and_gate(p14, p12);
    LogicNode* g24 = adder_or_gate(g14, adder_and_gate(p14, g12));
    LogicNode* p25 = adder_and_gate(p15, p13);
    LogicNode* g25 = adder_or_gate(g15, adder_and_gate(p15, g13));
    LogicNode* p26 = adder_and_gate(p16, p14);
    LogicNode* g26 = adder_or_gate(g16, adder_and_gate(p16, g14));

    LogicNode* g30 = g20;
    LogicNode* g31 = g21;
    LogicNode* g32 = g22;
    LogicNode* g33 = g23;
    LogicNode* g34 = adder_or_gate(g24, adder_and_gate(p24, g20));
    LogicNode* g35 = adder_or_gate(g25, adder_and_gate(p25, g21));
    LogicNode* g36 = adder_or_gate(g26, adder_and_gate(p26, g22));

    outputs[0] = adder_xor_gate(p00, cin);
    outputs[1] = adder_xor_gate(p01, g30);
    outputs[2] = adder_xor_gate(p02, g31);
    outputs[3] = adder_xor_gate(p03, g32);
    outputs[4] = adder_xor_gate(p04, g33);
    outputs[5] = adder_xor_gate(p05, g34);
    outputs[6] = adder_xor_gate(p06, g35);
    outputs[7] = adder_xor_gate(p07, g36);
    if(cout) {
        LogicNode* g07 = adder_and_gate(inputs_a[7], inputs_b[7]);
        LogicNode* p17 = adder_and_gate(p07, p06);
        LogicNode* g17 = adder_or_gate(g07, adder_and_gate(p07, g06));
        LogicNode* p27 = adder_and_gate(p17, p15);
        LogicNode* g27 = adder_or_gate(g17, adder_and_gate(p17, g15));
        LogicNode* g37 = adder_or_gate(g27, adder_and_gate(p27, g23));
        *cout = g37;
    }
}

void koggestone_16bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* carry;
    koggestone_8bit(inputs_a, inputs_b, outputs, cin, &carry);
    koggestone_8bit(inputs_a + 8, inputs_b + 8, outputs + 8, carry, cout);
}

void koggestone_32bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* carry;
    koggestone_16bit(inputs_a, inputs_b, outputs, cin, &carry);
    koggestone_16bit(inputs_a + 16, inputs_b + 16, outputs + 16, carry, cout);
}

void koggestone_64bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout) {
    LogicNode* carry;
    koggestone_32bit(inputs_a, inputs_b, outputs, cin, &carry);
    koggestone_32bit(inputs_a + 32, inputs_b + 32, outputs + 32, carry, cout);
}

void koggestone(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* carry_in, uint8_t word_len) {
    if(word_len == 64) {
        LogicNode* carry = logic_node_new(LOGIC_CONST);
        koggestone_64bit(inputs_a, inputs_b, outputs, carry, NULL);
        return;
    }
    uint8_t bits_used = 0;
    LogicNode* carry = carry_in;
    if((word_len & 32) != 0) {
        word_len &= ~32;
        koggestone_32bit(inputs_a + bits_used, inputs_b + bits_used, outputs + bits_used, carry, word_len ? &carry : NULL);
        bits_used += 32;
    }
    if((word_len & 16) != 0) {
        word_len &= ~16;
        koggestone_16bit(inputs_a + bits_used, inputs_b + bits_used, outputs + bits_used, carry, word_len ? &carry : NULL);
        bits_used += 16;
    }
    if((word_len & 8) != 0) {
        word_len &= ~8;
        koggestone_8bit(inputs_a + bits_used, inputs_b + bits_used, outputs + bits_used, carry, word_len ? &carry : NULL);
        bits_used += 8;
    }
    if((word_len & 4) != 0) {
        word_len &= ~4;
        koggestone_4bit(inputs_a + bits_used, inputs_b + bits_used, outputs + bits_used, carry, word_len ? &carry : NULL);
        bits_used += 4;
    }
    if((word_len & 2) != 0) {
        word_len &= ~2;
        koggestone_2bit(inputs_a + bits_used, inputs_b + bits_used, outputs + bits_used, carry, word_len ? &carry : NULL);
        bits_used += 2;
    }
    if((word_len & 1) != 0) {
        word_len &= ~1;
        koggestone_1bit(inputs_a + bits_used, inputs_b + bits_used, outputs + bits_used, carry, NULL);
        bits_used += 1;
    }
}
