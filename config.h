#ifndef CONFIG_H_
#define CONFIG_H_

//Note: some configuration is in cells.txt

//Core are size (in standard cells grid units)
const Rect core_area = {.width = 2470, .height = 310, .x = 0, .y = 0}; //RV32I
//const Rect core_area = {.width = 820, .height = 100, .x = 0, .y = 0}; //MCPU32
//const Rect core_area = {.width = 600, .height = 70, .x = 0, .y = 0}; //VGA3

//PDN Options
//All units in routing grid width
const uint16_t pdn_margin = 150; //Horizontal spacing before first PDN stripe
const uint16_t pdn_spacing = 211; //Space between PDN stripes
const uint8_t pdn_width = 3; //Width of each of the two vertical routes making up each stripe

//Placer options
const uint32_t resizer_threshold = 500; //Threshold value where cell is sized up or buffered
const uint32_t fanout_weight = 80; //Weight of each fanout connection - this is summed up for every cell’s output and compared gainst the thresholds
const uint32_t diode_threshold = 400; //Threshold value where a diode is inserted
const uint8_t aggressive_diode_insertion = 0;
const uint32_t tap_spacing = 49; //Horizontal spacing (in standard cell grid widths) between tap cells
const uint16_t placer_effort_pct = 100;
const uint8_t placer_inv_temp_decay_rate = 14; //How slowly the simulated annealing temperature decays
	//MCPU and VGA3 seed: 0x69141FB62169694UL
	//RV: 3827929134583229389UL
	//MCPU also has ugly routing = 1
const uint64_t placer_seed = 3867962134567226789UL; //Seed for initial random placement

//Router options
const cost_t against_dir_penalty = 35; //Cost penalty when routing against preferred direction
const cost_t against_target_penalty = 30; //Cost penalty when routing away from the target
const cost_t via_penalty = 18; //Cost penalty when a via is placed
const cost_t pin_penalty = 200; //Cost panelty when a route passes close to a unrelated pin
const uint8_t min_via_spacing = 1; //Minimum spacing between vias in routing grid units - a value of zero takes a lot longer to route, but may increase the possible routing density
const uint8_t ugly_routing = 0; //Generates less direct, uglier looking traces, but runs a lot faster

//Streamout options
//All size and length values are in magic internal units for the specified magscale
const char* layer_names[4] = {"metal2", "metal3", "metal4", "metal5"};
const char* via_names[3] = {"via2", "via3", "via4"};
const StreamoutOpts opts = {
		//Standard cell grid units
		.cell_size_units = {.width = 112, .height = 784, .x = 0, .y = 0},
		.magscale = 10,
		//Name of the local interconnect layer
		.magic_li_name = "metal1",
		//Name of the contact layer
		.magic_contact_name = "via1",
		.magic_layer_names = layer_names,
		.magic_via_names = via_names,
		//Routing grid sizes
		.routing_width = 112,
		.routing_height = 112,
		//Sizes of the physical routing tracks
		.track_width = 56,
		.track_height = 56,
		//Widths for vias and contact (always square)
		.via_width = 56,
		.contact_width = 52,
		//Via end-of-line-enclosure
		.via_eol_enclosure = 12,
		//Via enclosure on remaining sides
		.via_enclosure = 56,
		.cell_overhang = {-86, -86, 86, 86},
		//Power pin names
		.vdd_name = "VDD",
		.vss_name = "VSS",
		//Total number of layers available to routing
		//Do not use metal5 on gf180 for routing as it has different DRC requirements than the rest
		.num_layers = 3
	};

#endif
