#include <stdint.h>

#include "hash_map.h"
#include "stdbridge.h"
#include "logger.h"
#include "node.h"
#include "parser.h"
#include "logic.h"
#include "logic_generator.h"
#include "utils.h"
#include "techmap.h"
#include "dynmem.h"
#include "pdn.h"
#include "placer.h"
#include "router.h"
#include "streamout.h"
#include "config.h"

#ifdef VISUALIZE
#include <stdlib.h>
#endif

uint8_t shdl_begin(char* infile, char* design_name);

int main(int argc, char **argv) {
	log_reset_time();
	dynmem_reset();
	if(argc < 2) {
		LOG_ERROR("Missing input file");
		return 1;
	}
	
#ifdef VISUALIZE
	system("rm -rf renders/");
	system("mkdir renders/");
#endif

	return shdl_begin(argv[1], "design_trtl");
}

#ifdef VERILOG_DUMPS
void write_verilog_header(const char* module_name, LogicGenRet* conv_res, ftype* outfile, uint8_t regs) {
	b_fwrite((uint8_t *)"module ", 7, outfile);
	b_fwrite((uint8_t *)module_name, strlen_c(module_name), outfile);
	b_fwrite((uint8_t *)"(\n", 2, outfile);
	GroupedNode* iter = conv_res->signals_list->next_node;
	char str_buff[128];
	uint8_t first = 1;
	while(iter) {
		if((iter->is_input || iter->nodes[0]->type == LOGIC_OUTPUT) && !iter->is_reg) {
			if(!first) b_fwrite((uint8_t *)",\n", 2, outfile);
			first = 0;
			if(iter->is_input) b_fwrite((uint8_t *)"\tinput ", 7, outfile);
			else b_fwrite((uint8_t *)"\toutput ", 8, outfile);
			if(iter->num_bits != 1) sprintf(str_buff, "[%u:0] %s", iter->num_bits - 1, iter->signal_name);
			else sprintf(str_buff, "%s", iter->signal_name);
			b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		}
		iter = iter->next_node;
	}
	if(!first) b_fwrite((uint8_t *)"\n", 1, outfile);
	b_fwrite((uint8_t *)");\n\n", 4, outfile);
	if(regs) {
		iter = conv_res->reg_signals_list->next_node;
		while(iter) {
			if(iter->num_bits != 1) sprintf(str_buff, "reg [%u:0] %s;\n", iter->num_bits - 1, iter->signal_name);
			else sprintf(str_buff, "reg %s;\n", iter->signal_name);
			b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
			iter = iter->next_node;
		}
		b_fwrite((uint8_t *)"\n", 1, outfile);
	}
}

void write_node_name(LogicNode* node, ftype* outfile, char* str_buff) {
	if(node->printable_name) sprintf(str_buff, "gate_%s_%u", node->printable_name, node->bit_no);
	else sprintf(str_buff, "gate_zzz_%lx", (uint64_t)node);
	b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
}

void write_node_wires(LogicNode* node, ftype* outfile) {
	if(node->tag == 0x6968) return;
	node->tag = 0x6968;
	char str_buff[96];
	if(node->type == LOGIC_NOT || node->type == LOGIC_BUFF ||
		node->type == LOGIC_OR || node->type == LOGIC_NAND || node->type == LOGIC_XOR || node->type == LOGIC_AND
		|| node->type == LOGIC_CONST
		|| node->type == LOGIC_MUX
		|| node->type == LOGIC_INPUT) {
		b_fwrite((uint8_t *)"wire ", 5, outfile);
		write_node_name(node, outfile, str_buff);
		b_fwrite((uint8_t *)";\n", 2, outfile);
	}
	for(uint8_t i = 0; i < 3; i++) if(node->inputs[i]) write_node_wires(node->inputs[i], outfile);
}

