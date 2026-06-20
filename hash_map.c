#include <stdint.h>

#include "hash_map.h"
#include "utils.h"
#include "logger.h"
#include "dynmem.h"

void map_allocate(IntHashMap* map) {
	map->entries = 0;
	if(map->capacity == 0) return;
	map->entries = (IntHashMapEntry *)malloc_c(sizeof(IntHashMapEntry) * map->capacity);
	map->count = 0;
}

void map_free(IntHashMap* map) {
	if(map->entries) free_c(map->entries);
	map->entries = 0;
	map->count = 0;
	map->capacity = 0;
}

uint64_t map_hash_function(const char* in, const char meta) {
	uint64_t hash = 14695981039346656037UL;
	while(*in) {
		char c = *(in++);
		hash *= 1099511628211UL;
		hash ^= (uint64_t)c;
	}
	hash *= 1099511628211UL;
	hash ^= meta;
	return hash;
}

void map_insert(IntHashMap* map, const char* key, uint64_t value) {
	if(!map->entries) {
		LOG_WARNING("Attempt to access a uninitialized hash map.");
		return;
	}
	if(map->count >= map->capacity) {
		LOG_WARNING("Hash map capacity reached, not adding new entry.");
		return;
	}
	uint64_t key_hash = map_hash_function(key, 0);
	for(uint32_t i = 0; i < map->count; i++) {
		if(map->entries[i].hash == key_hash) {
			LOG_WARNING("Hash collision detected, not adding new entry.");
			return;
		}
	}
	IntHashMapEntry* new_entry = map->entries + (uint64_t)map->count;
	new_entry->hash = key_hash;
	new_entry->value = value;
	map->count++;
}

void map_set(IntHashMap* map, const char* key, uint64_t new_value) {
	if(!map->entries) {
		LOG_WARNING("Attempt to access a uninitialized hash map.");
		return;
	}
	uint64_t key_hash = map_hash_function(key, 0);
	for(uint32_t i = 0; i < map->count; i++) {
		if(map->entries[i].hash == key_hash) {
			map->entries[i].value = new_value;
			return;
		}
	}
	LOG_WARNING("Attempt to modify a non-existant hash map item.");
}

uint64_t map_lookup(IntHashMap* map, const char* key) {
	if(!map->entries) {
		LOG_WARNING("Attempt to access a uninitialized hash map.");
		return 0;
	}
	uint64_t key_hash = map_hash_function(key, 0);
	for(uint32_t i = 0; i < map->count; i++) {
		if(map->entries[i].hash == key_hash) return map->entries[i].value;
	}
	LOG_WARNING("Attempt to lookup a non-existant hash map item.");
	return 0;
}

uint8_t map_contains(IntHashMap* map, const char* key, uint64_t* value) {
	if(!map->entries) {
		LOG_WARNING("Attempt to access a uninitialized hash map.");
		return 0;
	}
	uint64_t key_hash = map_hash_function(key, 0);
	for(uint32_t i = 0; i < map->count; i++) {
		if(map->entries[i].hash == key_hash) {
			if(value) *value = map->entries[i].value;
			return 1;
		}
	}
	return 0;
}

void map_debug_print(IntHashMap* map) {
	for(uint32_t i = 0; i < map->count; i++) {
		printf("%lx => %lu\r\n", map->entries[i].hash, map->entries[i].value);
	}
}
