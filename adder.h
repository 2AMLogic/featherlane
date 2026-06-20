#ifndef ADDER_H_
#define ADDER_H_

void koggestone_1bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone_2bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone_4bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone_8bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone_16bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone_32bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone_64bit(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* cin, LogicNode** cout);
void koggestone(LogicNode** inputs_a, LogicNode** inputs_b, LogicNode** outputs, LogicNode* carry_in, uint8_t word_len);

#endif