void write_nodes(LogicNode* node, ftype* outfile) {
	if(node->tag == 0x6969) return;
	node->tag = 0x6969;
	char str_buff[96];
	if(node->type == LOGIC_NOT || node->type == LOGIC_BUFF ||
		node->type == LOGIC_OR || node->type == LOGIC_NAND || node->type == LOGIC_XOR || node->type == LOGIC_AND
		|| node->type == LOGIC_CONST
		|| node->type == LOGIC_MUX
		|| node->type == LOGIC_INPUT) {
		b_fwrite((uint8_t *)"assign ", 7, outfile);
		write_node_name(node, outfile, str_buff);
		b_fwrite((uint8_t *)" = ", 3, outfile);
	}
	LogicNode* in1 = node->inputs[0];
	LogicNode* in2 = node->inputs[1];
	LogicNode* in3 = node->inputs[2];
	if(node->type == LOGIC_NOT) {
		b_fwrite((uint8_t *)"!", 1, outfile);
		write_node_name(in1, outfile, str_buff);
		b_fwrite((uint8_t *)";\n", 2, outfile);
	}
	if(node->type == LOGIC_BUFF) {
		write_node_name(in1, outfile, str_buff);
		b_fwrite((uint8_t *)";\n", 2, outfile);
	}
	if(node->type == LOGIC_OR || node->type == LOGIC_NAND || node->type == LOGIC_XOR || node->type == LOGIC_AND) {
		if(node->type == LOGIC_NAND) b_fwrite((uint8_t *)"!(", 2, outfile);
		write_node_name(in1, outfile, str_buff);
		switch(node->type) {
			case LOGIC_OR:
			default:
				b_fwrite((uint8_t *)"|", 1, outfile);
				break;
			case LOGIC_AND:
			case LOGIC_NAND:
				b_fwrite((uint8_t *)"&", 1, outfile);
				break;
			case LOGIC_XOR:
				b_fwrite((uint8_t *)"^", 1, outfile);
				break;
		}
		write_node_name(in2, outfile, str_buff);
		if(node->type == LOGIC_NAND) b_fwrite((uint8_t *)");\n", 3, outfile);
		else b_fwrite((uint8_t *)";\n", 2, outfile);
	}
	if(node->type == LOGIC_CONST) {
		sprintf(str_buff, "1'b%u;\n", node->solver_inputs[0]);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
	}
	if(node->type == LOGIC_MUX) {
		write_node_name(in3, outfile, str_buff);
		b_fwrite((uint8_t *)" ? ", 3, outfile);
		write_node_name(in2, outfile, str_buff);
		b_fwrite((uint8_t *)" : ", 3, outfile);
		write_node_name(in1, outfile, str_buff);
		b_fwrite((uint8_t *)";\n", 2, outfile);
	}
	if(node->type == LOGIC_INPUT) {
		b_fwrite((uint8_t *)node->printable_name, strlen_c(node->printable_name), outfile);
		if(node->total_bits > 1) {
			sprintf(str_buff, "[%u];\n", node->bit_no);
			b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		}else b_fwrite((uint8_t *)";\n", 2, outfile);
	}
	if(node->type == LOGIC_OUTPUT) {

	}
	for(uint8_t i = 0; i < 3; i++) if(node->inputs[i]) write_nodes(node->inputs[i], outfile);
}

uint8_t gen_verilog_headers(const char* design_name, LogicGenRet* conv_res) {
	LOG_INFO("Generating verilog headers");
	ftype outfile = b_fopen("header.v", FILE_DIR_WRITE);
	if(outfile == FOPEN_BAD_RES) {
		LOG_ERROR("Could not open header.v for writing");
		return 1;
	}
	write_verilog_header(design_name, conv_res, &outfile, 1);
	b_fclose(&outfile);
	outfile = b_fopen("header.gl.v", FILE_DIR_WRITE);
	if(outfile == FOPEN_BAD_RES) {
		LOG_ERROR("Could not open header.gl.v for writing");
		return 1;
	}
	write_verilog_header(design_name, conv_res, &outfile, 0);
	b_fclose(&outfile);
	return 0;
}

uint8_t copy_verilog_header(ftype* outfile, uint8_t which) {
	const char* fname = which ? "header.v" : "header.gl.v";
	ftype infile = b_fopen(fname, FILE_DIR_READ);
	if(infile == FOPEN_BAD_RES) {
		LOG_ERROR("Could not open %s for reading", fname);
		return 1;
	}
	uint8_t buff[32];
	while(1) {
		uint32_t read = b_fread(buff, 32, &infile);
		if(read == 0) break;
		b_fwrite(buff, read, outfile);
		if(read != 32) break;
	}
	b_fclose(&infile);
	return 0;
}

uint8_t debug_dump_verilog(const char* design_name, LogicGenRet* conv_res) {
	LOG_INFO("Dumping to RTL Verilog");
	//Debug: dump as verilog
	ftype outfile = b_fopen("module.v", FILE_DIR_WRITE);
	if(outfile == FOPEN_BAD_RES) {
		LOG_ERROR("Could not open module.v for writing");
		return 1;
	}
	if(copy_verilog_header(&outfile, 1)) {
		b_fclose(&outfile);
		return 1;
	}
	for(uint8_t j = 0; j < 2; j++) {
		GroupedNode* iter = j == 0 ? conv_res->signals_list : conv_res->reg_signals_list;
		while(iter) {
			for(uint8_t i = 0; i < iter->num_bits; i++) write_node_wires(iter->nodes[i], &outfile);
			iter = iter->next_node;
		}
	}
	b_fwrite((uint8_t *)"\n", 1, &outfile);
	for(uint8_t j = 0; j < 2; j++) {
		GroupedNode* iter = j == 0 ? conv_res->signals_list : conv_res->reg_signals_list;
		while(iter) {
			for(uint8_t i = 0; i < iter->num_bits; i++) write_nodes(iter->nodes[i], &outfile);
			iter = iter->next_node;
		}
		b_fwrite((uint8_t *)"\n", 1, &outfile);
	}
	char str_buff[96];
	for(uint32_t i = 0; i < conv_res->num_outputs; i++) {
		LogicNode node = conv_res->output_nodes[i];
		b_fwrite((uint8_t *)"assign ", 7, &outfile);
		b_fwrite((uint8_t *)node.printable_name, strlen_c(node.printable_name), &outfile);
		GroupedNode* gn = (GroupedNode*)map_lookup(&(conv_res->l_bits_map), node.printable_name);
		if(gn->num_bits == 1) sprintf(str_buff, " = ");
		else sprintf(str_buff, "[%u] = ", node.bit_no);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), &outfile);
		write_node_name(node.inputs[0], &outfile, str_buff);
		b_fwrite((uint8_t *)";\n", 2, &outfile);
	}
	b_fwrite((uint8_t *)"\nalways @(posedge clk_n) begin\n", 31, &outfile);
	for(uint32_t i = 0; i < conv_res->num_regs; i++) {
		LogicNode node = conv_res->reg_output_nodes[i];
		b_fwrite((uint8_t *)"\t", 1, &outfile);
		b_fwrite((uint8_t *)node.printable_name, strlen_c(node.printable_name), &outfile);
		GroupedNode* gn = (GroupedNode*)map_lookup(&(conv_res->l_regs_map), node.printable_name);
		if(gn->num_bits == 1) sprintf(str_buff, " <= ");
		else sprintf(str_buff, "[%u] <= ", node.bit_no);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), &outfile);
		write_node_name(node.inputs[0], &outfile, str_buff);
		b_fwrite((uint8_t *)";\n", 2, &outfile);
		/*if(strcmp_c(node.printable_name, "mem_io") == 0 && node.bit_no == 31) {
			logic_node_print_wavedrom_string(&node);
		}*/
	}
	b_fwrite((uint8_t *)"end\n", 4, &outfile);
	b_fwrite((uint8_t *)"\nendmodule\n", 11, &outfile);
	b_fclose(&outfile);
	return 0;
}

void write_cell_wires(SCL* scl, CellMapping* mapping, ftype* outfile) {
	if(mapping->tag == 0x69696968) return;
	mapping->tag = 0x69696968;
	char str_buff[64];
	if(mapping->cell != scl->output_cell && mapping->cell != scl->diode_cell) {
		sprintf(str_buff, "wire cell_output_%lx;\n", (uint64_t)mapping);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
	}
	for(uint16_t i = 0; i < mapping->num_outputs; i++) {
		if(mapping->cell_outputs[i]->cell == scl->diode_cell) write_cell_wires(scl, mapping->cell_outputs[i], outfile);
	}
	for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
		if(mapping->cell_inputs[i]) write_cell_wires(scl, mapping->cell_inputs[i], outfile);
	}
}

void write_cells(SCL* scl, CellMapping* mapping, ftype* outfile) {
	//Debug: dump techmapped GL as Verilog
	if(mapping->tag == 0x69696969) return; //We’ve been here before
	mapping->tag = 0x69696969; //Mark as visited
	char str_buff[64];
	if(mapping->cell == scl->input_cell) {
		sprintf(str_buff, "assign cell_output_%lx = ", (uint64_t)mapping);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		if(mapping->total_bits > 1) sprintf(str_buff, "%s[%u];\n", mapping->printable_name, mapping->bit_no);
		else sprintf(str_buff, "%s;\n", mapping->printable_name);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
	}else if(mapping->cell == scl->output_cell) {
		b_fwrite((uint8_t *)"assign ", 7, outfile);
		if(mapping->total_bits != 1) sprintf(str_buff, "%s[%u] = ", mapping->printable_name, mapping->bit_no);
		else sprintf(str_buff, "%s = ", mapping->printable_name);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		sprintf(str_buff, "cell_output_%lx;\n", (uint64_t)(mapping->cell_inputs[0]));
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
	}else {
		uint8_t is_diode = mapping->cell == scl->diode_cell;
		sprintf(str_buff, "%s%u ", mapping->cell->name, mapping->cell->size_options[mapping->size_idx]);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		if(mapping->printable_name) {
			sprintf(str_buff, "cell_%s_%lx (\n", mapping->printable_name, (uint64_t)mapping);
		}else sprintf(str_buff, "cell_%lx (\n", (uint64_t)mapping);
		b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
			CellMapping* m = mapping->cell_inputs[i];
			if(m == NULL) continue;
			sprintf(str_buff, "\t.%s(cell_output_%lx)", t_get_cell_input_name(scl, mapping->cell, i), (uint64_t)m);
			b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
			if(is_diode) b_fwrite((uint8_t *)"\n", 1, outfile);
			else b_fwrite((uint8_t *)",\n", 2, outfile);
		}
		if(is_diode) {
			b_fwrite((uint8_t *)");\n\n", 4, outfile);
		}else {
			sprintf(str_buff, "\t.%s(cell_output_%lx)\n);\n\n", t_get_cell_output_name(scl, mapping->cell), (uint64_t)mapping);
			b_fwrite((uint8_t *)str_buff, strlen_c(str_buff), outfile);
		}
	}
	for(uint16_t i = 0; i < mapping->num_outputs; i++) {
		if(mapping->cell_outputs[i]->cell == scl->diode_cell) write_cells(scl, mapping->cell_outputs[i], outfile);
	}
	for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
		if(mapping->cell_inputs[i]) write_cells(scl, mapping->cell_inputs[i], outfile);
	}
}

uint8_t debug_dump_gl(SCL* scl, const char* design_name, NetlistEntry* circuit_outputs, CellMapping* placements) {
	LOG_INFO("Dumping to GL Verilog");
	//Debug: dump techmapped GL as Verilog
	ftype outfile = b_fopen("module.gl.v", FILE_DIR_WRITE);
	if(outfile == FOPEN_BAD_RES) {
		LOG_ERROR("Could not open module.gl.v for writing");
		return 1;
	}
	if(copy_verilog_header(&outfile, 0)) {
		b_fclose(&outfile);
		return 1;
	}
	//Clear tags left by a previous dump, so each call starts fresh
	CellMapping* iter = placements;
	while(iter) {
		if(iter->tag == 0x69696968 || iter->tag == 0x69696969) iter->tag = 0;
		iter = iter->next_node;
	}
	//Declare wires first, over the same roots write_cells will walk
	NetlistEntry* out_iter = circuit_outputs;
	while(out_iter) {
		write_cell_wires(scl, out_iter->value, &outfile);
		out_iter = out_iter->next_node;
	}
	iter = placements;
	while(iter) {
		if(!t_is_cell_connectionless(scl, iter->cell)) write_cell_wires(scl, iter, &outfile);
		iter = iter->next_node;
	}
	b_fwrite((uint8_t *)"\n", 1, &outfile);
	while(circuit_outputs) {
		write_cells(scl, circuit_outputs->value, &outfile);
		circuit_outputs = circuit_outputs->next_node;
	}
	iter = placements;
	while(iter) {
		if(!t_is_cell_connectionless(scl, iter->cell)) {
			write_cells(scl, iter, &outfile);
		}
		iter = iter->next_node;
	}
	b_fwrite((uint8_t *)"\nendmodule\n", 11, &outfile);
	b_fclose(&outfile);
	return 0;
}
#endif

uint8_t techmap_all(GroupedNode* signal_list, SCL* scl) {
	while(signal_list) {
		for(uint8_t i = 0; i < signal_list->num_bits; i++) {
			uint8_t ret = t_techmap_node(scl, signal_list->nodes[i], signal_list->is_reg);
			if(ret) return ret;
		}
		signal_list = signal_list->next_node;
	}
	return 0;
}

uint8_t connect_all_mappings(GroupedNode* signal_list, SCL* scl) {
	while(signal_list) {
		for(uint8_t i = 0; i < signal_list->num_bits; i++) {
			uint8_t ret = t_connect_cell_mappings(scl, signal_list->nodes[i]);
			if(ret) return ret;
		}
		signal_list = signal_list->next_node;
	}
	return 0;
}

uint8_t allocate_all_outputs(GroupedNode* signal_list) {
	while(signal_list) {
		for(uint8_t i = 0; i < signal_list->num_bits; i++) {
			if(signal_list->nodes[i]->mapping == NULL) continue;
			uint8_t ret = t_create_output_lists(signal_list->nodes[i]->mapping);
			if(ret) return ret;
		}
		signal_list = signal_list->next_node;
	}
	return 0;
}

uint8_t remove_all_dangling_nodes(GroupedNode* signal_list) {
	while(signal_list) {
		for(uint8_t i = 0; i < signal_list->num_bits; i++) {
			lg_remove_dangling_nodes(signal_list->nodes[i]);
		}
		signal_list = signal_list->next_node;
	}
	return 0;
}

uint8_t generate_all_fanout_buffers(SCL* scl, GroupedNode* signal_list, LogicNode* c1, LogicNode* c2, uint32_t* count) {
	LogicNode* clocks[2];
	clocks[0] = c1;
	clocks[1] = c2;
	while(signal_list) {
		for(uint8_t i = 0; i < signal_list->num_bits; i++) {
			if(signal_list->nodes[i]->mapping == NULL) continue;
			uint8_t ret = t_fanout_buffers(scl, signal_list->nodes[i]->mapping, clocks, 2, count);
			if(ret) return ret;
		}
		signal_list = signal_list->next_node;
	}
	return 0;
}

uint64_t count_wires_and_cells(CellMapping* m, uint64_t* total_cell_count, IntHashMap* cell_counts) {
	if(m->tag == 0xBEEF0F0F) return 0;
	m->tag = 0xBEEF0F0F;
	m->cell->tag++;
	(*total_cell_count)++;
	uint64_t count = 0;
	char name_buff[64];
	sprintf(name_buff, "%s%u", m->cell->name, m->cell->size_options[m->size_idx]);
	if(map_contains(cell_counts, name_buff, &count)) {
		map_set(cell_counts, name_buff, count + 1);
	}else map_insert(cell_counts, name_buff, 1);
	count = 0;
	for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
		if(m->cell_inputs[i] == NULL) continue;
		count++;
		count += count_wires_and_cells(m->cell_inputs[i], total_cell_count, cell_counts);
	}
	return count;
}

void print_cell_statistics(StandardCell* cell, IntHashMap* cell_counts) {
	uint64_t count;
	char name_buff[64];
	while(cell) {
		for(uint8_t i = 0; i < 4; i++) {
			if(cell->size_options[i] == 0) continue;
			sprintf(name_buff, "%s%u", cell->name, cell->size_options[i]);
			if(map_contains(cell_counts, name_buff, &count)) {
				log_info_line_start();
				printf("\t\t%s\t", name_buff);
				if(strlen_c(name_buff) < 32) printf("\t");
				printf("%lu", count);
				log_line_end();
			}
		}
		cell = cell->next_node;
	}
}

uint8_t shdl_begin(char* infile, char* design_name) {
	//verbose_logging = 0;
	LOG_INFO("SHDL Start");
	LOG_INFO("Design Entity \"%s\" from file \"%s\"", design_name, infile);
	uint8_t ret = 1;
	uint32_t last_line;
	Node* pgm_comb;
	Node* pgm_seq;
	char* cn1 = NULL;
	char* cn2 = NULL;
	uint8_t res = t_parse(infile, &last_line, &pgm_comb, &pgm_seq, &cn1, &cn2);
	if(res) {
		log_error_line_start();
		t_prerror(res);
		log_line_end();
		return 1;
	}
	if(cn1 == NULL || cn2 == NULL) {
		LOG_ERROR("Missing clock signal(s)");
		free_pgms(pgm_comb, pgm_seq);
		return 1;
	}
	LogicGenRet* conv_res = NULL;
	res = logic_node_from_ast(pgm_comb, pgm_seq, &conv_res);
	if(res) {
		lg_free_ret(conv_res);
		free_pgms(pgm_comb, pgm_seq);
		return 1;
	}
	lg_nand_transform(conv_res->signals_list, 0);
	lg_nand_transform(conv_res->reg_signals_list, 1);
	remove_all_dangling_nodes(conv_res->signals_list);
#ifdef VERILOG_DUMPS
	res = gen_verilog_headers(design_name, conv_res);
	if(res) {
		lg_free_ret(conv_res);
		free_pgms(pgm_comb, pgm_seq);
		return 1;
	}
	res = debug_dump_verilog(design_name, conv_res);
	if(res) {
		lg_free_ret(conv_res);
		free_pgms(pgm_comb, pgm_seq);
		return 1;
	}
#endif

	dynmem_stat();
	dynmem_mark();
	SCL* scl = NULL;
	res = t_load_cell_def("cells.txt", &scl);
	if(res) {
		lg_free_ret(conv_res);
		free_pgms(pgm_comb, pgm_seq);
		return 1;
	}

	LogicNode* clock_1_node = NULL;
	LogicNode* clock_2_node = NULL;
	for(uint32_t i = 0; i < conv_res->num_inputs; i++) {
		LogicNode* l = conv_res->input_nodes + i;
		if(strcmp_c(l->printable_name, cn1) == 0) {
			clock_1_node = l;
		}
		if(strcmp_c(l->printable_name, cn2) == 0) {
			clock_2_node = l;
		}
	}
	if(clock_1_node == NULL || clock_2_node == NULL) {
		LOG_ERROR("Corresponding inputs for specified clock signals are missing");
		goto late_err_ret;
	}

	LOG_INFO("Techmap pass");
	res = techmap_all(conv_res->signals_list, scl);
	if(res) goto late_err_ret;
	LOG_DEBUG("Techmap reg signals");
	res = techmap_all(conv_res->reg_signals_list, scl);
	if(res) goto late_err_ret;
	LOG_INFO("Connect pass");
	res = connect_all_mappings(conv_res->signals_list, scl);
	if(res) goto late_err_ret;
	LOG_DEBUG("Connect reg signals");
	res = connect_all_mappings(conv_res->reg_signals_list, scl);
	if(res) goto late_err_ret;
	if(clock_1_node->mapping == NULL || clock_2_node->mapping == NULL) {
		LOG_ERROR("Clock nodes have no mappings. What?");
		goto late_err_ret;
	}
	LOG_INFO("Clocks pass");
	for(uint32_t i = 0; i < conv_res->num_regs; i++) {
		LogicNode l = conv_res->reg_output_nodes[i];
		l.mapping->cell_inputs[1] = clock_1_node->mapping;
		l.mapping->cell_inputs[2] = clock_2_node->mapping;
		if(l.mapping->cell_inputs[0] != clock_1_node->mapping) clock_1_node->mapping->num_outputs++;
		if(l.mapping->cell_inputs[0] != clock_2_node->mapping && clock_1_node->mapping != clock_2_node->mapping) clock_2_node->mapping->num_outputs++;
	}
	LOG_INFO("Link pass");
	res = allocate_all_outputs(conv_res->signals_list);
	if(res) goto late_err_ret;
	LOG_DEBUG("Link reg cell outputs");
	res = allocate_all_outputs(conv_res->reg_signals_list);
	if(res) goto late_err_ret;
	LOG_INFO("Fanout buffer pass");
	uint32_t fanout_buff_count = 0;
	res = generate_all_fanout_buffers(scl, conv_res->signals_list, clock_1_node, clock_2_node, &fanout_buff_count);
	if(res) goto late_err_ret;
	LOG_DEBUG("Reg fanout buffer pass");
	res = generate_all_fanout_buffers(scl, conv_res->reg_signals_list, clock_1_node, clock_2_node, &fanout_buff_count);
	if(res) goto late_err_ret;
	LOG_INFO("Inserted %u fanout buffers", fanout_buff_count);
	LOG_INFO("Regs pass");
	{
		GroupedNode* iter = conv_res->signals_list;
		while(iter) {
			if(iter->is_reg && iter->is_input) {
				for(uint32_t j = 0; j < iter->num_bits; j++) {
					LogicNode* found = NULL;
					for(uint32_t i = 0; i < conv_res->num_regs; i++) {
						LogicNode* l = conv_res->reg_output_nodes + i;
						if(l->bit_no == j && strcmp_c(l->printable_name, iter->signal_name) == 0) {
							found = l;
							break;
						}
					}
					if(found == NULL) {
						LOG_ERROR("Missing register output node for \"%s\" bit %u", iter->signal_name ? iter->signal_name : "(null)", j);
						goto late_err_ret;
					}
					CellMapping* m = iter->nodes[j]->mapping;
					found->mapping->num_outputs = m->num_outputs;
					found->mapping->cell_outputs = m->cell_outputs;
					for(uint32_t i = 0; i < m->num_outputs; i++) {
						CellMapping* m2 = m->cell_outputs[i];
						uint8_t k;
						for(k = 0; k < CELL_MAX_INPUTS; k++) {
							if(m2->cell_inputs[k] == m) {
								m2->cell_inputs[k] = found->mapping;
							}
						}
					}
					free_c(m);
					iter->nodes[j]->mapping = NULL;
				}
			}
			iter = iter->next_node;
		}
	}
	LOG_DEBUG("Building signal lists");
	NetlistEntry* circuit_inputs = NULL;
	NetlistEntry* circuit_outputs = NULL;
	for(uint8_t j = 0; j < 2; j++) {
		uint32_t end = j == 0 ? conv_res->num_inputs : conv_res->num_outputs;
		NetlistEntry* list_head = NULL;
		NetlistEntry* targ = NULL;
		for(uint32_t i = 0; i < end; i++) {
			if(j == 0 && conv_res->input_nodes[i].mapping == NULL) continue; //Remember: the virtual register "inputs" were un-mapped
			NetlistEntry* new_entry = (NetlistEntry*)malloc_c(sizeof(NetlistEntry));
			new_entry->prev_node = NULL;
			new_entry->next_node = NULL;
			new_entry->value = j == 0 ? conv_res->input_nodes[i].mapping : conv_res->output_nodes[i].mapping;
			if(targ == NULL) targ = list_head = new_entry;
			else {
				new_entry->prev_node = targ;
				targ->next_node = new_entry;
				targ = new_entry;
			}
		}
		if(j == 0) circuit_inputs = list_head;
		else circuit_outputs = list_head;
	}
	LOG_INFO("I/O buffer insertion");
	NetlistEntry* iter = circuit_inputs;
	while(iter) {
		CellMapping* input = iter->value;
		if(input->num_outputs != 0 && input != clock_1_node->mapping && input != clock_2_node->mapping) {
			CellMapping* buffer = (CellMapping*)malloc_c(sizeof(CellMapping));
			memset_c((char*)buffer, 0, sizeof(CellMapping));
			buffer->cell = scl->buffer_cell;
			if(scl->buffer_cell->size_options[1]) buffer->size_idx++;
			buffer->num_outputs = input->num_outputs;
			buffer->cell_outputs = input->cell_outputs;
			buffer->cell_inputs[0] = input;
			for(uint32_t j = 0; j < input->num_outputs; j++) {
				CellMapping* input_dest = input->cell_outputs[j];
				for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) if(input_dest->cell_inputs[i] == input) {
					input_dest->cell_inputs[i] = buffer;
				}
			}
			input->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
			input->num_outputs = 1;
			input->cell_outputs[0] = buffer;
		}
		iter = iter->next_node;
	}
	iter = circuit_outputs;
	while(iter) {
		CellMapping* output = iter->value;
		CellMapping* output_source = output->cell_inputs[0];
		CellMapping* buffer = (CellMapping*)malloc_c(sizeof(CellMapping));
		memset_c((char*)buffer, 0, sizeof(CellMapping));
		buffer->cell = scl->buffer_cell;
		for(uint8_t i = 1; i < 3; i++) if(scl->buffer_cell->size_options[i]) buffer->size_idx++;
		buffer->num_outputs = 1;
		buffer->cell_outputs = (CellMapping**)malloc_c(sizeof(CellMapping*));
		buffer->cell_outputs[0] = output;
		buffer->cell_inputs[0] = output_source;
		for(uint32_t i = 0; i < output_source->num_outputs; i++) if(output_source->cell_outputs[i] == output) {
			output_source->cell_outputs[i] = buffer;
			break;
		}
		iter = iter->next_node;
		output->cell_inputs[0] = buffer;
	}
	CellMapping* clock_1_mapping = clock_1_node->mapping;
	CellMapping* clock_2_mapping = clock_2_node->mapping;
	LOG_INFO("Freeing memory");
	lg_free_ret(conv_res);
	free_pgms(pgm_comb, pgm_seq);
	dynmem_clean();
	clock_1_node = NULL;
	clock_2_node = NULL;
	{
		LOG_INFO(" ");
		LOG_INFO("Printing statistics.");
		LOG_INFO(" ");
		LOG_INFO("=== %s ===", design_name);
		LOG_INFO(" ");
		uint64_t total_wires = 0;
		uint64_t total_port_bits = 0;
		uint64_t total_cells = 0;
		IntHashMap cell_counts;
		cell_counts.capacity = scl->num_cells + 8;
		map_allocate(&cell_counts);
		iter = circuit_outputs;
		while(iter) {
			total_wires += count_wires_and_cells(iter->value, &total_cells, &cell_counts);
			total_port_bits++;
			iter = iter->next_node;
		}
		LOG_INFO("\tNumber of wires:\t\t%lu", total_wires);
		iter = circuit_inputs;
		while(iter) {
			total_port_bits++;
			iter = iter->next_node;
		}
		LOG_INFO("\tNumber of port bits:\t\t%lu", total_port_bits);
		LOG_INFO("\tNumber of cells:\t\t%lu", total_cells);
		print_cell_statistics(scl->cells, &cell_counts);
		print_cell_statistics(scl->xor_cell, &cell_counts);
		print_cell_statistics(scl->mux_cell, &cell_counts);
		print_cell_statistics(scl->const_one_cell, &cell_counts);
		print_cell_statistics(scl->const_zero_cell, &cell_counts);
		print_cell_statistics(scl->buffer_cell, &cell_counts);
		print_cell_statistics(scl->diode_cell, &cell_counts);
		print_cell_statistics(scl->dff_cell, &cell_counts);
		map_free(&cell_counts);
		LOG_INFO(" ");
	}
	char fn_buff[64];
	uint32_t strl;
	PDN pdn = {.num_stripes = 0, .stripes = NULL};
	CellMapping* placements = NULL;
#ifdef VERILOG_DUMPS
	res = debug_dump_gl(scl, design_name, circuit_outputs, placements);
	if(res) {
		goto flow_err_ret;
	}
#endif
	res = pdn_gen(scl, core_area, pdn_margin, pdn_spacing, pdn_width, &pdn);
	if(res) {
		goto flow_err_ret;
	}
	CellMapping* clock_mappings[2];
	clock_mappings[0] = clock_1_mapping;
	clock_mappings[1] = clock_2_mapping;

	dynmem_stat();
	res = place(scl, &pdn, core_area, resizer_threshold, fanout_weight, diode_threshold, tap_spacing, placer_effort_pct, placer_inv_temp_decay_rate, circuit_inputs, circuit_outputs, clock_mappings, 2, &placements, placer_seed);
	if(res) {
		placements = NULL;
		goto flow_err_ret;
	}
#ifdef VERILOG_DUMPS
	res = debug_dump_gl(scl, design_name, circuit_outputs, placements);
	if(res) {
		goto flow_err_ret;
	}
#endif
	dynmem_stat();
	res = route(placements, scl, core_area, opts.num_layers, against_dir_penalty, via_penalty, pin_penalty, against_target_penalty, min_via_spacing, ugly_routing, &pdn);
	if(res) {
		goto flow_err_ret;
	}
	memset_c(fn_buff, 0, 64);
	strl = strlen_c(design_name);
	if(strl > 58) strl = 58;
	memcpy_c(fn_buff, design_name, strl);
	memcpy_c(fn_buff + strl, ".mag", 4);
	fn_buff[strl + 4] = 0;
	for(uint32_t i = 0; i < strl; i++) if(fn_buff[i] == '/') fn_buff[i] = '_';
	{
		char strbuff[512];
		sprintf(strbuff, "string parameters width %u height %u pdn_margin %u pdn_spacing %u pdn_width %u resizer_threshold %u fanout_weight %u diode_threshold %u tap_spacing %u placer_effort_pct %u placer_inv_temp_decay_rate %u placer_seed %lu against_dir_penalty %u against_target_penalty %u via_penalty %u pin_penalty %u min_via_spacing %u ugly_routing %u\n", core_area.width, core_area.height, pdn_margin, pdn_spacing, pdn_width, resizer_threshold, fanout_weight, diode_threshold, tap_spacing, placer_effort_pct, placer_inv_temp_decay_rate, placer_seed, against_dir_penalty, against_target_penalty, via_penalty, pin_penalty, min_via_spacing, !!ugly_routing);
		res = streamout(placements, scl, core_area, &pdn, opts, fn_buff, strbuff);
	}
	if(res) {
		goto flow_err_ret;
	}
	dynmem_stat();
	LOG_INFO("Flow complete");
	ret = 0;
	goto flow_err_ret;
late_err_ret:
	lg_free_ret(conv_res);
	free_pgms(pgm_comb, pgm_seq);
	t_free_scl(scl);
	return ret;
flow_err_ret:
	b_flush();
	CellMapping* iter_m = placements;
	while(iter_m) {
		CellMapping* temp = iter_m->next_node;
		for(uint8_t i = 0; i < CELL_MAX_INPUTS; i++) {
			if(iter_m->routings[i] == NULL) continue;
			if(iter_m->routings[i]->steps) free_c(iter_m->routings[i]->steps);
			free_c(iter_m->routings[i]);
		}
		free_c(iter_m);
		iter_m = temp;
	}
	if(pdn.stripes) free_c(pdn.stripes);
	t_free_scl(scl);
	return ret;
}
